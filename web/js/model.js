// Trace model vocabulary + normalization, ported from trace_model.h and
// trace_json.cpp (fromJson coercion). Classic script: file:// blocks ES modules,
// so everything hangs off the global DS namespace. Node loads it via vm.
(function (global) {
"use strict";

const vk = {
    Int: "int", Float: "float", Bool: "bool", String: "string",
    None: "none", Ref: "ref", Container: "container", Unknown: "unknown"
};
const ck = {
    Array: "array", List: "list", LinkedList: "linkedlist", Stack: "stack",
    Queue: "queue", Deque: "deque", CircularQueue: "circularqueue", Tree: "tree",
    Heap: "heap", Graph: "graph", HashMap: "hashmap", Map: "map", Set: "set",
    Object: "object", Unknown: "unknown"
};
const ek = {
    Next: "next", Prev: "prev", Left: "left", Right: "right",
    Adj: "adj", Ref: "ref", Entry: "entry", Parent: "parent"
};
const role = {
    Head: "head", Tail: "tail", Top: "top", Front: "front",
    Rear: "rear", Root: "root", Bucket: "bucket", Current: "current"
};
const ev = {
    Line: "line", Call: "call", Return: "return", Exception: "exception",
    ProgramEnd: "program_end", VarDecl: "var_decl", Assignment: "assignment",
    ScopeExit: "scope_exit"
};

function isRef(v) { return v.kind === vk.Ref || v.kind === vk.Container; }
function targetId(v) { return v.refId ? v.refId : v.id; }
function findObject(step, id) {
    for (const o of step.objects) if (o.id === id) return o;
    return null;
}
function findField(obj, key) {
    for (const e of obj.elements) if (e.key === key) return e;
    return null;
}

// --- fromJson coercion, mirroring trace_json.cpp helpers exactly ---------
function isObj(j) { return j !== null && typeof j === "object" && !Array.isArray(j); }
function str(j, key, def = "") {
    if (!isObj(j)) return def;
    const v = j[key];
    if (v === undefined || v === null) return def;
    if (typeof v === "string") return v;
    return JSON.stringify(v);
}
function num(j, key, def = 0) {
    if (!isObj(j)) return def;
    const v = j[key];
    if (typeof v !== "number") return def;
    return Math.trunc(v);
}
function flag(j, key, def = false) {
    if (!isObj(j)) return def;
    const v = j[key];
    return typeof v === "boolean" ? v : def;
}
function real(j, key, def = 0.0) {
    if (!isObj(j)) return def;
    const v = j[key];
    return typeof v === "number" ? v : def;
}
function strList(j, key) {
    if (!isObj(j) || !Array.isArray(j[key])) return [];
    return j[key].filter((e) => typeof e === "string");
}
function arr(j, key, fn) {
    if (!isObj(j) || !Array.isArray(j[key])) return [];
    return j[key].map(fn);
}

function normalizeValue(j) {
    return {
        id: str(j, "id"),
        kind: str(j, "kind", vk.Unknown),
        display: str(j, "display"),
        refId: str(j, "refId")
    };
}
function normalizeElement(j) {
    return {
        key: str(j, "key"),
        role: str(j, "role"),
        value: isObj(j) && "value" in j ? normalizeValue(j.value) : normalizeValue(null)
    };
}
function normalizeEdge(j) {
    return {
        fromId: str(j, "fromId"),
        toId: str(j, "toId"),
        label: str(j, "label"),
        kind: str(j, "kind", ek.Ref)
    };
}
function normalizeObject(j) {
    return {
        id: str(j, "id"),
        typeName: str(j, "typeName"),
        elements: arr(j, "elements", normalizeElement),
        edges: arr(j, "edges", normalizeEdge),
        kindHint: str(j, "kindHint"),
        truncated: flag(j, "truncated"),
        totalSize: num(j, "totalSize"),
        kind: str(j, "kind"),
        explanation: str(j, "explanation"),
        confidence: real(j, "confidence"),
        alternatives: strList(j, "alternatives")
    };
}
function normalizeVariable(j) {
    return {
        name: str(j, "name"),
        type: str(j, "type"),
        value: isObj(j) && "value" in j ? normalizeValue(j.value) : normalizeValue(null)
    };
}
function normalizeFrame(j) {
    return {
        frameId: str(j, "frameId"),
        function: str(j, "function"),
        line: num(j, "line"),
        locals: arr(j, "locals", normalizeVariable)
    };
}
function normalizeStep(j) {
    return {
        stepIndex: num(j, "stepIndex"),
        event: str(j, "event", ev.Line),
        line: num(j, "line"),
        function: str(j, "function"),
        frames: arr(j, "frames", normalizeFrame),
        objects: arr(j, "objects", normalizeObject),
        addedIds: strList(j, "addedIds"),
        removedIds: strList(j, "removedIds"),
        changedIds: strList(j, "changedIds"),
        stdoutDelta: str(j, "stdoutDelta"),
        diagnostic: str(j, "diagnostic")
    };
}
const DIAG_KINDS = ["compile_error", "runtime_error", "timeout", "step_limit", "backend_unavailable"];
function normalizeDiagnostic(j) {
    const k = str(j, "kind", "runtime_error");
    return {
        kind: DIAG_KINDS.includes(k) ? k : "runtime_error",
        line: num(j, "line", -1),
        message: str(j, "message")
    };
}
function normalizeTrace(j) {
    return {
        language: str(j, "language"),
        backend: str(j, "backend"),
        steps: arr(j, "steps", normalizeStep),
        diagnostics: arr(j, "diagnostics", normalizeDiagnostic),
        stdoutFull: str(j, "stdoutFull"),
        classViews: arr(j, "classViews", normalizeClassView)
    };
}

function normalizeMemberInfo(j) {
    return {
        name: str(j, "name"),
        type: str(j, "type"),
        value: str(j, "value"),
        isMethod: flag(j, "isMethod"),
        accessLevel: str(j, "accessLevel")
    };
}
function normalizeClassView(j) {
    const vtable = {};
    if (isObj(j) && isObj(j.vtable))
        for (const k of Object.keys(j.vtable))
            if (typeof j.vtable[k] === "string") vtable[k] = j.vtable[k];
    return {
        classname: str(j, "classname"),
        baseClass: str(j, "baseClass"),
        members: arr(j, "members", normalizeMemberInfo),
        methods: arr(j, "methods", normalizeMemberInfo),
        inheritance_depth: num(j, "inheritance_depth"),
        derived_classes: strList(j, "derived_classes"),
        vtable
    };
}

global.DS = global.DS || {};
Object.assign(global.DS, {
    vk, ck, ek, role, ev,
    isRef, targetId, findObject, findField,
    normalizeTrace, normalizeStep, normalizeDiagnostic, normalizeClassView
});
})(typeof globalThis !== "undefined" ? globalThis : this);