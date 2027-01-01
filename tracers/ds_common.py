"""Shared serialization layer for both tracers.

Used by python_tracer.py (system CPython) and ds_trace.py (GDB's embedded
Python). Standard library only, and restricted to a 3.12-compatible subset so
the same file runs under both interpreters.

Responsibilities:
  * identity registry -> stable logical ids ("o<N>"), never raw addresses/ids
  * safe value serialization with depth / width / object-count caps
  * cycle detection (a repeated object becomes a reference, not infinite recursion)
  * sentinel-prefixed NDJSON emission

Traversal order is fixed (frames innermost-first, locals sorted by name,
elements in index/insertion order) so the same input yields the same trace and
recorded golden traces replay exactly.
"""

import json
import sys
import types

SENTINEL = "@@DS@@ "

# Set to the real stdout when the tracer tees sys.stdout, so records never get
# captured into the traced program's own output buffer.
OUT = None

MAX_DEPTH = 6
MAX_WIDTH = 100
MAX_OBJECTS = 5000
MAX_DISPLAY = 80
# Innermost call frames kept per snapshot; deep recursion would otherwise grow
# every step record until the transport's 16 MB cap truncates the whole trace.
MAX_FRAMES = 64

# Container kind vocabulary, shared with code_analysis/include/trace_model.h.
KIND_INT = "int"
KIND_FLOAT = "float"
KIND_BOOL = "bool"
KIND_STRING = "string"
KIND_NONE = "none"
KIND_REF = "ref"
KIND_CONTAINER = "container"
KIND_UNKNOWN = "unknown"

CK_ARRAY = "array"
CK_LIST = "list"
CK_LINKEDLIST = "linkedlist"
CK_STACK = "stack"
CK_QUEUE = "queue"
CK_DEQUE = "deque"
CK_TREE = "tree"
CK_HEAP = "heap"
CK_GRAPH = "graph"
CK_HASHMAP = "hashmap"
CK_MAP = "map"
CK_SET = "set"
CK_OBJECT = "object"


def emit(record):
    """Write one NDJSON record. Flushing matters: a killed run must keep its steps."""
    stream = OUT if OUT is not None else sys.stdout
    line = SENTINEL + json.dumps(record, ensure_ascii=False) + "\n"
    # Windows Python encodes redirected stdout with the ANSI code page (e.g. GBK),
    # which would corrupt Chinese diagnostics; the host parses records as UTF-8.
    buf = getattr(stream, "buffer", None)
    if buf is not None:
        buf.write(line.encode("utf-8"))
        buf.flush()
    else:
        stream.write(line)
        stream.flush()


def emit_step(step):
    rec = dict(step)
    rec["type"] = "step"
    emit(rec)


def emit_meta(language, backend):
    emit({"type": "meta", "language": language, "backend": backend})


def emit_diagnostic(kind, message, line=-1):
    emit({"type": "diagnostic", "kind": kind, "line": line, "message": message})


def emit_end():
    emit({"type": "end"})


def _clip(text):
    text = str(text)
    if len(text) > MAX_DISPLAY:
        return text[: MAX_DISPLAY - 3] + "..."
    return text


def _code_label(obj):
    """Address-free display for callables/modules/classes, or None for real data."""
    if isinstance(obj, type):
        return "<class %s>" % obj.__name__
    if isinstance(obj, types.ModuleType):
        return "<module %s>" % getattr(obj, "__name__", "?")
    if isinstance(obj, (types.FunctionType, types.BuiltinFunctionType,
                        types.MethodType, types.BuiltinMethodType)):
        return "<function %s>" % getattr(obj, "__name__", "?")
    if isinstance(obj, types.GeneratorType):
        return "<generator %s>" % getattr(obj, "__name__", "?")
    return None


class IdentityRegistry:
    """Maps a runtime identity to a stable logical id, assigned on first encounter.

    Holds strong references so CPython cannot recycle an id onto a new object
    mid-trace. Raw ids/addresses are never emitted.
    """

    def __init__(self, limit=MAX_OBJECTS):
        self._by_identity = {}
        self._keepalive = []
        self._limit = limit
        self.overflow = False

    def id_for(self, identity, obj):
        existing = self._by_identity.get(identity)
        if existing is not None:
            return existing
        if len(self._by_identity) >= self._limit:
            self.overflow = True
            return None
        logical = "o%d" % (len(self._by_identity) + 1)
        self._by_identity[identity] = logical
        self._keepalive.append(obj)
        return logical

    def __len__(self):
        return len(self._by_identity)


