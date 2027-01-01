// Scene assembly + SVG rendering, ported from ui/graphics/scene_builder.cpp
// (computeTarget / prettyType / objectTitle) and ds_items.cpp (cell painting,
// edge paths, arrow heads). Title width uses canvas measureText instead of
// QFontMetrics -- an appearance-only difference, excluded from parity.
(function (global) {
"use strict";
const { ck, ek, role, isRef, targetId, findObject } = global.DS;
const { kTitleH, kObjectGap } = { kTitleH: 34.0, kObjectGap: 26.0 };
const kTransitionMs = 180;
const kFlashMs = 320;
const { kCaptionH, kRoleH, kRoleW } = global.DS.layouts;

const KIND_LABELS = {
    [ck.Array]: "数组", [ck.List]: "列表", [ck.LinkedList]: "链表", [ck.Stack]: "栈",
    [ck.Queue]: "队列", [ck.Deque]: "双端队列", [ck.CircularQueue]: "循环队列",
    [ck.Tree]: "树", [ck.Heap]: "堆", [ck.Graph]: "图", [ck.HashMap]: "哈希表",
    [ck.Map]: "映射", [ck.Set]: "集合", [ck.Object]: "对象"
};
function kindLabel(kind) { return KIND_LABELS[kind] || ""; }

// --- prettyType, ported from scene_builder.cpp -----------------------------
function keepTemplateArgs(s, name, keep) {
    let at = 0;
    while ((at = s.indexOf(name + "<", at)) >= 0) {
        const open = at + name.length;
        let depth = 0;
        let close = -1;
        let start = open + 1;
        const args = [];
        for (let i = open; i < s.length; ++i) {
            const ch = s[i];
            if (ch === "<") ++depth;
            else if (ch === ">") {
                --depth;
                if (depth === 0) {
                    close = i;
                    args.push(s.slice(start, i));
                    break;
                }
            } else if (ch === "," && depth === 1) {
                args.push(s.slice(start, i));
                start = i + 1;
            }
        }
        if (close < 0) break;
        if (args.length <= keep) {
            at = close;
            continue;
        }
        const kept = args.slice(0, keep).join(", ");
        s = s.slice(0, open + 1) + kept + s.slice(close);
        at = open + 1 + kept.length;
    }
    return s;
}

function prettyType(raw) {
    let s = raw;
    let at = 0;
    const noise = "std::allocator";
    while ((at = s.indexOf(noise, at)) >= 0) {
        const open = s.indexOf("<", at);
        if (open < 0) break;
        let depth = 0;
        let close = open;
        for (; close < s.length; ++close) {
            if (s[close] === "<") ++depth;
            else if (s[close] === ">") { --depth; if (depth === 0) break; }
        }
        if (depth !== 0) break;
        let from = at;
        while (from > 0 && (s[from - 1] === " " || s[from - 1] === ",")) --from;
        s = s.slice(0, from) + s.slice(close + 1);
        at = from;
    }

    for (const name of ["std::__cxx11::basic_string", "std::basic_string"]) {
        s = keepTemplateArgs(s, name, 1);
        s = s.split(name + "<char>").join("std::string");
    }
    for (const name of ["std::stack", "std::queue", "std::priority_queue", "std::set",
                        "std::multiset", "std::unordered_set", "std::unordered_multiset"])
        s = keepTemplateArgs(s, name, 1);
    for (const name of ["std::map", "std::multimap", "std::unordered_map", "std::unordered_multimap"])
        s = keepTemplateArgs(s, name, 2);

    s = s.split(" >").join(">").split(" ,").join(",");
    return s.replace(/\s+/g, " ").trim();
}

function objectTitle(obj, group) {
    let text = prettyType(obj.typeName);
    const label = kindLabel(group.kind);
    if (label) text += "  ·  " + label;
    if (group.members.length > 1 && group.kind !== ck.Graph && group.kind !== ck.HashMap)
        text += "  ·  " + group.members.length + " 节点";
    if (obj.truncated)
        text += "  (显示 " + obj.elements.length + " / 共 " + obj.totalSize + ")";
    if (group.confidence < global.DS.infer.kConfidenceThreshold)
        text += "  ·  推断置信度 " + group.confidence.toFixed(1);
    return text;
}

// --- computeTarget, ported from SceneBuilder::computeTarget ----------------
function computeTarget(step, overrides, measureTitle) {
    const target = { titles: [], cells: [], links: [], laneX: 0.0, bounds: null };
    const anchor = new Map();
    const cellIds = new Set();
    const drawn = new Set();
    let y = 0.0;
    let maxWidth = 0.0;

    for (const group of global.DS.infer.groupStep(step, overrides)) {
        const root = findObject(step, group.rootId);
        if (!root) continue;
        const layout = global.DS.layouts.layoutGroup(step, group);
        const objId = group.rootId;

        const title = objectTitle(root, group);
        target.titles.push({ id: objId, text: title, pos: { x: 0.0, y } });
        maxWidth = Math.max(maxWidth, measureTitle(title));

        for (const cell of layout.cells) {
            const placed = Object.assign({}, cell, {
                pos: { x: cell.pos.x, y: cell.pos.y + y + kTitleH }
            });
            target.cells.push(placed);
            cellIds.add(placed.id);
            if (!anchor.has(objId)) anchor.set(objId, placed.id);
        }
        for (const id of group.members) {
            drawn.add(id);
            if (!anchor.has(id) && anchor.has(objId)) anchor.set(id, anchor.get(objId));
            const nodeCell = id + "/node";
            if (cellIds.has(nodeCell)) anchor.set(id, nodeCell);
        }
        for (const e of layout.edges)
            target.links.push({ from: e.fromId, to: e.toId, label: e.label, kind: e.kind });

        y += kTitleH + layout.height + kObjectGap;
        maxWidth = Math.max(maxWidth, layout.width);
    }

    for (const obj of step.objects) {
        const objId = obj.id;
        if (drawn.has(objId) && cellIds.has(objId + "/node")) continue;
        for (const e of obj.elements) {
            if (!isRef(e.value)) continue;
            const toObj = targetId(e.value);
            if (!anchor.has(toObj)) continue;
            const fromCell = objId + "/" + e.key;
            if (!cellIds.has(fromCell)) continue;
            target.links.push({ from: fromCell, to: anchor.get(toObj), label: e.key, kind: ek.Ref });
        }
    }

    const seen = new Set();
    target.links = target.links.filter((l) => {
        const key = l.from + ">" + l.to + ":" + l.kind;
        if (seen.has(key)) return false;
        seen.add(key);
        return true;
    });

    let width = Math.max(maxWidth, 160.0);
    const hasRef = target.links.some((l) => l.kind === ek.Ref);
    if (hasRef) {
        target.laneX = width + 24.0;
        width = target.laneX + 8.0;
    }
    target.bounds = { x: 0, y: 0, width, height: Math.max(y - kObjectGap, 40.0) };
    return target;
}

// --- SVG rendering -----------------------------------------------------------
const SVG_NS = "http://www.w3.org/2000/svg";
const VALUE_FONT = "13.3px system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif";
const SMALL_FONT = "10px system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif";
const TITLE_FONT = "bold 12.7px system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif";

const measureCtx = document.createElement("canvas").getContext("2d");
function textWidth(text, font) {
    measureCtx.font = font;
    return measureCtx.measureText(text).width;
}
function elide(text, width, font) {
    if (textWidth(text, font) <= width) return text;
    let t = text;
    while (t.length > 1 && textWidth(t + "…", font) > width) t = t.slice(0, -1);
    return t + "…";
}

function svgEl(tag, attrs) {
    const el = document.createElementNS(SVG_NS, tag);
    for (const k in attrs) el.setAttribute(k, attrs[k]);
    return el;
}

const EDGE_COLORS = {
    next: "#2563EB", left: "#059669", right: "#059669", entry: "#8B5CF6",
    prev: "#F59E0B", adj: "#0EA5E9", ref: "#9CA3AF"
};

function rimPoint(box, toward) {
    const c = { x: box.x + box.w / 2, y: box.y + box.h / 2 };
    const d = { x: toward.x - c.x, y: toward.y - c.y };
    if (Math.abs(d.x) < 1e-12 && Math.abs(d.y) < 1e-12) return c;
    const sx = Math.abs(d.x) < 1e-12 ? 1e9 : (box.w / 2) / Math.abs(d.x);
    const sy = Math.abs(d.y) < 1e-12 ? 1e9 : (box.h / 2) / Math.abs(d.y);
    const s = Math.min(sx, sy);
    return { x: c.x + d.x * s, y: c.y + d.y * s };
}

function arrowHeadPoints(tail, tip) {
    const angle = Math.atan2(-(tip.y - tail.y), tip.x - tail.x);
    const size = 7.0;
    const p1 = { x: tip.x - Math.cos(angle + 0.4) * size, y: tip.y + Math.sin(angle + 0.4) * size };
    const p2 = { x: tip.x - Math.cos(angle - 0.4) * size, y: tip.y + Math.sin(angle - 0.4) * size };
    return [tip, p1, p2].map((p) => p.x.toFixed(2) + "," + p.y.toFixed(2)).join(" ");
}

// Returns {d, head} for one edge, mirroring EdgeItem::updatePath.
function edgePath(from, to, kind, laneX) {
    const a = { x: from.x + from.w / 2, y: from.y + from.h / 2 };
    const b = { x: to.x + to.w / 2, y: to.y + to.h / 2 };

    if (from.x === to.x && from.y === to.y && from.w === to.w && from.h === to.h) {
        const start = { x: from.x + from.w - 8, y: from.y };
        const end = { x: from.x + 8, y: from.y };
        const c1 = { x: start.x + 14, y: start.y - 30 };
        const c2 = { x: end.x - 14, y: end.y - 30 };
        return {
            d: `M ${start.x} ${start.y} C ${c1.x} ${c1.y}, ${c2.x} ${c2.y}, ${end.x} ${end.y}`,
            head: arrowHeadPoints(c2, end)
        };
    }

    if (laneX > 0 && kind === "ref") {
        const start = { x: from.x + from.w, y: a.y };
        const end = { x: to.x + to.w, y: b.y };
        return {
            d: `M ${start.x} ${start.y} L ${laneX} ${a.y} L ${laneX} ${b.y} L ${end.x} ${end.y}`,
            head: arrowHeadPoints({ x: laneX, y: b.y }, end)
        };
    }

    if (kind === "adj") {
        const start = rimPoint(from, b);
        const end = rimPoint(to, a);
        return {
            d: `M ${start.x} ${start.y} L ${end.x} ${end.y}`,
            head: arrowHeadPoints(start, end)
        };
    }

    const vertical = kind === "left" || kind === "right" ||
        (kind !== "next" && kind !== "prev" && Math.abs(b.x - a.x) < Math.abs(b.y - a.y));
    let start, end;
    if (!vertical) {
        start = { x: b.x > a.x ? from.x + from.w : from.x, y: a.y };
        end = { x: b.x > a.x ? to.x : to.x + to.w, y: b.y };
    } else {
        start = { x: a.x, y: b.y > a.y ? from.y + from.h + kRoleH + 2 : from.y - kCaptionH - 2 };
        end = { x: b.x, y: b.y > a.y ? to.y - kCaptionH - 2 : to.y + to.h + kRoleH + 2 };
    }

    if (kind === "prev") {
        const dx = end.x - start.x, dy = end.y - start.y;
        const len = Math.hypot(dx, dy);
        if (len > 0) {
            const n = { x: -dy / len * 14.0, y: dx / len * 14.0 };
            start = { x: start.x + n.x, y: start.y + n.y };
            end = { x: end.x + n.x, y: end.y + n.y };
        }
    }

    return {
        d: `M ${start.x} ${start.y} L ${end.x} ${end.y}`,
        head: arrowHeadPoints(start, end)
    };
}

function roleMarker(r) {
    if (r === "current") return "cur";
    return ["head", "tail", "top", "front", "rear", "root", "bucket"].includes(r) ? r : "";
}

class SceneView {
    constructor(container) {
        this.svg = svgEl("svg", { preserveAspectRatio: "xMidYMid meet" });
        this.svg.style.width = "100%";
        this.svg.style.height = "100%";
        this.svg.style.display = "block";
        this.svg.style.touchAction = "none";
        this.gEdges = svgEl("g", {});
        this.gCells = svgEl("g", {});
        this.gTitles = svgEl("g", {});
        this.svg.append(this.gEdges, this.gCells, this.gTitles);
        container.appendChild(this.svg);

        this.cells = new Map();   // id -> {g, rect, value, caption, roleText, spec, x, y, opacity}
        this.titles = new Map();
        this.edges = [];
        this.lastStep = -1;
        this.laneX = 0;
        this.bounds = { x: 0, y: 0, width: 160, height: 40 };
        this.view = { x: -16, y: -16, w: 200, h: 80 };
        this.anim = null;
        this.onUserAdjust = null;
        this._bindNavigation();
        document.addEventListener("ds:motionchange", () => {
            this._stopAnim();
            if (global.DS.ui && !global.DS.ui.motionAllowed()) {
                for (const item of this.cells.values()) {
                    clearTimeout(item.flashTimer);
                    item.flashing = false;
                    this._paintCell(item);
                }
            }
        });
        this.applyView();
    }

    // --- zoom / pan ---------------------------------------------------------
    _bindNavigation() {
        this.svg.addEventListener("wheel", (ev) => {
            ev.preventDefault();
            if (this.onUserAdjust) this.onUserAdjust();
            const factor = ev.deltaY > 0 ? 1.15 : 1 / 1.15;
            const rect = this.svg.getBoundingClientRect();
            const fx = (ev.clientX - rect.left) / rect.width;
            const fy = (ev.clientY - rect.top) / rect.height;
            const px = this.view.x + fx * this.view.w;
            const py = this.view.y + fy * this.view.h;
            this.view.w *= factor;
            this.view.h *= factor;
            this.view.x = px - fx * this.view.w;
            this.view.y = py - fy * this.view.h;
            this.applyView();
        }, { passive: false });

        let drag = null;
        this.svg.addEventListener("pointerdown", (ev) => {
            if (ev.button !== 0) return;
            drag = { x: ev.clientX, y: ev.clientY, view: Object.assign({}, this.view), moved: false };
            this.svg.setPointerCapture(ev.pointerId);
        });
        this.svg.addEventListener("pointermove", (ev) => {
            if (!drag) return;
            if (!drag.moved && Math.hypot(ev.clientX - drag.x, ev.clientY - drag.y) < 2) return;
            if (!drag.moved && this.onUserAdjust) this.onUserAdjust();
            drag.moved = true;
            const rect = this.svg.getBoundingClientRect();
            this.view.x = drag.view.x - (ev.clientX - drag.x) * drag.view.w / rect.width;
            this.view.y = drag.view.y - (ev.clientY - drag.y) * drag.view.h / rect.height;
            this.applyView();
        });
        const endDrag = () => { drag = null; };
        this.svg.addEventListener("pointerup", endDrag);
        this.svg.addEventListener("pointercancel", endDrag);
    }

    applyView() {
        this.svg.setAttribute("viewBox", `${this.view.x} ${this.view.y} ${this.view.w} ${this.view.h}`);
    }

    fitToWindow() {
        const b = this.bounds;
        this.view = { x: b.x - 16, y: b.y - 16, w: b.width + 40, h: b.height + 40 };
        this.applyView();
    }

    // --- cell items -----------------------------------------------------------
    _makeCell(spec) {
        const g = svgEl("g", {});
        const caption = svgEl("text", {
            "text-anchor": "middle", "dominant-baseline": "central",
            fill: "#6B7280", "font-size": "10", "font-family": "system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif"
        });
        const rect = svgEl("rect", { rx: 5, ry: 5, "stroke-width": 1.2 });
        const value = svgEl("text", {
            "text-anchor": "middle", "dominant-baseline": "central",
            fill: "#111827", "font-size": "13.3", "font-family": "system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif"
        });
        const roleText = svgEl("text", {
            "dominant-baseline": "central",
            fill: "#B45309", "font-size": "10", "font-family": "system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif"
        });
        g.append(caption, rect, value, roleText);
        this.gCells.appendChild(g);
        const item = { g, rect, value, caption, roleText, spec, x: spec.pos.x, y: spec.pos.y, opacity: 1, flashTimer: 0 };
        this._paintCell(item);
        this._placeCell(item);
        return item;
    }

    _paintCell(item) {
        const s = item.spec;
        let fill = s.isKey ? "#EDE9FE" : "#FFFFFF";
        let border = s.isKey ? "#8B5CF6" : "#94A3B8";
        if (s.isRef) { fill = "#EFF6FF"; border = "#3B82F6"; }
        if (item.flashing) { fill = "#FEF3C7"; border = "#F59E0B"; }
        item.rect.setAttribute("width", s.width);
        item.rect.setAttribute("height", s.height);
        item.rect.setAttribute("fill", fill);
        item.rect.setAttribute("stroke", border);
        item.rect.setAttribute("stroke-width", item.flashing ? 2.0 : 1.2);

        item.value.setAttribute("x", s.width / 2);
        item.value.setAttribute("y", s.height / 2);
        item.value.textContent = elide(s.text, s.width - 8, VALUE_FONT);

        if (s.caption) {
            item.caption.setAttribute("x", s.width / 2);
            item.caption.setAttribute("y", -kCaptionH / 2);
            item.caption.textContent = elide(s.caption, s.width, SMALL_FONT);
            item.caption.style.display = "";
        } else {
            item.caption.style.display = "none";
        }

        const marker = roleMarker(s.role);
        if (marker) {
            if (s.roleRight) {
                item.roleText.setAttribute("x", s.width + 4);
                item.roleText.setAttribute("y", s.height / 2);
                item.roleText.setAttribute("text-anchor", "start");
            } else {
                item.roleText.setAttribute("x", s.width / 2);
                item.roleText.setAttribute("y", s.height + 1 + kRoleH / 2);
                item.roleText.setAttribute("text-anchor", "middle");
            }
            item.roleText.textContent = marker;
            item.roleText.style.display = "";
        } else {
            item.roleText.style.display = "none";
        }
    }

    _placeCell(item) {
        item.g.setAttribute("transform", `translate(${item.x},${item.y})`);
        item.g.setAttribute("opacity", item.opacity);
    }

    _flash(item) {
        if (global.DS.ui && !global.DS.ui.motionAllowed()) {
            item.flashing = false;
            this._paintCell(item);
            return;
        }
        item.flashing = true;
        this._paintCell(item);
        clearTimeout(item.flashTimer);
        item.flashTimer = setTimeout(() => {
            item.flashing = false;
            this._paintCell(item);
        }, kFlashMs);
    }

    _cellRect(item) {
        return { x: item.x, y: item.y, w: item.spec.width, h: item.spec.height };
    }

    // --- edges -----------------------------------------------------------------
    _rebuildEdges(links, laneX) {
        for (const e of this.edges) e.g.remove();
        this.edges = [];
        this.laneX = laneX;
        for (const l of links) {
            if (!this.cells.has(l.from) || !this.cells.has(l.to)) continue;
            const color = EDGE_COLORS[l.kind] || "#9CA3AF";
            const g = svgEl("g", {});
            const path = svgEl("path", { fill: "none", stroke: color, "stroke-width": 1.6 });
            const head = svgEl("polygon", { fill: color, stroke: "none" });
            g.append(path, head);
            this.gEdges.appendChild(g);
            this.edges.push({ g, path, head, from: l.from, to: l.to, kind: l.kind });
        }
        this._updateEdgePaths();
    }

    _updateEdgePaths() {
        for (const e of this.edges) {
            const from = this.cells.get(e.from);
            const to = this.cells.get(e.to);
            if (!from || !to) continue;
            const p = edgePath(this._cellRect(from), this._cellRect(to), e.kind, this.laneX);
            e.path.setAttribute("d", p.d);
            e.head.setAttribute("points", p.head);
        }
    }

    _syncTitles(titles) {
        const wanted = new Set();
        for (const t of titles) {
            wanted.add(t.id);
            let item = this.titles.get(t.id);
            if (!item) {
                item = svgEl("text", {
                    fill: "#374151", "font-size": "12.7", "font-weight": "bold",
                    "font-family": "system-ui, 'Segoe UI', 'Microsoft YaHei', sans-serif"
                });
                this.gTitles.appendChild(item);
                this.titles.set(t.id, item);
            }
            item.textContent = t.text;
            item.setAttribute("x", t.pos.x);
            item.setAttribute("y", t.pos.y + 12);
        }
        for (const [id, item] of Array.from(this.titles)) {
            if (!wanted.has(id)) {
                item.remove();
                this.titles.delete(id);
            }
        }
    }

    // --- animation ---------------------------------------------------------------
    _stopAnim() {
        if (this.anim) {
            cancelAnimationFrame(this.anim.raf);
            this._finishMoves(this.anim.moves, this.anim.dying);
            this.anim = null;
        }
    }

    _finishMoves(moves, dying) {
        for (const m of moves) {
            m.item.x = m.to.x;
            m.item.y = m.to.y;
            m.item.opacity = m.opacityTo;
            this._placeCell(m.item);
        }
        for (const item of dying) {
            item.g.remove();
            this.cells.delete(item.spec.id);
        }
        this._updateEdgePaths();
    }

    _startAnim(moves, dying) {
        if (global.DS.ui && !global.DS.ui.motionAllowed()) {
            this._finishMoves(moves, dying);
            return;
        }
        const t0 = performance.now();
        const tick = (now) => {
            if (!this.anim) return;
            const t = Math.min((now - t0) / kTransitionMs, 1.0);
            const eased = 1 - Math.pow(1 - t, 3);
            for (const m of moves) {
                m.item.x = m.from.x + (m.to.x - m.from.x) * eased;
                m.item.y = m.from.y + (m.to.y - m.from.y) * eased;
                m.item.opacity = m.opacityFrom + (m.opacityTo - m.opacityFrom) * eased;
                this._placeCell(m.item);
            }
            for (const item of dying) {
                item.opacity = 1.0 - eased;
                this._placeCell(item);
            }
            this._updateEdgePaths();
            if (t < 1.0) {
                this.anim.raf = requestAnimationFrame(tick);
            } else {
                this._finishMoves(moves, dying);
                this.anim = null;
            }
        };
        this.anim = { raf: requestAnimationFrame(tick), moves, dying };
    }

    finish() { this._stopAnim(); }

    // --- entry point -----------------------------------------------------------------
    render(step, overrides, animate) {
        this._stopAnim();
        const target = computeTarget(step, overrides, (t) => textWidth(t, TITLE_FONT));
        const incremental = animate && this.lastStep >= 0 && step.stepIndex === this.lastStep + 1;

        if (!incremental) {
            for (const item of this.cells.values()) {
                clearTimeout(item.flashTimer);
                item.g.remove();
            }
            this.cells.clear();
            for (const item of this.titles.values()) item.remove();
            this.titles.clear();
            for (const spec of target.cells) this.cells.set(spec.id, this._makeCell(spec));
            this._syncTitles(target.titles);
            this._rebuildEdges(target.links, target.laneX);
        } else {
            const wanted = new Map(target.cells.map((c) => [c.id, c]));
            const dying = [];
            for (const [id, item] of Array.from(this.cells)) {
                if (!wanted.has(id)) {
                    this.cells.delete(id);
                    clearTimeout(item.flashTimer);
                    dying.push(item);
                }
            }
            this._syncTitles(target.titles);
            const moves = [];
            for (const spec of target.cells) {
                const pos = { x: spec.pos.x, y: spec.pos.y };
                let item = this.cells.get(spec.id);
                if (!item) {
                    item = this._makeCell(spec);
                    this.cells.set(spec.id, item);
                    item.opacity = 0;
                    this._placeCell(item);
                    moves.push({ item, from: pos, to: pos, opacityFrom: 0, opacityTo: 1 });
                    continue;
                }
                const changed = item.spec.text !== spec.text;
                item.spec = spec;
                this._paintCell(item);
                moves.push({ item, from: { x: item.x, y: item.y }, to: pos, opacityFrom: item.opacity, opacityTo: 1 });
                if (changed) this._flash(item);
            }
            this._rebuildEdges(target.links, target.laneX);
            if (moves.length || dying.length) this._startAnim(moves, dying);
        }

        this.bounds = target.bounds;
        this.lastStep = step.stepIndex;
        return target;
    }

    reset() {
        this._stopAnim();
        for (const item of this.cells.values()) {
            clearTimeout(item.flashTimer);
            item.g.remove();
        }
        this.cells.clear();
        for (const item of this.titles.values()) item.remove();
        this.titles.clear();
        for (const e of this.edges) e.g.remove();
        this.edges = [];
        this.lastStep = -1;
    }
}

global.DS.scene = { computeTarget, prettyType, objectTitle, kindLabel, SceneView, edgePath, elide, textWidth, TITLE_FONT };
})(typeof globalThis !== "undefined" ? globalThis : this);