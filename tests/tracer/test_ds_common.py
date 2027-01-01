"""Unit tests for tracers/ds_common.py (shared serialization layer).

Pure standard library, no ds_run or toolchain needed: exercises the budget
guards, identity registry, value/object serialization, caps, cycle handling,
diffing and NDJSON emission directly.

Usage: python test_ds_common.py
"""

import io
import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tracers"))

import ds_common as dc  # noqa: E402


class BudgetTest(unittest.TestCase):
    def test_step_limit(self):
        b = dc.Budget(3, 100000)
        self.assertIsNone(b.tick())
        self.assertIsNone(b.tick())
        self.assertIsNone(b.tick())
        exceeded = b.tick()
        self.assertEqual(exceeded[0], "step_limit")
        self.assertEqual(b.exceeded, exceeded)

    def test_timeout_negative_deadline(self):
        b = dc.Budget(1000, -1)  # deadline already in the past
        self.assertEqual(b.tick()[0], "timeout")

    def test_depth_guard(self):
        b = dc.Budget(1000, 100000, max_depth=5)
        self.assertIsNone(b.tick(depth=5))
        self.assertEqual(b.tick(depth=6)[0], "runtime_error")
        self.assertIn("调用深度", b.exceeded[1])


class IdentityRegistryTest(unittest.TestCase):
    def test_overflow_and_stability(self):
        r = dc.IdentityRegistry(limit=3)
        a, b, c, d = object(), object(), object(), object()
        self.assertEqual(r.id_for(1, a), "o1")
        self.assertEqual(r.id_for(2, b), "o2")
        self.assertEqual(r.id_for(3, c), "o3")
        self.assertEqual(len(r), 3)
        self.assertFalse(r.overflow)
        self.assertIsNone(r.id_for(4, d))
        self.assertTrue(r.overflow)
        self.assertEqual(r.id_for(1, a), "o1")  # stable on re-encounter

    def test_keepalive_holds_objects(self):
        r = dc.IdentityRegistry()
        a = object()
        r.id_for(1, a)
        self.assertIn(a, r._keepalive)


class ClipTest(unittest.TestCase):
    def test_boundary(self):
        self.assertEqual(dc._clip("x" * 80), "x" * 80)  # exactly MAX_DISPLAY
        clipped = dc._clip("x" * 81)
        self.assertEqual(len(clipped), 80)
        self.assertTrue(clipped.endswith("..."))

    def test_non_string(self):
        self.assertEqual(dc._clip(123), "123")


class ValueTest(unittest.TestCase):
    def setUp(self):
        self.b = dc.SnapshotBuilder(dc.IdentityRegistry())

    def test_scalars(self):
        self.assertEqual(self.b.value(None)["kind"], "none")
        self.assertEqual(self.b.value(True)["display"], "true")
        self.assertEqual(self.b.value(False)["display"], "false")
        self.assertEqual(self.b.value(42)["display"], "42")
        self.assertEqual(self.b.value(1.5)["kind"], "float")
        self.assertEqual(self.b.value("hi")["display"], "hi")
        self.assertEqual(self.b.value(b"ab")["display"], repr(b"ab"))

    def test_long_string_clipped(self):
        self.assertEqual(len(self.b.value("y" * 200)["display"]), 80)

    def test_code_labels(self):
        self.assertEqual(self.b.value(len)["kind"], "unknown")
        self.assertTrue(self.b.value(len)["display"].startswith("<function"))
        self.assertTrue(self.b.value(int)["display"].startswith("<class"))
        self.assertTrue(self.b.value(os)["display"].startswith("<module"))