class SnapshotBuilder:
    """Serializes one step's frames/locals into objects + structured values."""

    def __init__(self, registry):
        self.registry = registry
        self.objects = []
        self._emitted = set()
        self._in_progress = set()
        self._hints = {}

    def set_hint(self, identity, hint):
        self._hints[identity] = hint

    # -- values ----------------------------------------------------------
    def value(self, obj, depth=0):
        if obj is None:
            return {"kind": KIND_NONE, "display": "None", "id": "", "refId": ""}
        if isinstance(obj, bool):
            return {"kind": KIND_BOOL, "display": "true" if obj else "false", "id": "", "refId": ""}
        if isinstance(obj, int):
            return {"kind": KIND_INT, "display": str(obj), "id": "", "refId": ""}
        if isinstance(obj, float):
            return {"kind": KIND_FLOAT, "display": repr(obj), "id": "", "refId": ""}
        if isinstance(obj, str):
            return {"kind": KIND_STRING, "display": _clip(obj), "id": "", "refId": ""}
        if isinstance(obj, bytes):
            return {"kind": KIND_STRING, "display": _clip(repr(obj)), "id": "", "refId": ""}

        # Code objects are not data: they would show up as empty "function" boxes,
        # and their repr embeds an address, which would break golden replay.
        label = _code_label(obj)
        if label is not None:
            return {"kind": KIND_UNKNOWN, "display": label, "id": "", "refId": ""}

        identity = id(obj)
        logical = self.registry.id_for(identity, obj)
        if logical is None:
            return {"kind": KIND_UNKNOWN, "display": _clip(safe_repr(obj)), "id": "", "refId": ""}

        # Already emitted, or currently on the recursion stack (a true cycle):
        # both become a plain reference.
        if logical in self._emitted or logical in self._in_progress:
            return {"kind": KIND_REF, "display": self._summary(obj), "id": logical, "refId": logical}

        if depth >= MAX_DEPTH:
            return {"kind": KIND_REF, "display": self._summary(obj), "id": logical, "refId": logical}

        self._in_progress.add(logical)
        try:
            record = self._build_object(obj, logical, identity, depth)
        finally:
            self._in_progress.discard(logical)

        if record is None:
            return {"kind": KIND_UNKNOWN, "display": _clip(safe_repr(obj)), "id": logical, "refId": logical}

        self.objects.append(record)
        self._emitted.add(logical)
        return {"kind": KIND_CONTAINER, "display": self._summary(obj), "id": logical, "refId": logical}

    def _summary(self, obj):
        return _clip(safe_repr(obj))

    # -- objects ---------------------------------------------------------
    def _build_object(self, obj, logical, identity, depth):
        import collections

        type_name = type(obj).__name__
        hint = self._hints.get(identity, "")
        elements = []
        edges = []
        truncated = False
        total = 0

        if isinstance(obj, (list, tuple)):
            hint = hint or (CK_LIST if isinstance(obj, list) else CK_ARRAY)
            total = len(obj)
            for i, item in enumerate(obj[:MAX_WIDTH]):
                elements.append({"key": str(i), "role": "", "value": self.value(item, depth + 1)})
            truncated = total > MAX_WIDTH
        elif isinstance(obj, dict):
            hint = hint or CK_HASHMAP
            total = len(obj)
            for i, (k, v) in enumerate(obj.items()):
                if i >= MAX_WIDTH:
                    break
                elements.append({"key": _clip(safe_repr(k)), "role": "", "value": self.value(v, depth + 1)})
            truncated = total > MAX_WIDTH
        elif isinstance(obj, (set, frozenset)):
            hint = hint or CK_SET
            total = len(obj)
            # Sorted for determinism: set iteration order is not stable across runs.
            try:
                ordered = sorted(obj, key=lambda x: (type(x).__name__, safe_repr(x)))
            except Exception:
                ordered = list(obj)
            for i, item in enumerate(ordered[:MAX_WIDTH]):
                elements.append({"key": str(i), "role": "", "value": self.value(item, depth + 1)})
            truncated = total > MAX_WIDTH
        elif isinstance(obj, collections.deque):
            hint = hint or CK_DEQUE
            total = len(obj)
            for i, item in enumerate(list(obj)[:MAX_WIDTH]):
                elements.append({"key": str(i), "role": "", "value": self.value(item, depth + 1)})
            truncated = total > MAX_WIDTH
        elif hasattr(obj, "__dict__"):
            hint = hint or ""
            attrs = vars(obj)
            total = len(attrs)
            for i, name in enumerate(sorted(attrs)):
                if i >= MAX_WIDTH:
                    break
                child = self.value(attrs[name], depth + 1)
                elements.append({"key": name, "role": "", "value": child})
                if child.get("refId"):
                    edges.append({"fromId": logical, "toId": child["refId"],
                                  "label": name, "kind": _edge_kind(name)})
            truncated = total > MAX_WIDTH
        elif hasattr(obj, "__slots__"):
            hint = hint or ""
            names = []
            for cls in type(obj).__mro__:
                names.extend(getattr(cls, "__slots__", ()) or ())
            total = len(names)
            for i, name in enumerate(names[:MAX_WIDTH]):
                try:
                    child = self.value(getattr(obj, name), depth + 1)
                except AttributeError:
                    continue
                elements.append({"key": name, "role": "", "value": child})
                if child.get("refId"):
                    edges.append({"fromId": logical, "toId": child["refId"],
                                  "label": name, "kind": _edge_kind(name)})
            truncated = total > MAX_WIDTH
        else:
            # Opaque object (module, function, file handle, ...): keep it as a
            # leaf so the tables still show something, but do not expand it.
            return {"id": logical, "typeName": type_name, "elements": [], "edges": [],
                    "kindHint": "", "truncated": False, "totalSize": 0}

        return {"id": logical, "typeName": type_name, "elements": elements, "edges": edges,
                "kindHint": hint, "truncated": truncated, "totalSize": total}

    # -- frames ----------------------------------------------------------
    def frame(self, frame, depth_index):
        locals_out = []
        try:
            items = sorted(frame.f_locals.items(), key=lambda kv: kv[0])
        except Exception:
            items = []
        for name, val in items:
            if name.startswith("__") and name.endswith("__"):
                continue
            locals_out.append({"name": name,
                               "type": type(val).__name__,
                               "value": self.value(val, 0)})
        return {"frameId": "f%d" % depth_index,
                "function": frame.f_code.co_name,
                "line": frame.f_lineno,
                "locals": locals_out}


