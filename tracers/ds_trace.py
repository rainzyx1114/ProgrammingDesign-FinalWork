"""GDB Python driver: steps the inferior and emits one NDJSON snapshot per line.

Run as:
    gdb --batch --nx -ex "py DS_SOURCE='...'" -ex "py DS_STEP_LIMIT=2000" \
        -ex "py DS_TIMEOUT_MS=15000" -x ds_trace.py ./prog

Design notes (all verified against GDB 16.3 / GCC 15.1 on this machine):
  * Stepping is driven by a *synchronous* loop. Driving it from gdb.events.stop
    re-enters GDB's event loop and deadlocks; events are only used to set flags.
  * `--nx` skips the system gdbinit, which is what registers the libstdc++
    pretty-printers. Without re-registering them here, default_visualizer()
    returns None for every STL container. We keep --nx for determinism and
    register the printers explicitly.
  * A breakpoint at line N reports the state *before* line N executes, matching
    Python Tutor's semantics.
  * `step` may descend into STL/iostream bodies; `finish` climbs back out.
"""

import glob
import os
import sys
import time

import gdb

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ds_common as ds

SOURCE = globals().get("DS_SOURCE", "")
STDOUT_PATH = globals().get("DS_STDOUT", "")
STEP_LIMIT = int(globals().get("DS_STEP_LIMIT", 2000))
TIMEOUT_MS = int(globals().get("DS_TIMEOUT_MS", 15000))

MAX_NODES_PER_STEP = 500
MAX_NEST = 64          # pointer chains (linked lists) need more than ds.MAX_DEPTH
MAX_ESCAPE = 8         # `finish` attempts before giving up on a step
MAX_IDLE = 3           # identical stops in a row => cannot make progress

EXITED = False
EXIT_CODE = None
STOP_DIAG = False  # a budget/stall diagnostic already explains the stop


def _on_exit(event):
    global EXITED, EXIT_CODE
    EXITED = True
    EXIT_CODE = getattr(event, "exit_code", None)


gdb.events.exited.connect(_on_exit)


def register_pretty_printers():
    patterns = [
        "C:/msys64/ucrt64/share/gcc-*/python",
        "C:/msys64/mingw64/share/gcc-*/python",
        "/usr/share/gcc-*/python",
        "/usr/share/gcc/python",
    ]
    for pattern in patterns:
        for path in sorted(glob.glob(pattern), reverse=True):
            if not os.path.isdir(path):
                continue
            if path not in sys.path:
                sys.path.insert(0, path)
            try:
                from libstdcxx.v6.printers import register_libstdcxx_printers
                register_libstdcxx_printers(None)
                return True
            except Exception:
                continue
    return False


PRINTERS_OK = register_pretty_printers()


def norm(path):
    return os.path.normcase(os.path.normpath(path)).replace("\\", "/")


TARGET = norm(SOURCE) if SOURCE else ""
TARGET_BASE = os.path.basename(TARGET)


def same_file(path):
    if not path or not TARGET:
        return False
    p = norm(path)
    if p == TARGET:
        return True
    # GDB may report a relative or MSYS-style path for the same file.
    return os.path.basename(p) == TARGET_BASE and (p.endswith(TARGET) or TARGET.endswith(p))


def frame_file(frame):
    try:
        sal = frame.find_sal()
        if sal.symtab is not None:
            return sal.symtab.fullname() or sal.symtab.filename
    except Exception:
        pass
    return ""


def in_user_file():
    try:
        return same_file(frame_file(gdb.selected_frame()))
    except Exception:
        return False


# --- container kind hints --------------------------------------------------

TYPE_HINTS = (
    ("priority_queue", ds.CK_HEAP),
    ("unordered_map", ds.CK_HASHMAP),
    ("unordered_multimap", ds.CK_HASHMAP),
    ("unordered_set", ds.CK_SET),
    ("forward_list", ds.CK_LINKEDLIST),
    ("::list", ds.CK_LINKEDLIST),
    ("stack", ds.CK_STACK),
    ("queue", ds.CK_QUEUE),
    ("deque", ds.CK_DEQUE),
    ("vector", ds.CK_ARRAY),
    ("array", ds.CK_ARRAY),
    ("::map", ds.CK_MAP),
    ("multimap", ds.CK_MAP),
    ("::set", ds.CK_SET),
    ("multiset", ds.CK_SET),
)