class ObjectTest(unittest.TestCase):
    def setUp(self):
        self.b = dc.SnapshotBuilder(dc.IdentityRegistry())

    def test_list(self):
        v = self.b.value([1, 2, 3])
        self.assertEqual(v["kind"], "container")
        obj = self.b.objects[0]
        self.assertEqual(obj["typeName"], "list")
        self.assertEqual(obj["kindHint"], "list")
        self.assertEqual(obj["totalSize"], 3)
        self.assertFalse(obj["truncated"])
        self.assertEqual([e["key"] for e in obj["elements"]], ["0", "1", "2"])

    def test_list_width_cap(self):
        self.b.value(list(range(150)))
        obj = self.b.objects[0]
        self.assertTrue(obj["truncated"])
        self.assertEqual(obj["totalSize"], 150)
        self.assertEqual(len(obj["elements"]), 100)

    def test_dict_key_repr(self):
        self.b.value({"a": 1})
        obj = self.b.objects[0]
        self.assertEqual(obj["kindHint"], "hashmap")
        self.assertEqual(obj["elements"][0]["key"], "'a'")

    def test_set_deterministic(self):
        self.b.value({3, 1, 2})
        first = [e["value"]["display"] for e in self.b.objects[0]["elements"]]
        b2 = dc.SnapshotBuilder(dc.IdentityRegistry())
        b2.value({2, 3, 1})
        second = [e["value"]["display"] for e in b2.objects[0]["elements"]]
        self.assertEqual(first, ["1", "2", "3"])
        self.assertEqual(first, second)

    def test_deque(self):
        import collections
        self.b.value(collections.deque([1, 2]))
        self.assertEqual(self.b.objects[0]["kindHint"], "deque")
        self.assertEqual(len(self.b.objects[0]["elements"]), 2)

    def test_slots_unassigned_skipped(self):
        class Slotted:
            __slots__ = ("a", "b")
        s = Slotted()
        s.a = 1  # b deliberately left unassigned
        self.b.value(s)
        obj = self.b.objects[0]
        self.assertEqual([e["key"] for e in obj["elements"]], ["a"])
        self.assertEqual(obj["totalSize"], 2)

    def test_opaque_leaf(self):
        self.b.value(object())
        obj = self.b.objects[0]
        self.assertEqual(obj["elements"], [])
        self.assertEqual(obj["totalSize"], 0)

    def test_cycle_becomes_ref(self):
        a = []
        a.append(a)
        v = self.b.value(a)
        self.assertEqual(v["kind"], "container")
        obj = self.b.objects[0]
        child = obj["elements"][0]["value"]
        self.assertEqual(child["kind"], "ref")
        self.assertEqual(child["refId"], obj["id"])

    def test_depth_cap(self):
        x = 1
        for _ in range(8):
            x = [x]
        self.b.value(x)
        self.assertEqual(len(self.b.objects), 6)  # depths 0..5 built, depth 6 is a ref

    def test_safe_repr_fallback(self):
        class Bad:
            def __repr__(self):
                raise ValueError("no")
        self.assertEqual(dc.safe_repr(Bad()), "<Bad>")


class DiffTest(unittest.TestCase):
    def test_added_removed_changed(self):
        prev = [{"id": "o1", "typeName": "list", "kindHint": "list", "truncated": False,
                 "elements": [{"key": "0", "value": {"kind": "int", "display": "1", "refId": ""}}],
                 "edges": []}]
        cur = [{"id": "o1", "typeName": "list", "kindHint": "list", "truncated": False,
                "elements": [{"key": "0", "value": {"kind": "int", "display": "2", "refId": ""}}],
                "edges": []},
               {"id": "o2", "typeName": "int", "kindHint": "", "truncated": False,
                "elements": [], "edges": []}]
        added, removed, changed = dc.diff_ids(prev, cur)
        self.assertEqual(added, ["o2"])
        self.assertEqual(removed, [])
        self.assertEqual(changed, ["o1"])

    def test_removed(self):
        prev = [{"id": "o1", "elements": [], "edges": []},
                {"id": "o2", "elements": [], "edges": []}]
        cur = [{"id": "o1", "elements": [], "edges": []}]
        added, removed, changed = dc.diff_ids(prev, cur)
        self.assertEqual(added, [])
        self.assertEqual(removed, ["o2"])
        self.assertEqual(changed, [])


class EdgeKindTest(unittest.TestCase):
    def test_table(self):
        cases = {"next": "next", "next_node": "next", "prev": "prev", "previous": "prev",
                 "left": "left", "right": "right", "children": "adj", "adj": "adj",
                 "neighbors": "adj", "neighbours": "adj", "payload": "ref", "NEXT": "next"}
        for name, want in cases.items():
            self.assertEqual(dc._edge_kind(name), want, name)


class EmitTest(unittest.TestCase):
    def tearDown(self):
        dc.OUT = None

    def test_stringio_stream(self):
        dc.OUT = io.StringIO()
        dc.emit_meta("python", "python_tracer")
        out = dc.OUT.getvalue()
        self.assertTrue(out.startswith(dc.SENTINEL))
        rec = json.loads(out[len(dc.SENTINEL):])
        self.assertEqual(rec["type"], "meta")
        self.assertEqual(rec["language"], "python")

    def test_utf8_buffer_stream(self):
        buf = io.BytesIO()
        dc.OUT = io.TextIOWrapper(buf, encoding="utf-8")
        dc.emit_diagnostic("runtime_error", "中文诊断")
        data = buf.getvalue().decode("utf-8")
        self.assertTrue(data.startswith(dc.SENTINEL))
        rec = json.loads(data[len(dc.SENTINEL):])
        self.assertEqual(rec["message"], "中文诊断")
        self.assertEqual(rec["line"], -1)

    def test_record_types(self):
        dc.OUT = io.StringIO()
        dc.emit_step({"stepIndex": 0, "line": 1})
        dc.emit_end()
        lines = dc.OUT.getvalue().strip().split("\n")
        self.assertEqual(json.loads(lines[0][len(dc.SENTINEL):])["type"], "step")
        self.assertEqual(json.loads(lines[1][len(dc.SENTINEL):])["type"], "end")


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__])
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    failures = len(result.failures) + len(result.errors)
    print("pyunit: %d checks, %d failures" % (result.testsRun, failures))
    sys.exit(1 if failures else 0)