// Execution view (D3), mirroring ui/panels/memory_tables_panel.cpp.
(function (global) {
"use strict";
const DS = global.DS;

const EVENT_LABELS = {
    line: "执行一行", call: "进入函数", exception: "抛出异常",
    var_decl: "变量声明", assignment: "赋值操作", call_enter: "进入函数调用",
    call_return: "函数返回", return: "函数返回", scope_exit: "退出作用域",
    program_end: "程序结束"
};

function esc(s) {
    return String(s == null ? "" : s).replace(/&/g, "&amp;").replace(/</g, "&lt;")
        .replace(/>/g, "&gt;").replace(/"/g, "&quot;").replace(/'/g, "&#39;");
}
function eventLabel(e) { return EVENT_LABELS[e] || e; }

function section(title, cls) {
    return `<div class="section-title ${cls || ""}"><span class="section-mark" aria-hidden="true"></span>${esc(title)}</div>`;
}

function table(headers, rows) {
    if (!rows.length) return "";
    let h = "<table class='grid'><thead><tr>" + headers.map((x) => "<th scope='col'>" + esc(x) + "</th>").join("") + "</tr></thead><tbody>";
    for (const r of rows) h += "<tr>" + r.map((c) => "<td>" + esc(c) + "</td>").join("") + "</tr>";
    return h + "</tbody></table>";
}

function findClass(trace, name) {
    for (const cv of (trace.classViews || [])) if (cv.classname === name) return cv;
    return null;
}

function renderStack(step) {
    let h = section("调用栈");
    const frames = step.frames.slice().reverse();
    if (!frames.length) return h + "<div class='empty-note'>当前步骤暂无栈帧</div>";
    for (const f of frames) {
        const title = (f.function || "?") + " · 第 " + f.line + " 行";
        const rows = f.locals.map((v) => [v.name, v.type, v.value.display]);
        h += "<section class='card frame'><span class='card-title'>" + esc(title) + "</span>" +
             (table(["名称", "类型", "值"], rows) || "<div class='empty-note'>当前栈帧无局部变量</div>") + "</section>";
    }
    return h;
}

function renderHeap(step, trace) {
    let h = section("堆对象", "heap-title");
    if (!step.objects.length) return h + "<div class='empty-note'>当前步骤堆上暂无对象</div>";
    for (const o of step.objects) {
        const cv = findClass(trace, o.typeName);
        let body = "";
        if (cv && cv.baseClass) body += "<div class='sub'>继承自 " + esc(cv.baseClass) + "</div>";
        const rows = o.elements.map((e) => [e.key, e.value.kind, e.value.display]);
        body += table(["成员", "类型", "值"], rows) || "<div class='empty-note'>当前对象无成员</div>";
        if (o.truncated) body += "<div class='sub'>共 " + o.totalSize + " 项，已截断显示</div>";
        if (cv && Object.keys(cv.vtable).length) {
            body += "<div class='vtable-title'>虚函数表</div>";
            for (const k of Object.keys(cv.vtable))
                body += "<div class='vtable-entry'>" + esc(k) + " → " + esc(cv.vtable[k]) + "</div>";
        }
        h += "<section class='card heap'><span class='card-title'>" + esc(o.typeName || o.id) + "</span>" +
             "<div class='sub'>" + esc(o.id) + "</div>" + body + "</section>";
    }
    return h;
}

function renderClasses(trace) {
    let h = section("类定义", "class-title");
    const views = trace.classViews || [];
    if (!views.length)
        return h + "<div class='empty-note'>该后端不提供类视图；内置解释器后端会给出类定义</div>";
    for (const cv of views) {
        let title = cv.classname;
        if (cv.baseClass) title += " 继承自 " + cv.baseClass;
        let body = "", hasContent = false;
        if (cv.inheritance_depth > 0) { body += "<div class='sub'>继承深度: " + cv.inheritance_depth + "</div>"; hasContent = true; }
        if (cv.derived_classes.length) { body += "<div class='sub'>派生类: " + esc(cv.derived_classes.join(", ")) + "</div>"; hasContent = true; }
        const dataMembers = cv.members.filter((m) => !m.isMethod);
        if (dataMembers.length) {
            body += "<div class='sub'><strong>数据成员</strong></div>";
            body += table(["名称", "类型", "值"], dataMembers.map((m) => [m.name, m.type, m.value]));
            hasContent = true;
        }
        const methods = cv.methods.filter((m) => m.isMethod);
        if (methods.length) {
            body += "<div class='sub'><strong>方法</strong></div>";
            for (const m of methods) {
                let sig = m.name + "(" + m.type + ")";
                if (m.value) sig += " → " + m.value;
                body += "<div class='method'>" + esc(sig) + "</div>";
            }
            hasContent = true;
        }
        if (Object.keys(cv.vtable).length) {
            body += "<div class='vtable-title'>虚函数表</div>";
            for (const k of Object.keys(cv.vtable))
                body += "<div class='vtable-entry'>" + esc(k) + " → " + esc(cv.vtable[k]) + "</div>";
            hasContent = true;
        }
        if (hasContent)
            h += "<section class='card classdef'><span class='card-title'>" + esc(title) + "</span>" + body + "</section>";
    }
    return h;
}

function render(step, trace) {
    const el = document.getElementById("execView");
    if (!step) {
        el.innerHTML = "<div class='empty-note'>运行代码或载入 trace 后，这里会显示每一步的调用栈、堆对象与类定义。</div>";
        el.scrollTop = 0;
        return;
    }
    const scrollTop = el.scrollTop;
    const ev = eventLabel(step.event) + (step.line > 0 ? " · 第 " + step.line + " 行" : "");
    const fn = step.function || "全局作用域";
    el.innerHTML =
        "<div class='info-bar'><span class='badge event'>事件 · " + esc(ev) + "</span>" +
        "<span class='badge func'>函数 · " + esc(fn) + "</span></div>" +
        renderStack(step) + renderHeap(step, trace) + renderClasses(trace);
    el.scrollTop = scrollTop;
}

function reset() { render(null, { classViews: [] }); }

global.DS = global.DS || {};
global.DS.execview = { render, reset, eventLabel };
})(typeof globalThis !== "undefined" ? globalThis : this);
