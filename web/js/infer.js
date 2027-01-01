// Structure inference, ported line-for-line from code_analysis/src/structure_infer.cpp.
// Parity with the C++ is enforced by tests/web/parity.mjs against layout_dump.
(function (global) {
"use strict";
const { vk, ck, role, isRef, targetId, findObject, findField } = global.DS;

const kMaxNodes = 500;
const kConfidenceThreshold = 0.7;

function kindFromType(type) {
    if (!type) return "";
    const has = (s) => type.includes(s);
    if (has("priority_queue")) return ck.Heap;
    if (has("unordered_map") || has("unordered_multimap")) return ck.HashMap;
    if (has("unordered_set")) return ck.Set;
    if (has("forward_list") || has("::list")) return ck.LinkedList;
    if (has("stack")) return ck.Stack;
    if (has("queue")) return ck.Queue;
    if (has("deque")) return ck.Deque;
    if (has("vector") || has("array")) return ck.Array;
    if (has("::map") || has("multimap")) return ck.Map;
    if (has("::set") || has("multiset")) return ck.Set;
    if (type === "dict") return ck.HashMap;
    if (type === "list") return ck.List;
    if (type === "tuple") return ck.Array;
    if (type === "set" || type === "frozenset") return ck.Set;
    return "";
}

const ALL_KINDS = new Set([
    ck.Array, ck.List, ck.LinkedList, ck.Stack, ck.Queue, ck.Deque,
    ck.CircularQueue, ck.Tree, ck.Heap, ck.Graph, ck.HashMap, ck.Map, ck.Set, ck.Object
]);
function knownKind(kind) { return ALL_KINDS.has(kind); }

function declaredKind(obj) {
    if (knownKind(obj.kindHint)) return obj.kindHint;
    return kindFromType(obj.typeName);
}

function hasField(obj, name) { return findField(obj, name) !== null; }

function link(obj, name) {
    const e = findField(obj, name);
    if (!e || !isRef(e.value)) return "";
    return targetId(e.value);
}

function buildIndex(step) {
    const index = new Map();
    for (const o of step.objects) index.set(o.id, o);
    return index;
}

function targetsOf(step, fieldName) {
    const targets = new Set();
    for (const o of step.objects) {
        const t = link(o, fieldName);
        if (t) targets.add(t);
    }
    return targets;
}

function numeric(v) { return v.kind === vk.Int || v.kind === vk.Float; }

function rowsOf(step, obj) {
    const rows = [];
    for (const e of obj.elements) {
        if (e.value.kind === vk.None) continue;
        if (!isRef(e.value)) return [];
        const row = findObject(step, targetId(e.value));
        if (!row) return [];
        rows.push(row);
    }
    return rows;
}

function sequential(obj) {
    const k = declaredKind(obj);
    return k === ck.Array || k === ck.List;
}

function slotIndex(step, names, n) {
    if (n <= 0) return -1;
    for (const f of step.frames) {
        for (const v of f.locals) {
            if (v.value.kind !== vk.Int) continue;
            if (!names.includes(v.name)) continue;
            const d = v.value.display;
            // >9 digits would overflow stoi in C++, and can never be < n (n <= 100).
            if (!d || d.length > 9 || /[^0-9]/.test(d)) continue;
            const i = parseInt(d, 10);
            if (i < n) return i;
        }
    }
    return -1;
}

function focusKey(step, obj) {
    for (const f of step.frames) {
        for (const v of f.locals) {
            if (v.name !== "current" && v.name !== "cur" && v.name !== "u" && v.name !== "node")
                continue;
            for (const e of obj.elements)
                if (e.key === v.value.display) return e.key;
        }
    }
    return "";
}

function toMap(overrides) {
    if (overrides instanceof Map) return overrides;
    return new Map(Object.entries(overrides || {}));
}

function newGroup(rootId) {
    return { rootId, kind: "", variant: "", members: [], explanation: "", confidence: 0.0, alternatives: [] };
}

function groupStep(step, overrides = {}) {
    const ov = toMap(overrides);
    const index = buildIndex(step);
    const nextTargets = targetsOf(step, "next");
    const treeTargets = targetsOf(step, "left");
    for (const t of targetsOf(step, "right")) treeTargets.add(t);

    const claimed = new Set();
    const groups = [];

    // --- shape layer: containers of containers ---------------------------
    for (const obj of step.objects) {
        if (claimed.has(obj.id)) continue;
        const own = declaredKind(obj);
        if (!sequential(obj) && own !== ck.HashMap) continue;
        const rows = rowsOf(step, obj);
        if (rows.length < 2) continue;

        const g = newGroup(obj.id);
        g.members = [obj.id];
        const n = rows.length;

        let square = true;
        let allNumeric = true;
        const firstSize = rows[0].elements.length;
        let ragged = false;
        for (const r of rows) {
            if (r.elements.length !== n) square = false;
            if (r.elements.length !== firstSize) ragged = true;
            for (const e of r.elements)
                if (!numeric(e.value)) allNumeric = false;
        }

        let hasChains = false;
        for (const r of rows)
            if (hasField(r, "next")) hasChains = true;

        const keys = new Set(obj.elements.map((e) => e.key));
        let adjacency = true;
        let anyEdge = false;
        for (const r of rows) {
            for (const e of r.elements) {
                if (isRef(e.value) || !keys.has(e.value.display)) adjacency = false;
                else anyEdge = true;
            }
        }

        if (square && allNumeric) {
            g.kind = ck.Graph;
            g.variant = "matrix";
            g.confidence = 0.6;
            g.explanation = n + "×" + n + " 数值方阵，按邻接矩阵解读";
            g.alternatives = [ck.Array];
        } else if (hasChains) {
            g.kind = ck.HashMap;
            g.variant = "chained";
            g.confidence = 0.6;
            g.explanation = "数组的每个槽位指向一条链，按拉链法哈希表解读";
            g.alternatives = [ck.Array];
        } else if (adjacency && anyEdge) {
            g.kind = ck.Graph;
            g.variant = "adjlist";
            g.confidence = 0.5;
            g.explanation = "每个值都是指向本容器其它键的列表，按邻接表解读";
            g.alternatives = [own || ck.Array];
        } else if (ragged && !allNumeric) {
            g.kind = ck.HashMap;
            g.variant = "chained";
            g.confidence = 0.5;
            g.explanation = "各槽位是长度不等的元素列表，按哈希桶解读";
            g.alternatives = [ck.Array];
        } else {
            continue;
        }

        claimed.add(obj.id);
        for (const r of rows) {
            claimed.add(r.id);
            g.members.push(r.id);
            if (!hasChains) continue;
            let cur = r.id;
            const seen = new Set();
            while (cur && index.has(cur) && !seen.has(cur) && seen.size < kMaxNodes) {
                seen.add(cur);
                claimed.add(cur);
                if (cur !== r.id) g.members.push(cur);
                cur = link(index.get(cur), "next");
            }
        }
        groups.push(g);
    }

    // --- shape layer: pointer chains ------------------------------------
    for (const obj of step.objects) {
        if (declaredKind(obj) || claimed.has(obj.id)) continue;
        if (!hasField(obj, "next") || nextTargets.has(obj.id)) continue;

        const g = newGroup(obj.id);
        g.kind = ck.LinkedList;
        let cur = obj.id;
        const seen = new Set();
        let cyclic = false;
        while (cur && index.has(cur) && seen.size < kMaxNodes) {
            if (seen.has(cur)) {
                cyclic = true;
                break;
            }
            seen.add(cur);
            g.members.push(cur);
            cur = link(index.get(cur), "next");
        }
        for (const id of g.members) claimed.add(id);

        const doubly = hasField(obj, "prev");
        if (cyclic) {
            g.confidence = 0.6;
            g.explanation = "节点含 next 指针，从 " + obj.typeName + " 出发走回自身，形成 " +
                            g.members.length + " 节点循环链表";
            g.alternatives = [ck.Object];
        } else if (g.members.length >= 2) {
            g.confidence = 0.9;
            g.explanation = "节点含 next 指针，形成 " + g.members.length + " 节点链" +
                            (doubly ? "，另有 prev 指针（双向）" : "");
        } else {
            g.confidence = 0.5;
            g.explanation = "节点含 next 指针但当前只有 1 个节点，也可能是普通结构体";
            g.alternatives = [ck.Object];
        }
        groups.push(g);
    }

    // --- shape layer: trees ---------------------------------------------
    for (const obj of step.objects) {
        if (declaredKind(obj) || claimed.has(obj.id)) continue;
        if ((!hasField(obj, "left") && !hasField(obj, "right")) || treeTargets.has(obj.id)) continue;

        const g = newGroup(obj.id);
        g.kind = ck.Tree;
        const seen = new Set();
        const stack = [obj.id];
        while (stack.length && seen.size < kMaxNodes) {
            const cur = stack.pop();
            if (!cur || !index.has(cur) || seen.has(cur)) continue;
            seen.add(cur);
            g.members.push(cur);
            const node = index.get(cur);
            // Right first so the pre-order comes out left-to-right.
            const r = link(node, "right");
            const l = link(node, "left");
            if (r) stack.push(r);
            if (l) stack.push(l);
        }
        for (const id of g.members) claimed.add(id);

        if (g.members.length >= 2) {
            g.confidence = 0.9;
            g.explanation = "节点含 left/right 指针，从根可达 " + g.members.length + " 个节点";
        } else {
            g.confidence = 0.5;
            g.explanation = "节点含 left/right 指针但只有根节点，也可能退化为链表";
            g.alternatives = [ck.LinkedList, ck.Object];
        }
        groups.push(g);
    }

    // --- type layer, plus anything the shape layer left over -------------
    for (const obj of step.objects) {
        if (claimed.has(obj.id)) continue;
        const g = newGroup(obj.id);
        g.members = [obj.id];
        g.kind = declaredKind(obj);
        if (g.kind) {
            g.confidence = 1.0;
            g.explanation = "类型 " + obj.typeName + " 直接对应该结构";
            if (obj.truncated) {
                g.explanation += "（元素过多，仅显示前 " + obj.elements.length + " 个）";
            }
        } else {
            g.kind = ck.Object;
            g.confidence = 1.0;
            g.explanation = "普通对象，按字段展示";
        }
        claimed.add(obj.id);
        groups.push(g);
    }

    const released = [];
    const absorbed = new Set();
    for (const g of groups) {
        if (!ov.has(g.rootId) || !knownKind(ov.get(g.rootId))) continue;
        const kind = ov.get(g.rootId);
        if (kind === ck.Graph || kind === ck.HashMap) {
            const root = index.get(g.rootId);
            if (root) {
                for (const r of rowsOf(step, root)) {
                    if (r.id === g.rootId) continue;
                    absorbed.add(r.id);
                    if (!g.members.includes(r.id)) g.members.push(r.id);
                }
            }
        } else if (g.members.length > 1 && kind !== ck.LinkedList && kind !== ck.Tree) {
            for (let i = 1; i < g.members.length; ++i) {
                const solo = newGroup(g.members[i]);
                solo.members = [g.members[i]];
                solo.kind = ck.Object;
                solo.confidence = 1.0;
                solo.explanation = "普通对象，按字段展示";
                released.push(solo);
            }
            g.members.length = 1;
        }
        g.kind = kind;
        g.variant = kind === ck.Graph ? "adjlist" : (kind === ck.HashMap ? "chained" : "");
        g.confidence = 1.0;
        g.alternatives = [];
        g.explanation = "用户手动指定为该结构";
    }
    let result = groups;
    if (absorbed.size) {
        result = groups.filter((g) => !(absorbed.has(g.rootId) && !ov.has(g.rootId)));
    }
    result = result.concat(released);

    // Restore first-encounter order (Array.prototype.sort is stable).
    const order = new Map();
    step.objects.forEach((o, i) => order.set(o.id, i));
    result.sort((a, b) => order.get(a.rootId) - order.get(b.rootId));
    return result;
}

function annotateStep(step, overrides = {}) {
    const groups = groupStep(step, overrides);
    const owner = new Map();
    for (const g of groups)
        for (const id of g.members) owner.set(id, g);

    for (const obj of step.objects) {
        const g = owner.get(obj.id);
        if (!g) continue;
        obj.kind = g.kind;
        obj.confidence = g.confidence;
        obj.alternatives = g.alternatives.slice();
        obj.explanation = g.explanation;

        for (const e of obj.elements)
            if (e.role === role.Head || e.role === role.Tail || e.role === role.Top ||
                e.role === role.Front || e.role === role.Rear || e.role === role.Current)
                e.role = "";

        if (g.kind === ck.Stack && obj.elements.length) {
            obj.elements[obj.elements.length - 1].role = role.Top;
        } else if (g.kind === ck.CircularQueue) {
            const n = obj.elements.length;
            const front = slotIndex(step, ["head", "front", "start", "first"], n);
            const rear = slotIndex(step, ["tail", "rear", "end", "last"], n);
            if (front >= 0) obj.elements[front].role = role.Front;
            if (rear >= 0 && rear !== front) obj.elements[rear].role = role.Rear;
        } else if (g.kind === ck.Graph && g.variant !== "matrix") {
            const key = focusKey(step, obj);
            if (key)
                for (const e of obj.elements)
                    if (e.key === key) e.role = role.Current;
        } else if ((g.kind === ck.Queue || g.kind === ck.Deque) && obj.elements.length) {
            obj.elements[0].role = role.Front;
            if (obj.elements.length > 1) obj.elements[obj.elements.length - 1].role = role.Rear;
        } else if ((g.kind === ck.LinkedList || g.kind === ck.List) && obj.elements.length &&
                   g.members.length === 1) {
            obj.elements[0].role = role.Head;
            obj.elements[obj.elements.length - 1].role = role.Tail;
        }
    }
}

function annotateTrace(trace) {
    for (const step of trace.steps) annotateStep(step);
}

global.DS.infer = { groupStep, annotateStep, annotateTrace, kConfidenceThreshold, knownKind, kindFromType };
})(typeof globalThis !== "undefined" ? globalThis : this);