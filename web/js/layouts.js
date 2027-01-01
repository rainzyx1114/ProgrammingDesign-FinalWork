// Layout geometry, ported line-for-line from ui/graphics/layouts.cpp.
// Operation order is preserved so floating-point results match the C++ within
// 1e-6 (tests/web/parity.mjs). The 48-char nodeCell truncation counts UTF-8
// BYTES, like std::string::size, not UTF-16 units.
(function (global) {
"use strict";
const { ck, ek, role, vk, isRef, targetId, findObject, findField } = global.DS;

const kPi = 3.14159265358979323846;
const kCellW = 66.0, kCellH = 40.0, kGapX = 8.0, kGapY = 10.0;
const kCaptionH = 16.0, kRoleH = 16.0, kNodeW = 110.0, kRoleW = 40.0;
const kMaxGraphNodes = 30;

const utf8 = new TextEncoder();

function emptyLayout() { return { cells: [], edges: [], width: 0.0, height: 0.0 }; }

function makeCell(obj, e, x, y, w = kCellW, h = kCellH) {
    return {
        id: obj.id + "/" + e.key,
        text: e.value.display,
        caption: e.key,
        role: e.role,
        pos: { x, y },
        width: w,
        height: h,
        isKey: false,
        isRef: isRef(e.value),
        roleRight: false
    };
}

function layoutGrid(obj, perRow) {
    const out = emptyLayout();
    if (perRow < 1) perRow = 1;
    const n = obj.elements.length;
    const strideX = kCellW + kGapX;
    const strideY = kCellH + kCaptionH + kRoleH + kGapY;
    for (let i = 0; i < n; ++i) {
        const row = Math.floor(i / perRow);
        const col = i % perRow;
        out.cells.push(makeCell(obj, obj.elements[i], col * strideX, kCaptionH + row * strideY));
    }
    const cols = Math.min(n, perRow);
    const rows = n === 0 ? 0 : Math.ceil(n / perRow);
    out.width = cols > 0 ? cols * strideX - kGapX : 0.0;
    out.height = rows > 0 ? kCaptionH + rows * strideY - kGapY : 0.0;
    return out;
}

const POINTER_FIELDS = new Set(["next", "prev", "left", "right", "parent", "children", "adj"]);

function nodeCell(obj, x, y) {
    let text = "";
    let bytes = 0;
    for (const e of obj.elements) {
        if (isRef(e.value) || POINTER_FIELDS.has(e.key)) continue;
        const piece = (text ? ", " : "") + e.key + "=" + e.value.display;
        text += piece;
        bytes += utf8.encode(piece).length;
        if (bytes > 48) {
            text += ", ...";
            break;
        }
    }
    return {
        id: obj.id + "/node",
        text: text || obj.typeName,
        caption: obj.id,
        role: "",
        pos: { x, y },
        width: kNodeW,
        height: kCellH,
        isKey: false,
        isRef: false,
        roleRight: false
    };
}

function entryText(obj) {
    const key = findField(obj, "key");
    const value = findField(obj, "value");
    if (key && value && !isRef(value.value))
        return key.value.display + " : " + value.value.display;
    return nodeCell(obj, 0.0, 0.0).text;
}

function pointerTarget(obj, name) {
    const e = findField(obj, name);
    if (!e || !isRef(e.value)) return "";
    return targetId(e.value);
}

function adjacencyOf(step, obj) {
    const labels = [];
    const rows = [];
    const indexOf = new Map();
    for (const e of obj.elements) {
        if (labels.length >= kMaxGraphNodes) break;
        indexOf.set(e.key, labels.length);
        labels.push(e.key);
        rows.push([]);
        if (!isRef(e.value)) continue;
        const row = findObject(step, targetId(e.value));
        if (!row) continue;
        for (const n of row.elements) rows[rows.length - 1].push(n.value.display);
    }
    const out = labels.map(() => []);
    for (let i = 0; i < rows.length; ++i) {
        for (const token of rows[i]) {
            if (indexOf.has(token)) out[i].push(indexOf.get(token));
        }
    }
    return { labels, rows, out };
}

function layoutArray(obj, perRow = 16) { return layoutGrid(obj, perRow); }

function layoutMap(obj) {
    const out = emptyLayout();
    const keyW = kCellW * 1.4;
    const valW = kCellW * 1.8;
    const strideY = kCellH + kCaptionH + kGapY;
    let y = kCaptionH;
    for (const e of obj.elements) {
        const key = makeCell(obj, e, 0.0, y, keyW);
        key.id = obj.id + "/" + e.key + "#k";
        key.text = e.key;
        key.caption = "";
        key.isKey = true;
        key.isRef = false;

        const val = makeCell(obj, e, keyW + kGapX * 3, y, valW);
        val.caption = "";
        out.cells.push(key);
        out.cells.push(val);
        out.edges.push({ fromId: key.id, toId: val.id, label: "", kind: ek.Entry });
        y += strideY;
    }
    out.width = obj.elements.length === 0 ? 0.0 : keyW + kGapX * 3 + valW;
    out.height = obj.elements.length === 0 ? 0.0 : y - kGapY;
    return out;
}

function layoutStack(obj) {
    const out = emptyLayout();
    const strideY = kCellH + kCaptionH + kGapY;
    const n = obj.elements.length;
    for (let i = 0; i < n; ++i) {
        const e = obj.elements[i];
        const y = kCaptionH + (n - 1 - i) * strideY;
        const c = makeCell(obj, e, 0.0, y, kCellW * 1.6);
        c.roleRight = true;
        out.cells.push(c);
    }
    out.width = n > 0 ? kCellW * 1.6 + kRoleW : 0.0;
    out.height = n > 0 ? kCaptionH + n * strideY - kGapY : 0.0;
    return out;
}

function layoutQueue(obj) {
    const out = emptyLayout();
    const strideX = kCellW + kGapX;
    const n = obj.elements.length;
    for (let i = 0; i < n; ++i) {
        out.cells.push(makeCell(obj, obj.elements[i], i * strideX, kCaptionH));
    }
    out.width = n > 0 ? n * strideX - kGapX : 0.0;
    out.height = n > 0 ? kCaptionH + kCellH + kRoleH : 0.0;
    return out;
}

function layoutHeap(obj) {
    const out = emptyLayout();
    const n = obj.elements.length;
    if (n === 0) return out;

    const levelH = kCellH + kCaptionH + kRoleH + 26.0;
    const strideX = kCellW + kGapX * 2;

    const widths = new Array(n).fill(0.0);
    for (let i = n - 1; i >= 0; --i) {
        const l = 2 * i + 1;
        const r = 2 * i + 2;
        let w = strideX;
        if (l < n && r < n) w = widths[l] + widths[r];
        else if (l < n) w = widths[l];
        widths[i] = Math.max(w, strideX);
    }

    function place(i, x0, depth) {
        if (i >= n) return;
        const span = widths[i];
        const c = makeCell(obj, obj.elements[i], x0 + (span - kCellW) / 2.0, kCaptionH + depth * levelH);
        if (depth === 0) c.role = role.Top;
        out.cells.push(c);
        const l = 2 * i + 1;
        const r = 2 * i + 2;
        if (l < n) {
            place(l, x0, depth + 1);
            out.edges.push({ fromId: c.id, toId: obj.id + "/" + obj.elements[l].key, label: "", kind: ek.Left });
        }
        if (r < n) {
            place(r, x0 + widths[l], depth + 1);
            out.edges.push({ fromId: c.id, toId: obj.id + "/" + obj.elements[r].key, label: "", kind: ek.Right });
        }
    }
    place(0, 0.0, 0);

    let maxX = 0.0, maxY = 0.0;
    for (const c of out.cells) {
        maxX = Math.max(maxX, c.pos.x + c.width);
        maxY = Math.max(maxY, c.pos.y + c.height + kRoleH);
    }
    out.width = maxX;
    out.height = maxY;
    return out;
}

function layoutObject(obj) {
    if (obj.elements.length === 0) {
        const out = emptyLayout();
        out.cells.push({
            id: obj.id + "/empty", text: "（空）", caption: "", role: "",
            pos: { x: 0.0, y: kCaptionH }, width: kCellW, height: kCellH,
            isKey: false, isRef: false, roleRight: false
        });
        out.width = kCellW;
        out.height = kCaptionH + kCellH;
        return out;
    }
    const kind = obj.kind || obj.kindHint;
    if (kind === ck.Stack) return layoutStack(obj);
    if (kind === ck.Heap) return layoutHeap(obj);
    if (kind === ck.Queue || kind === ck.Deque) return layoutQueue(obj);
    if (kind === ck.HashMap || kind === ck.Map) return layoutMap(obj);
    if (kind === ck.Set) return layoutGrid(obj, 12);
    return layoutGrid(obj, 16);
}

function layoutLinkedList(step, group) {
    const out = emptyLayout();
    const strideX = kNodeW + 46.0;
    let x = 0.0;
    let prevId = "";
    for (let i = 0; i < group.members.length; ++i) {
        const obj = findObject(step, group.members[i]);
        if (!obj) continue;
        const c = nodeCell(obj, x, kCaptionH);
        if (i === 0) c.role = role.Head;
        if (i + 1 === group.members.length) c.role = role.Tail;
        out.cells.push(c);
        if (prevId) out.edges.push({ fromId: prevId, toId: c.id, label: "next", kind: ek.Next });
        const prev = pointerTarget(obj, "prev");
        if (prev && i > 0)
            out.edges.push({ fromId: c.id, toId: prev + "/node", label: "prev", kind: ek.Prev });
        prevId = c.id;
        x += strideX;
    }
    out.width = out.cells.length === 0 ? 0.0 : x - 46.0;
    out.height = out.cells.length === 0 ? 0.0 : kCaptionH + kCellH + kRoleH;
    return out;
}

function layoutTree(step, group) {
    const out = emptyLayout();
    if (group.members.length === 0) return out;

    const levelH = kCellH + kCaptionH + kRoleH + 26.0;

    const widths = new Map();
    const visiting = new Set();

    function widthOf(id) {
        if (!id) return 0.0;
        if (widths.has(id)) return widths.get(id);
        const obj = findObject(step, id);
        if (!obj || visiting.has(id)) return kNodeW;
        visiting.add(id);
        const l = widthOf(pointerTarget(obj, "left"));
        const r = widthOf(pointerTarget(obj, "right"));
        visiting.delete(id);
        let w = kNodeW;
        if (l > 0.0 && r > 0.0) w = l + kGapX * 2 + r;
        else if (l > 0.0) w = l;
        else if (r > 0.0) w = r;
        widths.set(id, w);
        return w;
    }

    const placed = new Set();
    function place(id, x0, depth) {
        if (!id || placed.has(id)) return;
        const obj = findObject(step, id);
        if (!obj) return;
        placed.add(id);

        const l = pointerTarget(obj, "left");
        const r = pointerTarget(obj, "right");
        const wl = widthOf(l);
        const wr = widthOf(r);
        const span = Math.max(widthOf(id), kNodeW);

        const c = nodeCell(obj, x0 + (span - kNodeW) / 2.0, kCaptionH + depth * levelH);
        if (depth === 0) c.role = role.Root;
        out.cells.push(c);

        if (wl > 0.0) {
            place(l, x0, depth + 1);
            out.edges.push({ fromId: c.id, toId: l + "/node", label: "left", kind: ek.Left });
        }
        if (wr > 0.0) {
            place(r, x0 + (wl > 0.0 ? wl + kGapX * 2 : 0.0), depth + 1);
            out.edges.push({ fromId: c.id, toId: r + "/node", label: "right", kind: ek.Right });
        }
    }

    place(group.rootId, 0.0, 0);

    let maxX = 0.0, maxY = 0.0;
    for (const c of out.cells) {
        maxX = Math.max(maxX, c.pos.x + c.width);
        maxY = Math.max(maxY, c.pos.y + c.height + kRoleH);
    }
    out.width = maxX;
    out.height = maxY;
    return out;
}

function layoutGraphCircular(step, obj) {
    const out = emptyLayout();
    const adj = adjacencyOf(step, obj);
    const n = adj.labels.length;
    if (n === 0) return out;

    const spacing = kCellW + kRoleW + 10.0;
    const radius = n < 2 ? 0.0 : spacing / (2.0 * Math.sin(kPi / n));
    const cx = radius + kCellW / 2.0;
    const cy = radius + kCellH / 2.0 + kCaptionH;

    for (let i = 0; i < n; ++i) {
        const angle = -kPi / 2.0 + 2.0 * kPi * i / n;
        out.cells.push({
            id: obj.id + "/v" + i,
            text: adj.labels[i],
            caption: "",
            role: obj.elements[i].role,
            pos: {
                x: cx + radius * Math.cos(angle) - kCellW / 2.0,
                y: cy + radius * Math.sin(angle) - kCellH / 2.0
            },
            width: kCellW, height: kCellH,
            isKey: true, isRef: false, roleRight: true
        });
    }
    for (let i = 0; i < n; ++i) {
        for (const j of adj.out[i]) {
            out.edges.push({ fromId: obj.id + "/v" + i, toId: obj.id + "/v" + j, label: "", kind: ek.Adj });
        }
    }
    out.width = 2.0 * radius + kCellW + kRoleW;
    out.height = 2.0 * radius + kCellH + kCaptionH;
    return out;
}

function layoutGraphMatrix(step, obj) {
    const out = emptyLayout();
    const n = Math.min(obj.elements.length, kMaxGraphNodes);
    if (n === 0) return out;

    const strideX = kCellW + kGapX;
    const strideY = kCellH + kCaptionH + kGapY;

    for (let j = 0; j < n; ++j) {
        out.cells.push({
            id: obj.id + "/hc" + j, text: String(j), caption: "", role: "",
            pos: { x: (j + 1) * strideX, y: kCaptionH }, width: kCellW, height: kCellH,
            isKey: true, isRef: false, roleRight: false
        });
    }
    for (let i = 0; i < n; ++i) {
        const y = kCaptionH + (i + 1) * strideY;
        out.cells.push({
            id: obj.id + "/hr" + i, text: obj.elements[i].key, caption: "", role: "",
            pos: { x: 0.0, y }, width: kCellW, height: kCellH,
            isKey: true, isRef: false, roleRight: false
        });

        let row = null;
        const v = obj.elements[i].value;
        if (isRef(v)) row = findObject(step, targetId(v));
        for (let j = 0; j < n; ++j) {
            out.cells.push({
                id: obj.id + "/m" + i + "," + j,
                text: row && j < row.elements.length ? row.elements[j].value.display : "-",
                caption: "", role: "",
                pos: { x: (j + 1) * strideX, y }, width: kCellW, height: kCellH,
                isKey: false, isRef: false, roleRight: false
            });
        }
    }
    out.width = (n + 1) * strideX - kGapX;
    out.height = kCaptionH + (n + 1) * strideY - kGapY;
    return out;
}

function layoutHashBuckets(step, obj) {
    const out = emptyLayout();
    const keyW = kCellW;
    const strideX = kNodeW + kGapX;
    const strideY = kCellH + kCaptionH + kGapY;
    let y = kCaptionH;
    let maxX = 0.0;

    for (const e of obj.elements) {
        const bucketId = obj.id + "/b" + e.key;
        out.cells.push({
            id: bucketId, text: e.key, caption: "bucket", role: "",
            pos: { x: 0.0, y }, width: keyW, height: kCellH,
            isKey: true, isRef: false, roleRight: false
        });

        const texts = [];
        let prevId = bucketId;
        if (!isRef(e.value)) {
            if (e.value.kind !== vk.None && e.value.display)
                texts.push(e.value.display);
        } else {
            let head = findObject(step, targetId(e.value));
            const seen = new Set();
            while (head && texts.length < 32 && !seen.has(head.id)) {
                seen.add(head.id);
                const next = findField(head, "next");
                if (next) {
                    texts.push(entryText(head));
                    head = isRef(next.value) ? findObject(step, targetId(next.value)) : null;
                } else {
                    for (const item of head.elements) texts.push(item.value.display);
                    head = null;
                }
            }
        }
        for (let i = 0; i < texts.length; ++i) {
            const id = obj.id + "/b" + e.key + "/" + i;
            out.cells.push({
                id, text: texts[i], caption: "", role: "",
                pos: { x: keyW + kGapX * 3 + i * strideX, y }, width: kNodeW, height: kCellH,
                isKey: false, isRef: false, roleRight: false
            });
            out.edges.push({ fromId: prevId, toId: id, label: "", kind: ek.Next });
            prevId = id;
        }
        maxX = Math.max(maxX, keyW + kGapX * 3 + texts.length * strideX);
        y += strideY;
    }
    out.width = obj.elements.length === 0 ? 0.0 : Math.max(maxX - kGapX, keyW);
    out.height = obj.elements.length === 0 ? 0.0 : y - kGapY;
    return out;
}

function layoutCircularQueue(obj) {
    const out = emptyLayout();
    const n = obj.elements.length;
    if (n === 0) return out;

    const spacing = kCellW + kRoleW + 16.0;
    const radius = n < 2 ? 0.0 : spacing / (2.0 * Math.sin(kPi / n));
    const cx = radius + kCellW / 2.0;
    const cy = radius + kCellH / 2.0 + kCaptionH;

    for (let i = 0; i < n; ++i) {
        const angle = -kPi / 2.0 + 2.0 * kPi * i / n;
        const c = makeCell(obj, obj.elements[i],
                           cx + radius * Math.cos(angle) - kCellW / 2.0,
                           cy + radius * Math.sin(angle) - kCellH / 2.0);
        c.roleRight = true;
        out.cells.push(c);
    }
    out.width = 2.0 * radius + kCellW + kRoleW;
    out.height = 2.0 * radius + kCellH + kCaptionH;
    return out;
}

function layoutGroup(step, group) {
    const root = findObject(step, group.rootId);
    if (!root) return emptyLayout();
    if (group.kind === ck.CircularQueue) return layoutCircularQueue(root);
    if (group.kind === ck.Graph) {
        return group.variant === "matrix" ? layoutGraphMatrix(step, root)
                                          : layoutGraphCircular(step, root);
    }
    if (group.kind === ck.HashMap && group.variant === "chained")
        return layoutHashBuckets(step, root);
    if (group.members.length > 1) {
        if (group.kind === ck.LinkedList) return layoutLinkedList(step, group);
        if (group.kind === ck.Tree) return layoutTree(step, group);
    }
    return layoutObject(root);
}

global.DS.layouts = {
    kCellW, kCellH, kGapX, kGapY, kCaptionH, kRoleH, kNodeW, kRoleW, kMaxGraphNodes,
    layoutArray, layoutMap, layoutStack, layoutQueue, layoutHeap, layoutObject,
    layoutLinkedList, layoutTree, layoutGraphCircular, layoutGraphMatrix,
    layoutHashBuckets, layoutCircularQueue, layoutGroup
};
})(typeof globalThis !== "undefined" ? globalThis : this);