// Regenerates tests/web/fixtures/*.json. The fixtures themselves are static,
// toolchain-free JSON committed to the repo; this script only exists so they
// can be recreated or extended without hand-writing repetitive JSON.
//
// usage: node tests/web/make_fixtures.mjs

import { writeFileSync, mkdirSync } from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

const outDir = join(fileURLToPath(import.meta.url), "..", "fixtures");
mkdirSync(outDir, { recursive: true });

const int = (d) => ({ kind: "int", display: String(d) });
const flt = (d) => ({ kind: "float", display: String(d) });
const strv = (d) => ({ kind: "string", display: d });
const none = () => ({ kind: "none", display: "" });
const ref = (id, disp = "ptr") => ({ kind: "ref", display: disp, refId: id });
const el = (key, value, role = "") => ({ key, role, value });
const obj = (id, typeName, elements, extra = {}) =>
    ({ id, typeName, elements, edges: [], kindHint: "", truncated: false, totalSize: 0, ...extra });
const local = (name, value, type = "") => ({ name, type, value });
const frame = (locals) => ({ frameId: "f0", function: "main", line: 1, locals });
const step = (objects, frames = [], extra = {}) =>
    ({ stepIndex: 0, event: "line", line: 1, function: "main", frames, objects, ...extra });
const trace = (steps) => ({ language: "cpp", backend: "fixture", steps, diagnostics: [], stdoutFull: "" });

const ints = (n, start = 0) => Array.from({ length: n }, (_, i) => el(String(i), int(start + i)));
const node = (id, val, nextId, extraFields = []) =>
    obj(id, "Node", [el("val", int(val)), ...extraFields,
                     el("next", nextId ? ref(nextId) : none())]);
const tnode = (id, val, leftId, rightId) =>
    obj(id, "TreeNode", [el("val", int(val)),
                         el("left", leftId ? ref(leftId) : none()),
                         el("right", rightId ? ref(rightId) : none())]);

const fixtures = {};
const add = (name, steps, overrides) => {
    fixtures[name] = overrides ? { trace: trace(steps), overrides } : trace(steps);
};

// --- sequential containers ------------------------------------------------
add("array_wrap", [step([obj("o1", "std::vector<int>", ints(20))])]);
add("list_roles", [step([obj("o1", "list", ints(3))])]);
add("truncated_array", [step([obj("o1", "std::vector<int>", ints(3),
                                  { truncated: true, totalSize: 100 })])]);
add("stack", [step([obj("o1", "std::stack<int>", ints(3))])]);
add("queue", [step([obj("o1", "std::queue<int>", ints(3))])]);
add("deque", [step([obj("o1", "std::deque<int>", ints(2))])]);
add("set", [step([obj("o1", "std::set<int>", ints(3))])]);
add("map", [step([obj("o1", "std::map<std::string, int>",
                      [el("alpha", int(1)), el("beta", int(2))])])]);

// --- pointer chains ---------------------------------------------------------
add("linkedlist", [step([node("o1", 1, "o2"), node("o2", 2, "o3"), node("o3", 3, null)])]);
add("linkedlist_cyclic", [step([node("o1", 1, "o2"), node("o2", 2, "o2")])]);
add("linkedlist_purecycle", [step([node("o1", 1, "o1")])]);
add("linkedlist_doubly", [step([
    node("o1", 1, "o2", [el("prev", none())]),
    node("o2", 2, "o3", [el("prev", ref("o1"))]),
    node("o3", 3, null, [el("prev", ref("o2"))])
])]);
add("linkedlist_single", [step([node("o1", 1, null)])]);
add("linkedlist_dangling", [step([node("o1", 1, "oX")])]);
add("linkedlist_cjk", [step([
    obj("o1", "Node", [el("val", strv("数据结构可视化课程设计大作业测试载荷超长文本")),
                       el("next", ref("o2"))]),
    obj("o2", "Node", [el("val", strv("乙")), el("next", none())])
])]);

// --- trees ------------------------------------------------------------------
add("tree_balanced", [step([
    tnode("o1", 4, "o2", "o3"), tnode("o2", 2, "o4", "o5"), tnode("o3", 6, "o6", "o7"),
    tnode("o4", 1, null, null), tnode("o5", 3, null, null),
    tnode("o6", 5, null, null), tnode("o7", 7, null, null)
])]);
add("tree_skewed", [step([
    obj("o1", "TreeNode", [el("val", int(1)), el("right", ref("o2"))]),
    obj("o2", "TreeNode", [el("val", int(2)), el("right", ref("o3"))]),
    obj("o3", "TreeNode", [el("val", int(3)), el("right", ref("o4"))]),
    obj("o4", "TreeNode", [el("val", int(4)), el("right", none())])
])]);
add("tree_leftonly", [step([
    obj("o1", "TreeNode", [el("val", int(1)), el("left", ref("o2"))]),
    obj("o2", "TreeNode", [el("val", int(2)), el("left", ref("o3"))]),
    obj("o3", "TreeNode", [el("val", int(3)), el("left", none())])
])]);
add("tree_cycle", [step([
    obj("r", "TreeNode", [el("val", int(0)), el("left", ref("a")), el("right", none())]),
    obj("a", "TreeNode", [el("val", int(1)), el("left", ref("b")), el("right", none())]),
    obj("b", "TreeNode", [el("val", int(2)), el("left", ref("a")), el("right", none())])
])]);
add("tree_dangling", [step([
    obj("o1", "TreeNode", [el("val", int(1)), el("left", ref("oX")), el("right", none())])
])]);

