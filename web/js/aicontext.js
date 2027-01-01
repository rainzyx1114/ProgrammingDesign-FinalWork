// Grounded AI context ported from code_analysis/src/ai_context_builder.cpp.
// Budgets are UTF-8 byte counts (std::string::size), so truncation operates on
// TextEncoder bytes and never cuts inside a multi-byte character.
// Requires model.js (ck/ev/role vocabulary) loaded first.
(function (global) {
"use strict";

const DS = global.DS;
const ck = DS.ck, ev = DS.ev, role = DS.role;

const kSourceBudget = 6000;
const kFullStepBudget = 2200;
const kNeighbourBudget = 220;
const kStructureBudget = 700;
const kStdoutBudget = 500;
const kDiagnosticBudget = 500;
const kEntryBudget = 1200;

const enc = new TextEncoder();
const dec = new TextDecoder();

function truncateMiddle(s, budget) {
    const bytes = enc.encode(s);
    if (bytes.length <= budget) return s;
    let head = Math.floor(budget * 2 / 3);
    while (head > 0 && head < bytes.length && (bytes[head] & 0xC0) === 0x80) --head;
    let tailStart = bytes.length - Math.floor(budget / 4);
    while (tailStart < bytes.length && (bytes[tailStart] & 0xC0) === 0x80) ++tailStart;
    return dec.decode(bytes.slice(0, head)) + "\n…（中间省略 " + (tailStart - head) + " 字符）…\n" +
           dec.decode(bytes.slice(tailStart));
}

function kindLabel(kind) {
    switch (kind) {
        case ck.Array: return "数组/线性表";
        case ck.List: return "列表";
        case ck.LinkedList: return "链表";
        case ck.Stack: return "栈";
        case ck.Queue: return "队列";
        case ck.Deque: return "双端队列";
        case ck.CircularQueue: return "循环队列";
        case ck.Tree: return "树";
        case ck.Heap: return "堆";
        case ck.Graph: return "图";
        case ck.HashMap: return "哈希表";
        case ck.Map: return "映射";
        case ck.Set: return "集合";
        case ck.Object: return "对象";
        default: return "未知结构";
    }
}

function eventLabel(event) {
    switch (event) {
        case ev.Line: return "执行到新的一行";
        case ev.Call: return "调用函数，压入新栈帧";
        case ev.Return: return "函数返回，弹出栈帧";
        case ev.Exception: return "抛出异常";
        case ev.VarDecl: return "声明变量";
        case ev.Assignment: return "赋值";
        case ev.ScopeExit: return "离开作用域，局部变量销毁";
        case ev.ProgramEnd: return "程序结束";
        default: return event;
    }
}

function valueText(v) { return v.display === "" ? "?" : v.display; }

function localsText(frame, maxVars) {
    let os = "";
    let shown = 0;
    for (const v of frame.locals) {
        if (shown >= maxVars) {
            os += ", …(共 " + frame.locals.length + " 个)";
            break;
        }
        if (shown) os += ", ";
        os += v.name + "=" + valueText(v.value);
        ++shown;
    }
    return os;
}

function stepBrief(s) {
    let os = "第" + s.stepIndex + "步 · 第" + s.line + "行 · " +
             (s.function === "" ? "?" : s.function) + " · " + eventLabel(s.event);
    if (s.frames.length > 0) {
        const vars = localsText(s.frames[0], 6);
        if (vars !== "") os += " | 变量: " + vars;
    }
    if (s.addedIds.length || s.removedIds.length || s.changedIds.length) {
        os += " | Δ";
        for (const id of s.addedIds) os += " +" + id;
        for (const id of s.removedIds) os += " -" + id;
        for (const id of s.changedIds) os += " ~" + id;
    }
    return os;
}

function objectText(o) {
    let os = "  " + o.id + " : " + o.typeName + " → " + kindLabel(o.kind);
    if (o.truncated) os += "（仅显示前 " + o.elements.length + " 项，共 " + o.totalSize + " 项）";
    os += "\n";
    let shown = 0;
    for (const e of o.elements) {
        if (shown >= 12) {
            os += "    …(共 " + o.elements.length + " 项)\n";
            break;
        }
        os += "    [" + e.key + "]";
        if (e.role !== "") os += "(" + e.role + ")";
        os += " = " + valueText(e.value) + "\n";
        ++shown;
    }
    shown = 0;
    for (const edge of o.edges) {
        if (shown >= 12) {
            os += "    …(共 " + o.edges.length + " 条边)\n";
            break;
        }
        os += "    " + edge.fromId + " -" + edge.label + "-> " + edge.toId + "\n";
        ++shown;
    }
    return os;
}

function stepFull(s) {
    let os = "【当前步】" + stepBrief(s) + "\n";
    for (const f of s.frames) {
        os += "  栈帧 " + f.frameId + " " + f.function + " (第" + f.line + "行): " +
              localsText(f, 12) + "\n";
    }
    if (s.objects.length > 0) {
        os += "  堆对象/容器:\n";
        for (const o of s.objects) os += objectText(o);
    }
    if (s.stdoutDelta !== "") os += "  本步输出: " + s.stdoutDelta + "\n";
    if (s.diagnostic !== "") os += "  本步诊断: " + s.diagnostic + "\n";
    return truncateMiddle(os, kFullStepBudget);
}

function structureSummary(objects) {
    let os = "";
    for (const o of objects) {
        if (o.kind === ck.Object || o.kind === ck.Unknown) continue;
        os += o.id + " " + o.typeName + " → " + kindLabel(o.kind) +
              "（规模 " + (o.totalSize > 0 ? o.totalSize : o.elements.length) + "）";
        for (const e of o.elements) {
            if (e.role === role.Head || e.role === role.Top ||
                e.role === role.Front || e.role === role.Root) {
                os += " " + e.role + "=" + valueText(e.value);
                break;
            }
        }
        os += "\n";
    }
    return truncateMiddle(os, kStructureBudget);
}

// std::getline semantics: no trailing empty line after a final \n.
function lastLines(text, count) {
    let lines;
    if (text === "") lines = [];
    else {
        lines = text.split("\n");
        if (text.endsWith("\n")) lines.pop();
    }
    const start = lines.length > count ? lines.length - count : 0;
    let os = "";
    for (let i = start; i < lines.length; ++i) os += lines[i] + "\n";
    return truncateMiddle(os, kStdoutBudget);
}

function diagnosticsText(trace) {
    let os = "";
    for (const d of trace.diagnostics) {
        os += d.kind;
        if (d.line > 0) os += " 第" + d.line + "行";
        os += ": " + d.message + "\n";
    }
    return truncateMiddle(os, kDiagnosticBudget);
}

// input: {source, language, trace, currentStep, entries: [[title, body], ...]}
function build(input) {
    let os = "语言: " + (input.language === "" ? "未知" : input.language) + "\n";

    if (input.source !== "")
        os += "=== 源代码 ===\n" + truncateMiddle(input.source, kSourceBudget) + "\n";

    const trace = input.trace;
    if (trace && trace.steps.length > 0) {
        os += "后端: " + trace.backend + "，共 " + trace.steps.length + " 步\n";
        const n = trace.steps.length;
        const cur = input.currentStep;
        if (cur >= 0 && cur < n) {
            for (let i = Math.max(0, cur - 2); i < cur; ++i)
                os += "【前序】" + truncateMiddle(stepBrief(trace.steps[i]), kNeighbourBudget) + "\n";
            os += stepFull(trace.steps[cur]);
            for (let i = cur + 1; i <= Math.min(n - 1, cur + 2); ++i)
                os += "【后续】" + truncateMiddle(stepBrief(trace.steps[i]), kNeighbourBudget) + "\n";
            const structure = structureSummary(trace.steps[cur].objects);
            if (structure !== "") os += "=== 数据结构摘要 ===\n" + structure;
        } else {
            os += "【首步】" + truncateMiddle(stepBrief(trace.steps[0]), kNeighbourBudget) + "\n";
            if (n > 1)
                os += "【末步】" + truncateMiddle(stepBrief(trace.steps[n - 1]), kNeighbourBudget) + "\n";
            const structure = structureSummary(trace.steps[n - 1].objects);
            if (structure !== "") os += "=== 数据结构摘要（程序结束时）===\n" + structure;
        }
        const out = lastLines(trace.stdoutFull, 10);
        if (out !== "") os += "=== 程序输出（最近 10 行）===\n" + out;
    }

    if (trace && trace.diagnostics.length > 0)
        os += "=== 诊断信息 ===\n" + diagnosticsText(trace);

    let shown = 0;
    for (const entry of input.entries || []) {
        if (shown >= 2) break;
        os += "=== 知识库/错题本条目：" + entry[0] + " ===\n" +
              truncateMiddle(entry[1], kEntryBudget) + "\n";
        ++shown;
    }
    return os;
}

function offlineExplain(trace, stepIndex) {
    let os = "【离线模式】以下讲解由规则直接从真实执行轨迹生成，未调用 AI。\n\n";
    if (stepIndex < 0 || stepIndex >= trace.steps.length) {
        os += "没有可讲解的执行步。请先运行代码。";
        return os;
    }
    const s = trace.steps[stepIndex];
    os += "第 " + s.stepIndex + " 步：源文件第 " + s.line + " 行，函数 " +
          (s.function === "" ? "?" : s.function) + "，事件：" + eventLabel(s.event) + "。\n";

    if (s.frames.length > 0) {
        const inner = s.frames[0];
        os += "当前栈帧 " + inner.frameId + "（" + inner.function + "）的局部变量：\n";
        for (const v of inner.locals)
            os += "  " + v.name + " (" + v.type + ") = " + valueText(v.value) + "\n";

        if (stepIndex > 0) {
            const prev = trace.steps[stepIndex - 1];
            if (prev.frames.length > 0) {
                for (const v of inner.locals) {
                    for (const pv of prev.frames[0].locals) {
                        if (pv.name === v.name && pv.value.display !== v.value.display)
                            os += "  变化：" + v.name + " 由 " + valueText(pv.value) +
                                  " 变为 " + valueText(v.value) + "\n";
                    }
                }
            }
        }
    }

    for (const id of s.addedIds) {
        const o = DS.findObject(s, id);
        os += "新增对象 " + id + (o ? "（" + o.typeName + " → " + kindLabel(o.kind) + "）" : "") + "\n";
    }
    for (const id of s.removedIds) os += "对象 " + id + " 离开可见范围\n";
    for (const id of s.changedIds) {
        const o = DS.findObject(s, id);
        os += "对象 " + id + " 内容更新" +
              (o ? "（" + o.typeName + "，现有 " + o.elements.length + " 项）" : "") + "\n";
    }
    if (s.stdoutDelta !== "") os += "本步输出：" + s.stdoutDelta + "\n";
    if (s.diagnostic !== "") os += "本步诊断：" + s.diagnostic + "\n";

    if (trace.diagnostics.length > 0) {
        os += "\n运行诊断：\n";
        for (const d of trace.diagnostics) {
            os += "  " + d.kind;
            if (d.line > 0) os += "（第 " + d.line + " 行）";
            os += "：" + d.message + "\n";
        }
    }
    return os;
}

global.DS.aicontext = { build, offlineExplain, kindLabel, eventLabel, truncateMiddle };
})(typeof globalThis !== "undefined" ? globalThis : this);