# These print their children as a flat key,value,key,value sequence.
PAIRED_CHILDREN = ("map", "unordered_map", "multimap", "unordered_multimap")


def hint_for(type_name):
    for needle, hint in TYPE_HINTS:
        if needle in type_name:
            return hint
    return ""


def is_paired(type_name):
    return any(needle in type_name for needle in PAIRED_CHILDREN)


def strip_quotes(text):
    text = text.strip()
    if len(text) >= 2 and text[0] == '"' and text[-1] == '"':
        return text[1:-1]
    return text


class GdbBuilder:
    """Serializes GDB values into the shared object/element/edge vocabulary."""

    def __init__(self, registry):
        self.registry = registry
        self.objects = []
        self._emitted = set()
        self._in_progress = set()

    def full(self):
        return len(self.objects) >= MAX_NODES_PER_STEP

    # -- values ----------------------------------------------------------
    def value(self, val, depth=0):
        # Reading inferior memory can fail at any point: an uninitialized STL
        # container holds null internals, a dangling pointer points nowhere.
        # One unreadable value must not lose the whole snapshot.
        try:
            return self._value(val, depth)
        except Exception:
            return self._leaf(ds.KIND_UNKNOWN, "<不可读>")

    def _value(self, val, depth=0):
        try:
            t = val.type.strip_typedefs()
        except Exception:
            return self._leaf(ds.KIND_UNKNOWN, "?")

        code = t.code
        if code == gdb.TYPE_CODE_BOOL:
            return self._leaf(ds.KIND_BOOL, "true" if int(val) else "false")
        if code in (gdb.TYPE_CODE_INT, gdb.TYPE_CODE_ENUM):
            return self._leaf(ds.KIND_INT, str(int(val)))
        if code == gdb.TYPE_CODE_FLT:
            return self._leaf(ds.KIND_FLOAT, str(float(val)))
        if code == gdb.TYPE_CODE_PTR:
            return self._pointer(val, t, depth)
        if code == gdb.TYPE_CODE_ARRAY:
            return self._array(val, t, depth)
        if code == gdb.TYPE_CODE_REF:
            try:
                return self.value(val.dereference(), depth)
            except Exception:
                return self._leaf(ds.KIND_UNKNOWN, str(val))
        if code in (gdb.TYPE_CODE_STRUCT, gdb.TYPE_CODE_UNION):
            return self._record(val, depth)
        if code == gdb.TYPE_CODE_VOID:
            return self._leaf(ds.KIND_NONE, "void")
        return self._leaf(ds.KIND_UNKNOWN, ds._clip(str(val)))

    @staticmethod
    def _leaf(kind, display, logical="", ref=""):
        return {"kind": kind, "display": ds._clip(display), "id": logical, "refId": ref}

    def _ref(self, logical, display):
        return self._leaf(ds.KIND_REF, display, logical, logical)

    def _container(self, logical, display):
        return self._leaf(ds.KIND_CONTAINER, display, logical, logical)

    @staticmethod
    def _readable(record):
        # An uninitialized local points at arbitrary memory. Showing a box full of
        # "<不可读>" is noise, so such targets are dropped and the referring value
        # degrades to an opaque leaf.
        return any(e["value"]["kind"] != ds.KIND_UNKNOWN for e in record["elements"])

    # -- pointers --------------------------------------------------------
    def _pointer(self, val, t, depth):
        try:
            addr = int(val)
        except Exception:
            return self._leaf(ds.KIND_UNKNOWN, str(val))
        if addr == 0:
            return self._leaf(ds.KIND_NONE, "nullptr")

        target = t.target().strip_typedefs()
        # char* is a C string, not a pointer to a single character box.
        if target.code == gdb.TYPE_CODE_INT and target.sizeof == 1:
            try:
                return self._leaf(ds.KIND_STRING, strip_quotes(val.string()))
            except Exception:
                pass

        logical = self.registry.id_for(addr, None)
        if logical is None:
            return self._ref("", "0x…")
        if logical in self._emitted or logical in self._in_progress or depth >= MAX_NEST or self.full():
            return self._ref(logical, "*" + logical)

        self._in_progress.add(logical)
        try:
            deref = val.dereference()
            dt = deref.type.strip_typedefs()
            if dt.code in (gdb.TYPE_CODE_STRUCT, gdb.TYPE_CODE_UNION):
                record = self._fields_object(deref, logical, depth)
            elif dt.code == gdb.TYPE_CODE_ARRAY:
                record = self._array_object(deref, dt, logical, depth)
            else:
                # Scalar pointee: give it a one-cell box so `int* p` still draws
                # an arrow to something.
                record = {"id": logical, "typeName": str(dt) + "*",
                          "elements": [{"key": "*", "role": "", "value": self.value(deref, depth + 1)}],
                          "edges": [], "kindHint": "", "truncated": False, "totalSize": 1}
        except Exception:
            record = None
        finally:
            self._in_progress.discard(logical)

        if record is None or not self._readable(record):
            return self._leaf(ds.KIND_UNKNOWN, "<不可读>")
        self.objects.append(record)
        self._emitted.add(logical)
        return self._ref(logical, "*" + logical)

    # -- arrays ----------------------------------------------------------
    def _array(self, val, t, depth):
        # char buf[N] is a string.
        try:
            elem = t.target().strip_typedefs()
            if elem.code == gdb.TYPE_CODE_INT and elem.sizeof == 1:
                return self._leaf(ds.KIND_STRING, strip_quotes(val.string()))
        except Exception:
            pass

        logical = self.registry.id_for(("array", self._addr_of(val)), None)
        if logical is None:
            return self._leaf(ds.KIND_UNKNOWN, "[…]")
        if logical in self._emitted or logical in self._in_progress or depth >= MAX_NEST or self.full():
            return self._ref(logical, "[…]")
        self._in_progress.add(logical)
        try:
            record = self._array_object(val, t, logical, depth)
        finally:
            self._in_progress.discard(logical)
        self.objects.append(record)
        self._emitted.add(logical)
        return self._container(logical, "[…] %d 项" % record["totalSize"])

    def _array_object(self, val, t, logical, depth):
        try:
            lo, hi = t.range()
        except Exception:
            lo, hi = 0, -1
        total = max(0, hi - lo + 1)
        elements = []
        for i in range(lo, min(hi, lo + ds.MAX_WIDTH - 1) + 1):
            try:
                child = self.value(val[i], depth + 1)
            except Exception:
                break
            elements.append({"key": str(i - lo), "role": "", "value": child})
        return {"id": logical, "typeName": str(val.type), "elements": elements, "edges": [],
                "kindHint": ds.CK_ARRAY, "truncated": total > len(elements), "totalSize": total}

    @staticmethod
    def _addr_of(val):
        try:
            return int(val.address)
        except Exception:
            return id(val)

    # -- records (STL containers and user structs) ------------------------
    def _record(self, val, depth):
        type_name = str(val.type)
        logical = self.registry.id_for(("rec", self._addr_of(val)), None)
        if logical is None:
            return self._leaf(ds.KIND_UNKNOWN, type_name)
        if logical in self._emitted or logical in self._in_progress or depth >= MAX_NEST or self.full():
            return self._ref(logical, type_name)

        self._in_progress.add(logical)
        try:
            if not self._internals_sane(val, type_name):
                return self._leaf(ds.KIND_UNKNOWN, "<未初始化>", logical, "")
            record = self._record_object(val, logical, type_name, depth)
        finally:
            self._in_progress.discard(logical)

        if record is None:
            # No children and no fields: a leaf-like value (std::string prints
            # via str(val); StdStringPrinter has no children() method).
            return self._leaf(ds.KIND_STRING, strip_quotes(str(val)), logical, logical)
        if not self._readable(record):
            return self._leaf(ds.KIND_UNKNOWN, "<不可读>", logical, "")
        self.objects.append(record)
        self._emitted.add(logical)
        return self._container(logical, "%s (%d)" % (record["kindHint"] or type_name, record["totalSize"]))

    @staticmethod
    def _internals_sane(val, type_name):
        # Before a container's constructor runs its internals are stack garbage,
        # and the pretty-printer happily invents elements from them. Cheap
        # structural invariants separate that state from any real container.
        try:
            impl = val["_M_impl"]
        except Exception:
            try:
                impl = val["c"]["_M_impl"]  # stack / queue adapter
            except Exception:
                return True
        try:
            if "vector" in type_name:
                start = int(impl["_M_start"])
                finish = int(impl["_M_finish"])
                storage = int(impl["_M_end_of_storage"])
                return start <= finish <= storage
            if "deque" in type_name or "stack" in type_name or "queue" in type_name:
                base = int(impl["_M_map"])
                count = int(impl["_M_map_size"])
                if base == 0 or not 0 < count <= (1 << 20):
                    return False
                # Both cursors must point into the node map the deque owns.
                hi = base + 8 * count
                return (base <= int(impl["_M_start"]["_M_node"]) < hi
                        and base <= int(impl["_M_finish"]["_M_node"]) < hi)
        except Exception:
            return True
        return True

    def _record_object(self, val, logical, type_name, depth):
        viz = None
        try:
            viz = gdb.default_visualizer(val)
        except Exception:
            viz = None

        if viz is not None and hasattr(viz, "children"):
            if is_paired(type_name) and "unordered_" in type_name:
                record = self._bucket_object(val, viz, logical, type_name, depth)
                if record is not None:
                    return record
            return self._children_object(val, viz, logical, type_name, depth)
        if viz is not None:
            return None
        return self._fields_object(val, logical, depth)

    @staticmethod
    def _children(viz, type_name):
        # Bounded iteration, not list(): an uninitialized container holds garbage
        # internals, and a pretty-printer walking them can yield forever.
        import itertools
        limit = ds.MAX_WIDTH * 2 + 2 if is_paired(type_name) else ds.MAX_WIDTH + 1
        return list(itertools.islice(iter(viz.children()), limit))

    @staticmethod
    def _true_size(val, type_name, fallback):
        # The bounded children walk stops at MAX_WIDTH, so counting walked
        # children under-reports big containers. Ask the container's own
        # bookkeeping instead; fall back to the walk count when the layout is
        # unknown (deque, forward_list) or the internals look like garbage.
        name = type_name.replace("__cxx11::", "")

        def sane(n):
            return n if fallback <= n <= (1 << 30) else fallback

        try:
            if name.startswith("std::vector"):
                impl = val["_M_impl"]
                return sane(int(impl["_M_finish"] - impl["_M_start"]))
            if name.startswith("std::array"):
                lo, hi = val["_M_elems"].type.range()
                return sane(hi - lo + 1)
            if name.startswith("std::list"):
                return sane(int(val["_M_impl"]["_M_node"]["_M_size"]))
            if name.startswith(("std::map", "std::set", "std::multimap", "std::multiset")):
                return sane(int(val["_M_t"]["_M_impl"]["_M_node_count"]))
            if name.startswith("std::unordered_"):
                return sane(int(val["_M_h"]["_M_element_count"]))
            if name.startswith(("std::stack", "std::queue", "std::priority_queue")):
                c = val["c"]
                return GdbBuilder._true_size(c, str(c.type), fallback)
        except Exception:
            pass
        return fallback

    def _bucket_object(self, val, viz, logical, type_name, depth):
        """The real libstdc++ bucket array, not a flat key/value list.

        _M_buckets[i] points at the node *before* bucket i's first node, and every
        node sits on one singly linked list. Walking that list once and watching
        for those predecessor addresses recovers each entry's bucket without
        recomputing a single hash.
        """
        try:
            h = val["_M_h"]
            count = int(h["_M_bucket_count"])
            if not 0 < count <= ds.MAX_WIDTH:
                return None
            starts = {}
            for i in range(count):
                addr = int(h["_M_buckets"][i])
                if addr:
                    starts[addr] = i

            before = h["_M_before_begin"]
            prev = int(before.address)
            node = before
            chain = []
            bucket = -1
            seen = set()
            while len(chain) <= ds.MAX_WIDTH:
                nxt = int(node["_M_nxt"])
                if nxt == 0:
                    break
                if prev in starts:
                    bucket = starts[prev]
                if bucket < 0 or prev in seen:
                    return None
                seen.add(prev)
                chain.append((bucket, nxt))
                prev = nxt
                node = node["_M_nxt"].dereference()

            children = self._children(viz, type_name)
            # The printer walks the same list, so the two must agree entry for
            # entry; any disagreement means the internals are not what we assume.
            if len(chain) == 0 or len(chain) != len(children) // 2:
                return None
        except Exception:
            return None
        if self.full():
            return None

        rows = [[] for _ in range(count)]
        for i, (b, addr) in enumerate(chain):
            rows[b].append((children[2 * i][1], children[2 * i + 1][1], addr))

        elements = []
        for i in range(count):
            row = rows[i]
            if not row:
                elements.append({"key": str(i), "role": "",
                                 "value": self._leaf(ds.KIND_NONE, "nullptr")})
                continue
            head = self.registry.id_for(("hnode", row[0][2]), None)
            if head is None:
                return None
            elements.append({"key": str(i), "role": "", "value": self._ref(head, "*" + head)})
            for j, (key_val, mapped_val, addr) in enumerate(row):
                nid = self.registry.id_for(("hnode", addr), None)
                if nid is None or nid in self._emitted:
                    continue
                nxt = ""
                if j + 1 < len(row):
                    nxt = self.registry.id_for(("hnode", row[j + 1][2]), None) or ""
                fields = [
                    {"key": "key", "role": "", "value": self.value(key_val, depth + 1)},
                    {"key": "value", "role": "", "value": self.value(mapped_val, depth + 1)},
                    {"key": "next", "role": "",
                     "value": self._ref(nxt, "*" + nxt) if nxt
                     else self._leaf(ds.KIND_NONE, "nullptr")},
                ]
                self.objects.append({"id": nid, "typeName": "bucket_node", "elements": fields,
                                     "edges": [], "kindHint": "", "truncated": False,
                                     "totalSize": len(fields)})
                self._emitted.add(nid)
        return {"id": logical, "typeName": type_name, "elements": elements, "edges": [],
                "kindHint": ds.CK_HASHMAP, "truncated": False, "totalSize": count}

    def _children_object(self, val, viz, logical, type_name, depth):
        try:
            children = self._children(viz, type_name)
        except Exception:
            return None

        hint = hint_for(type_name)
        elements = []
        truncated = False
        if is_paired(type_name):
            total = self._true_size(val, type_name, len(children) // 2)
            for i in range(0, min(len(children) - 1, ds.MAX_WIDTH * 2), 2):
                try:
                    key = strip_quotes(str(children[i][1]))
                    child = self.value(children[i + 1][1], depth + 1)
                except Exception:
                    continue
                elements.append({"key": ds._clip(key), "role": "", "value": child})
            truncated = total > len(elements)
        else:
            total = self._true_size(val, type_name, len(children))
            for i, (_, child_val) in enumerate(children[:ds.MAX_WIDTH]):
                elements.append({"key": str(i), "role": "", "value": self.value(child_val, depth + 1)})
            truncated = total > len(elements)

        self._apply_roles(elements, hint)
        return {"id": logical, "typeName": type_name, "elements": elements, "edges": [],
                "kindHint": hint, "truncated": truncated, "totalSize": total}

    @staticmethod
    def _apply_roles(elements, hint):
        if not elements:
            return
        if hint == ds.CK_STACK:
            elements[-1]["role"] = "top"
        elif hint in (ds.CK_QUEUE, ds.CK_DEQUE):
            elements[0]["role"] = "front"
            elements[-1]["role"] = "rear"
        elif hint == ds.CK_LINKEDLIST:
            elements[0]["role"] = "head"
            elements[-1]["role"] = "tail"
        elif hint == ds.CK_HEAP:
            elements[0]["role"] = "top"

    def _fields_object(self, val, logical, depth):
        try:
            fields = val.type.strip_typedefs().fields()
        except Exception:
            return None
        elements = []
        edges = []
        names = []
        for f in fields:
            if f.is_base_class or getattr(f, "artificial", False):
                continue
            if not f.name:
                continue
            if getattr(f, "static", False):
                continue
            names.append(f.name)
        total = len(names)
        for name in sorted(names)[:ds.MAX_WIDTH]:
            try:
                child_val = val[name]
            except Exception:
                continue
            child = self.value(child_val, depth + 1)
            elements.append({"key": name, "role": "", "value": child})
            if child.get("refId"):
                edges.append({"fromId": logical, "toId": child["refId"],
                              "label": name, "kind": ds._edge_kind(name)})
        if not elements:
            return None
        return {"id": logical, "typeName": str(val.type), "elements": elements, "edges": edges,
                "kindHint": "", "truncated": total > len(elements), "totalSize": total}

    # -- frames ----------------------------------------------------------
    def frame(self, gdb_frame, index):
        collected = {}
        try:
            block = gdb_frame.block()
        except Exception:
            block = None
        while block is not None:
            try:
                if block.is_global or block.is_static:
                    break
            except Exception:
                break
            try:
                symbols = list(block)
            except Exception:
                symbols = []
            for sym in symbols:
                try:
                    if not (sym.is_variable or sym.is_argument):
                        continue
                    name = sym.name
                    if not name or name in collected:
                        continue
                    collected[name] = sym.value(gdb_frame)
                except Exception:
                    continue
            block = block.superblock

        locals_out = []
        for name in sorted(collected):
            val = collected[name]
            try:
                type_name = str(val.type)
            except Exception:
                type_name = "?"
            locals_out.append({"name": name, "type": type_name, "value": self.value(val, 0)})

        try:
            line = gdb_frame.find_sal().line
        except Exception:
            line = 0
        return {"frameId": "f%d" % index,
                "function": gdb_frame.name() or "?",
                "line": line or 0,
                "locals": locals_out}


def read_source_lines():
    try:
        with open(SOURCE, "r", encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()
    except OSError:
        return []


def user_function_names():
    """Names of functions defined in the user's file.

    This GDB build exposes neither Progspace.symtabs() nor Objfile.symtabs(), so
    the symbol list comes from `info functions`, which groups entries by source
    file.
    """
    import re
    names = set()
    try:
        text = gdb.execute("info functions", to_string=True)
    except gdb.error:
        return names
    current = None
    entry = re.compile(r"^\d+:\s*(.*)$")
    for line in text.splitlines():
        if line.startswith("File "):
            current = line[5:].strip().rstrip(":")
            continue
        m = entry.match(line)
        if m:
            if current is not None and same_file(current):
                name = re.search(r"([A-Za-z_]\w*)\s*\(", m.group(1))
                if name:
                    names.add(name.group(1))
            continue
        if line.strip() and not line[0].isspace():
            current = None  # e.g. "Non-debugging symbols:"
    names.discard("main")
    return names


class StdoutFile:
    """Reads the inferior's redirected stdout incrementally.

    Redirection keeps GDB's own chatter off the program's output stream. The
    trade-off is that a fully buffered file stream may deliver output later than
    the statement that produced it; this is documented in docs/design-tradeoffs.
    """

    def __init__(self, path):
        self.path = path
        self._offset = 0

    def drain(self):
        if not self.path:
            return ""
        try:
            with open(self.path, "rb") as f:
                f.seek(self._offset)
                chunk = f.read()
        except OSError:
            return ""
        self._offset += len(chunk)
        # Windows text-mode iostream writes CRLF; normalize so stdoutFull matches
        # the Python tracer's logical output. A CRLF pair can be split across
        # reads, so a trailing CR is held back for the next drain.
        text = chunk.decode("utf-8", errors="replace")
        if text.endswith("\r"):
            self._offset -= 1
            text = text[:-1]
        return text.replace("\r\n", "\n")


class Driver:
    def __init__(self):
        self.registry = ds.IdentityRegistry()
        self.budget = ds.Budget(STEP_LIMIT, TIMEOUT_MS)
        self.stdout = StdoutFile(STDOUT_PATH)
        self.prev_objects = []
        self.last_emitted = None
        self.last_pc = None
        self.idle = 0
        self.prev_depth = 0
        self.source_lines = read_source_lines()
        self.user_funcs = user_function_names()
        self.call_pattern = None
        if self.user_funcs:
            import re
            self.call_pattern = re.compile(
                r"\b(?:%s)\s*\(" % "|".join(re.escape(n) for n in sorted(self.user_funcs)))

    def should_step_into(self):
        """Step into a line only when it calls a user-defined function.

        Stepping into STL/iostream bodies costs dozens of step/finish round trips
        per statement; `next` skips them in one command. Breakpoints on user
        functions (installed in main) catch calls this heuristic misses.
        """
        if self.call_pattern is None:
            return False
        key = self.stop_key()
        if key is None or not key[1]:
            return False
        index = key[1] - 1
        if index < 0 or index >= len(self.source_lines):
            return False
        return self.call_pattern.search(self.source_lines[index]) is not None

    def snapshot(self, event, diagnostic=""):
        builder = GdbBuilder(self.registry)
        frames = []
        index = 0
        hidden = 0
        f = gdb.newest_frame()
        while f is not None:
            if same_file(frame_file(f)):
                if index < ds.MAX_FRAMES:
                    try:
                        frames.append(builder.frame(f, index))
                        index += 1
                    except Exception:
                        pass
                else:
                    hidden += 1
            f = f.older()
        if hidden:
            frames.append({"frameId": "f%d" % index,
                           "function": "…（另有 %d 层调用未显示）" % hidden,
                           "line": 0, "locals": []})

        objects = builder.objects
        added, removed, changed = ds.diff_ids(self.prev_objects, objects)
        self.prev_objects = objects

        depth = len(frames)
        if event == "line":
            if depth > self.prev_depth:
                event = "call"
            elif depth < self.prev_depth:
                event = "return"
        self.prev_depth = depth

        try:
            line = gdb.selected_frame().find_sal().line or 0
            function = gdb.selected_frame().name() or ""
        except Exception:
            line, function = 0, ""

        ds.emit_step({"event": event, "line": line, "function": function,
                      "frames": frames, "objects": objects,
                      "addedIds": added, "removedIds": removed, "changedIds": changed,
                      "stdoutDelta": self.stdout.drain(), "diagnostic": diagnostic})

    def stop_key(self):
        try:
            f = gdb.selected_frame()
            name, line = f.name(), f.find_sal().line
        except Exception:
            return None
        # Depth is part of the key: recursive frames share (function, line), and
        # each level's return must still produce its own step.
        depth = 0
        fr = gdb.newest_frame()
        while fr is not None:
            if same_file(frame_file(fr)):
                depth += 1
            fr = fr.older()
        return (name, line, depth)

    def pc(self):
        try:
            return int(gdb.parse_and_eval("$pc"))
        except Exception:
            return None

    def check_budget(self):
        key = self.stop_key()
        exceeded = self.budget.tick(key[2] if key else 0)
        if exceeded:
            global STOP_DIAG
            STOP_DIAG = True
            ds.emit_diagnostic(exceeded[0], exceeded[1], key[1] if key else -1)
            return True
        return False

    def note_progress(self):
        # The program counter, not the line number: one source line can stop many
        # times while `step` descends into STL bodies and `finish` climbs back.
        pc = self.pc()
        if pc is not None and pc == self.last_pc:
            self.idle += 1
        else:
            self.idle = 0
        self.last_pc = pc
        if self.idle >= MAX_IDLE:
            global STOP_DIAG
            STOP_DIAG = True
            key = self.stop_key()
            line = key[1] if key else -1
            ds.emit_diagnostic("runtime_error",
                               "程序在第 %s 行反复停止，无法继续（可能是段错误或非法内存访问）。" % line, line)
            return False
        return True


def escape_to_user_code():
    for _ in range(MAX_ESCAPE):
        if EXITED or in_user_file():
            return
        try:
            gdb.execute("finish", to_string=True)
        except gdb.error:
            try:
                gdb.execute("step", to_string=True)
            except gdb.error:
                return


def line_breakpoint_fallback(driver):
    """Coarse but very robust: break on every source line, then continue.

    GDB slides a breakpoint set on a non-executable line to the next executable
    one, so no line table is needed (this build has no symtab API).
    """
    ds.emit_diagnostic("runtime_error",
                       "逐行步进不可用，已降级为「每行断点 + 继续」模式（粒度较粗）。")
    breaks = []
    base = os.path.basename(TARGET)
    for line in range(1, len(driver.source_lines) + 1):
        try:
            breaks.append(gdb.Breakpoint("%s:%d" % (base, line), internal=True))
        except Exception:
            continue
    try:
        gdb.execute(run_command(), to_string=True)
        while not EXITED:
            if in_user_file():
                driver.snapshot("line")
            if driver.check_budget():
                break
            try:
                gdb.execute("continue", to_string=True)
            except gdb.error:
                break
    finally:
        for bp in breaks:
            try:
                bp.delete()
            except Exception:
                pass


def run_command():
    if STDOUT_PATH:
        return "run > " + STDOUT_PATH
    return "run"


def main():
    ds.emit_meta("cpp", "gdb_cpp")
    if not TARGET:
        ds.emit_diagnostic("runtime_error", "未提供 DS_SOURCE（用户源文件路径）。")
        ds.emit_end()
        return
    if not PRINTERS_OK:
        ds.emit_diagnostic("runtime_error",
                           "未能注册 libstdc++ pretty-printer，STL 容器将只显示为原始结构。")

    for setting in ("set pagination off", "set confirm off", "set print pretty off"):
        try:
            gdb.execute(setting, to_string=True)
        except gdb.error:
            pass

    driver = Driver()
    entry = None
    try:
        entry = gdb.Breakpoint("main", internal=True)
    except gdb.error as e:
        ds.emit_diagnostic("runtime_error", "无法在 main 下断点: %s" % e)

    try:
        gdb.execute(run_command(), to_string=True)
    except gdb.error as e:
        ds.emit_diagnostic("runtime_error", "无法启动程序: %s" % e)
        if entry is not None:
            entry.delete()
        ds.emit_end()
        return

    if entry is not None:
        entry.delete()  # `delete breakpoints` does NOT remove Python internal bps

    if not EXITED:
        # Safety net: stop at user function entries even when the line heuristic
        # decides to step over (calls through pointers, std::function, ...).
        func_breaks = []
        for fname in sorted(driver.user_funcs):
            try:
                func_breaks.append(gdb.Breakpoint(fname, internal=True))
            except gdb.error:
                continue

        stepping_failed = False
        try:
            while not EXITED:
                if in_user_file():
                    key = driver.stop_key()
                    # One source line can stop repeatedly while stepping through
                    # STL bodies; only the first stop of each line becomes a step.
                    if key != driver.last_emitted:
                        driver.snapshot("line")
                        driver.last_emitted = key
                if not driver.note_progress():
                    break
                if driver.check_budget():
                    break
                command = "step" if driver.should_step_into() else "next"
                before = driver.pc()
                try:
                    gdb.execute(command, to_string=True)
                except gdb.error as e:
                    if "not being run" in str(e) or "exited" in str(e):
                        break
                    stepping_failed = True
                    break
                if not EXITED and driver.pc() == before:
                    # A function's closing brace can stall `next` at the same PC.
                    # Popping the frame is the way out.
                    try:
                        gdb.execute("finish", to_string=True)
                    except gdb.error:
                        pass
                escape_to_user_code()
        finally:
            for bp in func_breaks:
                try:
                    bp.delete()
                except Exception:
                    pass

        if stepping_failed and not EXITED:
            line_breakpoint_fallback(driver)

        if not EXITED:
            try:
                gdb.execute("kill", to_string=True)
            except gdb.error:
                pass

    if EXITED and EXIT_CODE not in (None, 0) and not STOP_DIAG:
        code = EXIT_CODE
        if isinstance(code, int) and not 0 <= code <= 255:
            code = "0x%X" % (code & 0xFFFFFFFF)  # e.g. Windows abort 0xC0000409
        ds.emit_diagnostic("runtime_error",
                           "程序以退出码 %s 异常结束（可能是未捕获的异常或崩溃）。" % code)

    ds.emit_step({"event": "program_end", "line": 0, "function": "",
                  "frames": [], "objects": driver.prev_objects,
                  "addedIds": [], "removedIds": [], "changedIds": [],
                  "stdoutDelta": driver.stdout.drain(), "diagnostic": ""})
    ds.emit_end()


try:
    main()
except Exception as exc:  # a tracer bug must not look like a user-program bug
    import traceback
    ds.emit_diagnostic("runtime_error", "追踪脚本内部错误: %s\n%s" % (exc, traceback.format_exc()))
    ds.emit_end()