// --- heaps ------------------------------------------------------------------
add("heap_odd", [step([obj("o1", "std::priority_queue<int>", ints(5))])]);
add("heap_even", [step([obj("o1", "std::priority_queue<int>", ints(6))])]);

// --- containers of containers ----------------------------------------------
add("graph_matrix", [step([
    obj("o1", "std::vector<std::vector<int>>",
        [el("0", ref("r0")), el("1", ref("r1")), el("2", ref("r2"))]),
    obj("r0", "std::vector<int>", [el("0", int(0)), el("1", int(1)), el("2", flt(0.5))]),
    obj("r1", "std::vector<int>", [el("0", int(1)), el("1", int(0)), el("2", int(1))]),
    obj("r2", "std::vector<int>", [el("0", flt(0.5)), el("1", int(1)), el("2", int(0))])
])]);
add("matrix_vs_2d", [step([
    obj("o1", "std::vector<std::vector<int>>", [el("0", ref("r0")), el("1", ref("r1"))]),
    obj("r0", "std::vector<int>", ints(3)),
    obj("r1", "std::vector<int>", ints(3, 3))
])]);
add("graph_adjlist", [step([
    obj("o1", "dict", [el("a", ref("ra")), el("b", ref("rb")), el("c", ref("rc"))]),
    obj("ra", "list", [el("0", strv("b")), el("1", strv("c"))]),
    obj("rb", "list", [el("0", strv("a"))]),
    obj("rc", "list", [el("0", strv("a")), el("1", strv("b"))])
], [frame([local("u", strv("a"), "str")])])]);
add("hashmap_chained", [step([
    obj("o1", "std::vector<Node*>", [el("0", ref("r0")), el("1", ref("r1")), el("2", ref("r2"))]),
    obj("r0", "Entry", [el("key", strv("alpha")), el("value", int(1)), el("next", ref("n1"))]),
    obj("n1", "Entry", [el("key", strv("beta")), el("value", int(2)), el("next", none())]),
    obj("r1", "Entry", [el("key", strv("gamma")), el("value", int(3)), el("next", none())]),
    obj("r2", "Entry", [el("key", strv("delta")), el("value", int(4)), el("next", none())])
])]);
add("hashmap_ragged", [step([
    obj("o1", "list", [el("0", ref("ra")), el("1", ref("rb"))]),
    obj("ra", "list", [el("0", strv("x")), el("1", strv("y"))]),
    obj("rb", "list", [el("0", strv("z"))])
])]);

// --- plain objects / misc ----------------------------------------------------
add("object_empty", [step([obj("o1", "Empty", [])])]);
add("object_fields", [step([obj("o1", "Point", [el("x", int(3)), el("y", int(4))])])]);
add("unknown_kind", [step([obj("o1", "Mystery", [el("a", int(1)), el("b", strv("s"))],
                               { kindHint: "weird" })])]);
add("multi_group_ref", [step([
    obj("o1", "std::vector<int>", ints(2)),
    obj("o2", "Holder", [el("ptr", ref("o1"))])
])]);
add("empty_step", [step([])]);
add("multi_step", [
    step([obj("o1", "list", ints(1))]),
    step([obj("o1", "list", ints(2))], [], { stepIndex: 1, line: 2 })
]);

// --- overrides (改判) ---------------------------------------------------------
add("circularqueue_override", [step([obj("o1", "std::array<int, 4>", ints(4))],
                                    [frame([local("head", int(1), "int"),
                                            local("rear", int(3), "int")])])],
    { o1: "circularqueue" });
add("circularqueue_overflow", [step([obj("o1", "std::array<int, 4>", ints(4))],
                                    [frame([local("head", int("99999999999999999999"), "int"),
                                            local("rear", int(2), "int")])])],
    { o1: "circularqueue" });
add("override_stack_release", [step([node("o1", 1, "o2"), node("o2", 2, "o3"), node("o3", 3, null)])],
    { o1: "stack" });
add("override_graph_absorb", [step([
    obj("o1", "list", [el("0", ref("ra")), el("1", ref("rb"))]),
    obj("ra", "list", [el("0", strv("x")), el("1", strv("y"))]),
    obj("rb", "list", [el("0", strv("z")), el("1", strv("w"))])
])], { o1: "graph" });
add("override_linkedlist_keep", [step([node("o1", 1, "o2"), node("o2", 2, "o3"), node("o3", 3, null)])],
    { o1: "linkedlist" });
add("override_tree_keep", [step([tnode("o1", 2, "o2", "o3"),
                                 tnode("o2", 1, null, null), tnode("o3", 3, null, null)])],
    { o1: "tree" });
add("graph_single_override", [step([
    obj("o1", "dict", [el("a", ref("ra"))]),
    obj("ra", "list", [])
])], { o1: "graph" });
add("hashmap_scalar_buckets", [step([
    obj("o1", "std::vector<int>", [el("0", int(5)), el("1", none()), el("2", int(7))])
])], { o1: "hashmap" });

for (const [name, data] of Object.entries(fixtures)) {
    writeFileSync(join(outDir, name + ".json"), JSON.stringify(data, null, 1) + "\n");
}
console.log(`wrote ${Object.keys(fixtures).length} fixtures to ${outDir}`);