def _edge_kind(member_name):
    lowered = member_name.lower()
    if lowered in ("next", "next_node"):
        return "next"
    if lowered in ("prev", "previous"):
        return "prev"
    if lowered == "left":
        return "left"
    if lowered == "right":
        return "right"
    if lowered in ("children", "adj", "neighbors", "neighbours"):
        return "adj"
    return "ref"


def safe_repr(obj):
    try:
        return repr(obj)
    except Exception:
        try:
            return "<%s>" % type(obj).__name__
        except Exception:
            return "<unrepresentable>"


def diff_ids(prev_objects, cur_objects):
    """Added / removed / changed logical ids, for incremental scene animation."""
    prev = {o["id"]: o for o in prev_objects}
    cur = {o["id"]: o for o in cur_objects}
    added = [i for i in cur if i not in prev]
    removed = [i for i in prev if i not in cur]
    changed = []
    for i, o in cur.items():
        p = prev.get(i)
        if p is None:
            continue
        if _signature(p) != _signature(o):
            changed.append(i)
    return added, removed, changed


def _signature(obj):
    return (obj.get("typeName"), obj.get("kindHint"), obj.get("truncated"),
            tuple((e["key"], e["value"].get("kind"), e["value"].get("display"),
                   e["value"].get("refId")) for e in obj.get("elements", ())),
            tuple((e["fromId"], e["toId"], e["label"]) for e in obj.get("edges", ())))


class Budget:
    """Step / wall-clock / recursion guards shared by both tracers."""

    def __init__(self, step_limit, timeout_ms, max_depth=200):
        import time
        self._time = time
        self.step_limit = step_limit
        self.max_depth = max_depth
        self.steps = 0
        self.deadline = time.monotonic() + timeout_ms / 1000.0
        self.exceeded = None

    def tick(self, depth=0):
        self.steps += 1
        if self.steps > self.step_limit:
            self.exceeded = ("step_limit", "步数超过上限 %d，已停止跟踪" % self.step_limit)
        elif self._time.monotonic() > self.deadline:
            self.exceeded = ("timeout", "执行超过时间上限，已停止跟踪")
        elif depth > self.max_depth:
            self.exceeded = ("runtime_error", "调用深度超过上限 %d（可能是无限递归）" % self.max_depth)
        return self.exceeded