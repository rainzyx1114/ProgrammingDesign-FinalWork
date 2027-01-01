// Application orchestrator: Qt-parity layout (splitters, tabs, status bar),
// step navigation, editor markers, execution view, data-structure scene with
// kind overrides (改判), diagnostics banner with capture + matched entries,
// PNG export, samples, shortcuts. Server bridge lives in server.js.
(function (global) {
"use strict";
const DS = global.DS;
const { ck } = DS;

const KIND_CHOICES = [
    [ck.Array, "数组"], [ck.List, "列表"], [ck.LinkedList, "链表"], [ck.Stack, "栈"],
    [ck.Queue, "队列"], [ck.Deque, "双端队列"], [ck.CircularQueue, "循环队列"],
    [ck.Tree, "树"], [ck.Heap, "堆"], [ck.Graph, "图"], [ck.HashMap, "哈希表"],
    [ck.Map, "映射"], [ck.Set, "集合"], [ck.Object, "对象"]
];
// mirrors diagKindLabel in ui/mainwindow.cpp
const DIAG_LABELS = {
    compile_error: "编译/语法错误", runtime_error: "运行时错误", timeout: "执行超时",
    step_limit: "步数上限", backend_unavailable: "后端不可用"
};
const EVENT_LABELS = {
    line: "行", call: "调用", return: "返回", exception: "异常",
    program_end: "程序结束", var_decl: "变量声明", assignment: "赋值",
    scope_exit: "离开作用域", call_enter: "进入函数", call_return: "函数返回"
};

const state = {
    trace: null,
    source: "",
    language: "",
    stepIndex: 0,
    overrides: {},
    autoFit: true,
    scene: null,
    edited: false,
    statusTimer: null,
    availability: null,
    mobileReturn: "code",
    playing: false,
    playTimer: null,
    playRate: 1,
    traceGeneration: 0,
    running: false,
    projection: null
};

const $ = (id) => document.getElementById(id);

const dialogStack = [];
const motionMedia = global.matchMedia ? global.matchMedia("(prefers-reduced-motion: reduce)") : null;
const FOCUSABLE = "button:not([disabled]), [href], input:not([disabled]), select:not([disabled]), " +
    "textarea:not([disabled]), [tabindex]:not([tabindex='-1'])";

function motionAllowed() {
    return !(motionMedia && motionMedia.matches) && (!$("animateChk") || $("animateChk").checked);
}

function focusables(overlay) {
    return [...overlay.querySelectorAll(FOCUSABLE)].filter((el) =>
        el.getAttribute("aria-hidden") !== "true" && el.getClientRects().length > 0);
}

function openDialog(overlay, options = {}) {
    if (!overlay) return;
    const existing = dialogStack.find((d) => d.overlay === overlay);
    if (existing) {
        clearTimeout(existing.removeTimer);
        if (options.requestClose) existing.requestClose = options.requestClose;
        return;
    }
    const opener = options.opener || document.activeElement;
    const record = {
        overlay,
        opener,
        requestClose: options.requestClose || null,
        removeOnClose: !!options.removeOnClose,
        onClosed: options.onClosed || null,
        removeTimer: 0
    };
    dialogStack.push(record);
    overlay.classList.add("open");
    overlay.setAttribute("aria-hidden", "false");
    const focus = () => {
        if (dialogStack[dialogStack.length - 1] !== record) return;
        let target = options.initialFocus;
        if (typeof target === "string") target = overlay.querySelector(target);
        if (!target || !target.isConnected) target = overlay.querySelector("[autofocus]") || focusables(overlay)[0];
        if (target && target.focus) target.focus({ preventScroll: true });
    };
    if (global.requestAnimationFrame) requestAnimationFrame(focus);
    else setTimeout(focus, 0);
}

function closeDialog(overlay, options = {}) {
    const index = dialogStack.findIndex((d) => d.overlay === overlay);
    if (index < 0) {
        if (overlay) {
            overlay.classList.remove("open");
            overlay.setAttribute("aria-hidden", "true");
            if (options.removeOnClose && overlay.parentNode) overlay.parentNode.removeChild(overlay);
        }
        return;
    }
    while (dialogStack.length - 1 > index)
        closeDialog(dialogStack[dialogStack.length - 1].overlay, { force: true });
    const record = dialogStack.pop();
    clearTimeout(record.removeTimer);
    overlay.classList.remove("open");
    overlay.setAttribute("aria-hidden", "true");
    if (record.opener && record.opener.isConnected && record.opener.focus)
        record.opener.focus({ preventScroll: true });
    if (record.onClosed) record.onClosed();
    if (record.removeOnClose || options.removeOnClose) {
        record.removeTimer = setTimeout(() => overlay.remove(), motionMedia && motionMedia.matches ? 0 : 140);
    }
}

function setBusy(el, busy) {
    if (!el) return;
    if (busy) {
        if (el.getAttribute("aria-busy") === "true") return;
        el.dataset.wasDisabled = el.disabled ? "true" : "false";
        el.disabled = true;
        el.classList.add("is-busy");
        el.setAttribute("aria-busy", "true");
    } else {
        el.classList.remove("is-busy");
        el.removeAttribute("aria-busy");
        if (el.dataset.wasDisabled !== undefined) {
            el.disabled = el.dataset.wasDisabled === "true";
            delete el.dataset.wasDisabled;
        }
    }
}

document.addEventListener("keydown", (ev) => {
    const record = dialogStack[dialogStack.length - 1];
    if (!record) return;
    if (ev.key === "Escape") {
        if (ev.target.closest && ev.target.closest("[role='menu']")) return;
        ev.preventDefault();
        ev.stopPropagation();
        if (record.requestClose) record.requestClose();
        else closeDialog(record.overlay);
        return;
    }
    if (ev.key !== "Tab") return;
    const items = focusables(record.overlay);
    if (!items.length) {
        ev.preventDefault();
        return;
    }
    const first = items[0];
    const last = items[items.length - 1];
    if (ev.shiftKey && (document.activeElement === first || !record.overlay.contains(document.activeElement))) {
        ev.preventDefault();
        last.focus();
    } else if (!ev.shiftKey && (document.activeElement === last || !record.overlay.contains(document.activeElement))) {
        ev.preventDefault();
        first.focus();
    }
}, true);

if (motionMedia) {
    const onMotionChange = () => document.dispatchEvent(new CustomEvent("ds:motionchange"));
    if (motionMedia.addEventListener) motionMedia.addEventListener("change", onMotionChange);
    else motionMedia.addListener(onMotionChange);
}

global.DS.ui = { openDialog, closeDialog, setBusy, motionAllowed,
    hasOpenDialog: () => dialogStack.length > 0 };

function escapeHtml(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
            .replace(/"/g, "&quot;").replace(/'/g, "&#39;");
}

function setStatus(msg, ms) {
    $("statusMsg").textContent = msg || "";
    clearTimeout(state.statusTimer);
    if (msg) state.statusTimer = setTimeout(() => { $("statusMsg").textContent = ""; }, ms || 3000);
}

function showError(msg) {
    const el = $("errorBanner");
    el.textContent = msg;
    el.style.display = "";
}
function hideError() { $("errorBanner").style.display = "none"; }

function isServer() {
    return location.protocol === "http:" || location.protocol === "https:";
}

// --- trace loading -----------------------------------------------------------
function loadTrace(rawTrace, source, name) {
    stopPlayback();
    ++state.traceGeneration;
    state.projection = null;
    const trace = DS.normalizeTrace(rawTrace);
    state.trace = trace;
    state.source = source || "";
    state.language = trace.language || "";
    state.stepIndex = 0;
    state.overrides = {};
    state.autoFit = true;
    state.edited = false;
    state.scene.reset();
    DS.ai.setTrace();
    $("traceName").textContent = name || "未命名 trace";
    $("traceName").title = name || "未命名 trace";
    $("backendInfo").textContent =
        (trace.language || "?") + " · " + (trace.backend || "?") + " · " + trace.steps.length + " 步";
    $("lastBackend").textContent = trace.backend ? "上次后端：" + trace.backend : "";
    if (trace.language === "cpp" || trace.language === "python")
        $("runLang").value = trace.language;
    DS.editor.setSource(state.source, state.language || "cpp");
    updateEditMode();
    renderDiagnostics();
    renderStdout();
    if (trace.steps.length === 0) {
        $("stepLabel").textContent = "无步骤";
        $("slider").max = 0;
        $("slider").value = 0;
        $("emptyHint").textContent = "该 trace 没有任何步骤" +
            (trace.diagnostics.length ? "（见上方诊断）" : "") + "。";
        $("emptyHint").style.display = "";
        DS.execview.reset();
        refreshOverrideUi(null);
        updateNavigation();
        return;
    }
    $("slider").max = trace.steps.length - 1;
    goTo(0, false);
}

function loadTraceText(text, name) {
    let j;
    try {
        j = JSON.parse(text);
    } catch (e) {
        showError("不是合法的 JSON：" + e.message);
        return;
    }
    if (j === null || typeof j !== "object" || Array.isArray(j)) {
        showError("trace 文件必须是 JSON 对象（ds_run 的输出）。");
        return;
    }
    hideError();
    loadTrace(j, "", name);
}

function updateEditMode() {
    const el = $("editMode");
    if (!isServer()) el.textContent = "可编辑 · 运行需服务模式";
    else if (state.edited) el.textContent = "已编辑 · Ctrl+R 重新运行";
    else el.textContent = "可编辑";
}

// --- navigation ---------------------------------------------------------------
function goTo(i, animate, fromPlayback = false) {
    if (!fromPlayback) stopPlayback();
    const trace = state.trace;
    if (!trace || trace.steps.length === 0) return;
    state.stepIndex = Math.max(0, Math.min(i, trace.steps.length - 1));
    $("slider").value = state.stepIndex;
    renderStep(animate);
}

function currentStep() {
    return state.trace && state.trace.steps.length ? state.trace.steps[state.stepIndex] : null;
}

function stopPlayback() {
    clearTimeout(state.playTimer);
    state.playTimer = null;
    const wasPlaying = state.playing;
    state.playing = false;
    if (wasPlaying) updateNavigation();
}

function schedulePlayback() {
    clearTimeout(state.playTimer);
    if (!state.playing) return;
    const generation = state.traceGeneration;
    state.playTimer = setTimeout(() => {
        state.playTimer = null;
        const count = state.trace ? state.trace.steps.length : 0;
        if (!state.playing || generation !== state.traceGeneration || state.running || count < 2) return;
        if (state.stepIndex + 1 >= count) {
            stopPlayback();
            return;
        }
        goTo(state.stepIndex + 1, true, true);
        if (state.stepIndex + 1 >= count) stopPlayback();
        else schedulePlayback();
    }, 900 / state.playRate);
}

function togglePlayback() {
    const count = state.trace ? state.trace.steps.length : 0;
    if (state.running || count < 2) return;
    if (state.playing) {
        stopPlayback();
        return;
    }
    if (state.stepIndex >= count - 1) goTo(0, false, true);
    state.playing = true;
    updateNavigation();
    schedulePlayback();
}

function setRunState(running) {
    state.running = running;
    if (running) stopPlayback();
    updateNavigation();
}

function updateNavigation() {
    const count = state.trace ? state.trace.steps.length : 0;
    const hasSteps = count > 0;
    const atEnd = hasSteps && state.stepIndex >= count - 1;
    $("firstBtn").disabled = !hasSteps || state.stepIndex === 0;
    $("prevBtn").disabled = !hasSteps || state.stepIndex === 0;
    $("nextBtn").disabled = !hasSteps || atEnd;
    $("lastBtn").disabled = !hasSteps || atEnd;
    $("slider").disabled = !hasSteps;
    $("slider").setAttribute("aria-valuetext", hasSteps ? `第 ${state.stepIndex + 1} 步，共 ${count} 步` : "无执行步骤");
    $("pngBtn").disabled = !state.projection || !state.projection.hasVisibleScene;
    $("playBtn").disabled = state.running || count < 2;
    $("playSpeed").disabled = state.running || count < 2;
    $("playBtn").setAttribute("aria-pressed", state.playing ? "true" : "false");
    const playLabel = state.playing ? "暂停自动播放" : atEnd ? "从首步重新播放" : "自动播放";
    $("playBtn").setAttribute("aria-label", playLabel);
    $("playBtn").title = playLabel;
    $("playBtn").querySelector("use").setAttribute("href",
        state.playing ? "#i-pause" : atEnd ? "#i-replay" : "#i-play");
}

function renderStep(animate) {
    const trace = state.trace;
    const step = trace.steps[state.stepIndex];
    DS.infer.annotateStep(step, state.overrides);
    state.projection = DS.sceneProjection.projectStep(step, state.overrides);
    state.scene.render(step, state.overrides, animate && motionAllowed(), state.projection);
    if (state.autoFit && $("structTab").classList.contains("active")) state.scene.fitToWindow();

    $("stepLabel").textContent =
        `步 ${state.stepIndex + 1} / ${trace.steps.length}` +
        ` · ${EVENT_LABELS[step.event] || step.event}` +
        (step.function ? ` · ${step.function}` : "") +
        (step.line > 0 ? ` · 第 ${step.line} 行` : "");
    $("emptyHint").style.display = state.projection.hasVisibleScene ? "none" : "";
    if (!state.projection.hasVisibleScene)
        $("emptyHint").textContent = "此步没有可展示的数据结构；普通变量请查看执行视图。";

    const next = trace.steps[state.stepIndex + 1];
    DS.editor.setMarkers({
        current: step.line,
        next: next ? next.line : 0,
        diag: trace.diagnostics.filter((d) => d.line > 0).map((d) => d.line)
    });
    DS.execview.render(step, trace);
    renderStdout();
    renderStepDiagnostic(step);
    refreshOverrideUi(step);
    renderNotice(step);
    updateNavigation();
    $("srStepStatus").textContent = $("stepLabel").textContent;
}

function renderNotice(step) {
    const guesses = [];
    const groups = state.projection ? state.projection.visibleGroups : [];
    for (const g of groups) {
        if (g.confidence >= DS.infer.kConfidenceThreshold) continue;
        guesses.push(`推断（${g.rootId}，置信度 ${g.confidence.toFixed(1)}）：${g.explanation}`);
    }
    const el = $("guessNotice");
    el.textContent = guesses.join("；");
    el.style.display = guesses.length ? "" : "none";
}

function renderStdout() {
    const trace = state.trace;
    let out = "";
    if (trace) {
        for (let i = 0; i <= state.stepIndex && i < trace.steps.length; ++i)
            out += trace.steps[i].stdoutDelta;
    }
    $("stdoutView").textContent = out || "（暂无输出）";
}

function renderStepDiagnostic(step) {
    const el = $("stepDiag");
    el.textContent = step.diagnostic || "";
    el.style.display = step.diagnostic ? "" : "none";
}

// --- diagnostics banner (D5: capture + matched entries) ------------------------
function currentDsKinds() {
    const out = [];
    if (!state.trace || state.trace.steps.length === 0) return out;
    for (const obj of state.trace.steps[state.trace.steps.length - 1].objects) {
        if (obj.kind === ck.Object) continue;
        const label = DS.scene.kindLabel(obj.kind);
        if (label && !out.includes(label)) out.push(label);
    }
    return out;
}

function renderDiagnostics() {
    const el = $("diagBanner");
    const diags = state.trace ? state.trace.diagnostics : [];
    if (!diags.length) {
        el.style.display = "none";
        el.innerHTML = "";
        return;
    }
    let allMessages = "";
    let errorLine = 0;
    const lines = diags.map((d) => {
        const label = DIAG_LABELS[d.kind] || d.kind;
        allMessages += d.message + "\n";
        if (errorLine === 0 && d.line > 0) errorLine = d.line;
        return `<div class="diag"><b>${escapeHtml(label)}</b>` +
            (d.line > 0 ? `（第 ${d.line} 行）` : "") + `：${escapeHtml(d.message)}</div>`;
    });
    if (state.trace.steps.length > 0)
        lines.push(`<div class="muted">已保留 ${state.trace.steps.length} 步部分轨迹，仍可逐步查看。</div>`);
    el.innerHTML = lines.join("") + "<div class='diag-actions' id='diagActions'></div>";
    el.style.display = "";

    const actions = $("diagActions");
    const capBtn = document.createElement("button");
    capBtn.className = "ghost";
    capBtn.textContent = "收录本次错误";
    capBtn.addEventListener("click", captureCurrentError);
    actions.appendChild(capBtn);

    const kinds = currentDsKinds();
    for (const m of DS.kb.matchEntries(allMessages, kinds)) {
        const btn = document.createElement("button");
        btn.className = "ghost";
        btn.textContent = "查看：" + m.title;
        btn.addEventListener("click", () => DS.kb.openEntry(m.relPath));
        actions.appendChild(btn);
    }
}

function captureCurrentError() {
    if (!state.trace) return;
    const cap = {
        language: state.language || $("runLang").value,
        snippet: DS.editor.getSource(),
        dsKinds: currentDsKinds(),
        line: 0,
        relatedTitles: []
    };
    const messages = [];
    for (const d of state.trace.diagnostics) {
        messages.push((DIAG_LABELS[d.kind] || d.kind) + "：" + d.message);
        if (cap.line <= 0 && d.line > 0) cap.line = d.line;
    }
    cap.diagnostic = messages.join("\n");
    const n = state.trace.steps.length;
    const summary = [];
    for (let i = Math.max(0, n - 5); i < n; ++i) {
        const s = state.trace.steps[i];
        summary.push(`第 ${s.stepIndex} 步 · 第 ${s.line} 行 · ${s.event}`);
    }
    cap.stepSummary = summary.join("\n");
    for (const m of DS.kb.matchEntries(cap.diagnostic, cap.dsKinds))
        cap.relatedTitles.push(m.title);
    DS.kb.capture(cap);
}

// --- overrides + explanation ----------------------------------------------------
function refreshOverrideUi(step) {
    const objCombo = $("objectCombo");
    const kindCombo = $("kindCombo");
    const selected = objCombo.value;
    objCombo.innerHTML = "";
    if (!step) {
        objCombo.disabled = kindCombo.disabled = true;
        renderExplanation(null);
        return;
    }
    const groups = state.projection ? state.projection.visibleGroups : [];
    for (const g of groups) {
        const root = DS.findObject(step, g.rootId);
        if (!root) continue;
        const opt = document.createElement("option");
        opt.value = g.rootId;
        opt.textContent = g.rootId + " · " + root.typeName +
            (g.members.length > 1 ? ` (${g.members.length})` : "");
        objCombo.appendChild(opt);
    }
    objCombo.disabled = kindCombo.disabled = groups.length === 0;
    if (groups.some((g) => g.rootId === selected)) objCombo.value = selected;
    syncKindCombo();
    renderExplanation(step);
}

function syncKindCombo() {
    if (!currentStep() || !state.projection) return;
    const id = $("objectCombo").value;
    const g = state.projection.visibleGroups.find((g) => g.rootId === id);
    if (g) $("kindCombo").value = g.kind;
}

function renderExplanation(step) {
    const el = $("explainPanel");
    if (!step) {
        el.innerHTML = '<span class="muted">载入 trace 后，这里解释每个结构是如何被识别的。</span>';
        return;
    }
    const id = $("objectCombo").value;
    const g = state.projection ? state.projection.visibleGroups.find((g) => g.rootId === id) : null;
    if (!g) {
        el.innerHTML = '<span class="muted">（此步没有可解释的结构）</span>';
        return;
    }
    const overridden = Object.prototype.hasOwnProperty.call(state.overrides, g.rootId);
    const label = DS.scene.kindLabel(g.kind) || g.kind;
    const alts = g.alternatives.length
        ? `<div class="explain-row"><span class="muted">其它可能：</span>` +
          g.alternatives.map((a) => DS.scene.kindLabel(a) || a).join("、") + `</div>`
        : "";
    el.innerHTML =
        `<div class="explain-title">${escapeHtml(g.rootId)} → ${escapeHtml(label)}` +
        (g.variant ? ` <span class="muted">(${escapeHtml(g.variant)})</span>` : "") + `</div>` +
        `<div class="explain-row">${escapeHtml(g.explanation)}</div>` +
        `<div class="explain-row"><span class="muted">置信度：</span>${g.confidence.toFixed(1)}` +
        (overridden ? ` <span class="muted">· 用户手动指定，改判只影响布局，不重新追踪</span>` : "") + `</div>` + alts;
}

function onOverrideChange() {
    stopPlayback();
    const id = $("objectCombo").value;
    const kind = $("kindCombo").value;
    if (!id || !kind) return;
    state.overrides[id] = kind;
    state.autoFit = true;
    renderStep(false);
}

// --- PNG export ------------------------------------------------------------------
function exportPng() {
    stopPlayback();
    if (!state.projection || !state.projection.hasVisibleScene) return;
    const button = $("pngBtn");
    const stepNumber = state.stepIndex + 1;
    setBusy(button, true);
    const { svg: clone, view: vb } = state.scene.exportSnapshot();
    const scale = 2;
    clone.setAttribute("width", vb.w * scale);
    clone.setAttribute("height", vb.h * scale);
    const bg = document.createElementNS("http://www.w3.org/2000/svg", "rect");
    bg.setAttribute("x", vb.x);
    bg.setAttribute("y", vb.y);
    bg.setAttribute("width", vb.w);
    bg.setAttribute("height", vb.h);
    bg.setAttribute("fill", "#FFFFFF");
    clone.insertBefore(bg, clone.firstChild);
    const xml = new XMLSerializer().serializeToString(clone);
    const blob = new Blob([xml], { type: "image/svg+xml;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const img = new Image();
    img.onload = () => {
        const canvas = document.createElement("canvas");
        canvas.width = Math.max(1, Math.round(vb.w * scale));
        canvas.height = Math.max(1, Math.round(vb.h * scale));
        canvas.getContext("2d").drawImage(img, 0, 0, canvas.width, canvas.height);
        URL.revokeObjectURL(url);
        const a = document.createElement("a");
        a.download = `ds_step_${stepNumber}.png`;
        a.href = canvas.toDataURL("image/png");
        a.click();
        setBusy(button, false);
        setStatus("已导出当前步骤 PNG");
    };
    img.onerror = () => {
        URL.revokeObjectURL(url);
        setBusy(button, false);
        showError("PNG 导出失败：浏览器无法渲染 SVG。");
    };
    img.src = url;
}

// --- file loading ------------------------------------------------------------------
function readFile(file) {
    const reader = new FileReader();
    reader.onload = () => loadTraceText(String(reader.result), file.name);
    reader.onerror = () => showError("读取文件失败：" + file.name);
    reader.readAsText(file, "utf-8");
}

// --- samples ------------------------------------------------------------------------
function initSamples() {
    const sel = $("sampleSelect");
    const samples = global.DS_SAMPLES || [];
    for (let i = 0; i < samples.length; ++i) {
        const opt = document.createElement("option");
        opt.value = String(i);
        opt.textContent = samples[i].name;
        sel.appendChild(opt);
    }
    sel.addEventListener("change", async () => {
        const v = sel.value;
        if (v.startsWith("ex:")) {
            stopPlayback();
            const rel = v.slice(3);
            try {
                const res = await fetch("/api/example?rel=" + encodeURIComponent(rel));
                const data = await res.json().catch(() => null);
                if (!res.ok || !data) { setStatus("载入示例失败"); return; }
                state.source = data.text;
                state.edited = true;
                DS.editor.setSource(data.text, data.language);
                $("runLang").value = data.language;
                updateEditMode();
                setStatus("已载入示例源码：" + rel + "（Ctrl+R 运行）");
            } catch (e) {
                setStatus("无法连接本地服务");
            }
            return;
        }
        const s = samples[Number(v)];
        if (s) loadTrace(s.trace, s.source, s.name);
    });
    if (samples.length) {
        sel.value = "0";
        loadTrace(samples[0].trace, samples[0].source, samples[0].name);
    }
}

async function loadServerExamples() {
    try {
        const res = await fetch("/api/examples");
        if (!res.ok) return;
        const data = await res.json();
        const sel = $("sampleSelect");
        const grp = document.createElement("optgroup");
        grp.label = "examples/ 源码（载入后运行）";
        for (const f of data.files || []) {
            const opt = document.createElement("option");
            opt.value = "ex:" + f.relPath;
            opt.textContent = f.relPath;
            grp.appendChild(opt);
        }
        sel.appendChild(grp);
    } catch (e) { /* offline */ }
}

// --- status bar / backend combo ------------------------------------------------------
function applyAvailability(a) {
    state.availability = a;
    const el = $("availLabel");
    if (!a) {
        el.textContent = isServer() ? "后端探测中…" : "离线模式 · 内置解释器回放";
        el.title = "";
        return;
    }
    const parts = [
        "GDB C++ " + (a.gdbCpp ? "✓" : "✗"),
        "Python " + (a.pythonTracer ? "✓" : "✗"),
        "解释器 ✓"
    ];
    el.textContent = parts.join(" · ");
    el.title = [a.gdbWhy, a.pythonWhy].filter(Boolean).join("\n");
    refreshBackendCombo();
}

function refreshBackendCombo() {
    const sel = $("runBackend");
    const a = state.availability;
    const prev = sel.value;
    sel.innerHTML = "";
    const opts = [
        ["auto", "自动选择", true, ""],
        ["gdb", "GDB (真实 C++)", !a || a.gdbCpp, a ? a.gdbWhy : ""],
        ["python", "Python tracer", !a || a.pythonTracer, a ? a.pythonWhy : ""],
        ["interpreter", "内置解释器", true, ""]
    ];
    for (const [value, label, ok, why] of opts) {
        const opt = document.createElement("option");
        opt.value = value;
        opt.textContent = label + (ok ? "" : "（不可用）");
        opt.disabled = !ok;
        if (!ok && why) opt.title = why;
        sel.appendChild(opt);
    }
    if ([...sel.options].some((o) => o.value === prev && !o.disabled)) sel.value = prev;
}

function onHealth(health) {
    if (!health) {
        applyAvailability(null);
        $("runBtn").disabled = true;
        $("runBtn").title = "file:// 离线模式无法运行代码；请以服务模式打开（python web/serve.py）";
        DS.ai.setServer({ available: false, hasKey: false });
        return;
    }
    applyAvailability(health.availability);
    DS.ai.setServer({ available: true, hasKey: health.hasKey });
    if (!health.dsRunAvailable) {
        $("runBtn").disabled = true;
        $("runBtn").title = "未找到 ds_run：先 cmake --build build/gui，或用 --ds-run 指定路径";
        setStatus("未找到 ds_run 可执行文件：先构建 build/gui");
    } else {
        $("runBtn").disabled = false;
        $("runBtn").title = "以当前用户权限在本机运行，没有沙箱——不要运行不可信代码";
    }
    loadServerExamples();
}

function applyConfig(data) {
    if (data && data.availability) applyAvailability(data.availability);
    if (data && data.ai) DS.ai.setServer({ available: true, hasKey: data.ai.hasKey });
}

// --- splitters / tabs ------------------------------------------------------------------
function wireSplitter(el, target, sign) {
    let drag = null;
    const bounds = () => ({ min: 220, max: Math.max(240, $("workspace").clientWidth - 360) });
    const applyWidth = (width) => {
        const { min, max } = bounds();
        const w = Math.max(min, Math.min(width, max));
        target.style.flexBasis = w + "px";
        el.setAttribute("aria-valuemin", String(min));
        el.setAttribute("aria-valuemax", String(Math.round(max)));
        el.setAttribute("aria-valuenow", String(Math.round(w)));
    };
    el.addEventListener("pointerdown", (e) => {
        if (e.button !== 0) return;
        e.preventDefault();
        el.focus();
        drag = { x: e.clientX, width: target.getBoundingClientRect().width, pointerId: e.pointerId };
        el.setPointerCapture(e.pointerId);
    });
    el.addEventListener("pointermove", (e) => {
        if (!drag || e.pointerId !== drag.pointerId) return;
        applyWidth(drag.width + sign * (e.clientX - drag.x));
    });
    const finish = (e) => {
        if (!drag || (e.pointerId !== undefined && e.pointerId !== drag.pointerId)) return;
        drag = null;
        if (state.autoFit && $("structTab").classList.contains("active")) state.scene.fitToWindow();
    };
    el.addEventListener("pointerup", finish);
    el.addEventListener("pointercancel", finish);
    el.addEventListener("keydown", (e) => {
        const current = target.getBoundingClientRect().width;
        const step = e.shiftKey ? 64 : 24;
        let next = null;
        if (e.key === "ArrowLeft") next = current - sign * step;
        else if (e.key === "ArrowRight") next = current + sign * step;
        else if (e.key === "Home") next = bounds().min;
        else if (e.key === "End") next = bounds().max;
        if (next === null) return;
        e.preventDefault();
        e.stopPropagation();
        applyWidth(next);
        if (state.autoFit && $("structTab").classList.contains("active")) state.scene.fitToWindow();
    });
    applyWidth(target.getBoundingClientRect().width);
}

function switchTab(name) {
    for (const t of document.querySelectorAll("#tabBar .tab")) {
        const active = t.dataset.tab === name;
        t.classList.toggle("active", active);
        t.setAttribute("aria-selected", active ? "true" : "false");
        t.tabIndex = active ? 0 : -1;
    }
    for (const panel of [$("execTab"), $("structTab")]) {
        const active = panel.id === (name === "exec" ? "execTab" : "structTab");
        panel.classList.toggle("active", active);
        panel.setAttribute("aria-hidden", active ? "false" : "true");
    }
    if (name === "struct" && state.autoFit)
        requestAnimationFrame(() => state.scene.fitToWindow());
}

function wireTabKeyboard(container, selector) {
    container.addEventListener("keydown", (e) => {
        const tabs = [...container.querySelectorAll(selector)];
        const current = tabs.indexOf(document.activeElement);
        if (current < 0) return;
        let next = null;
        if (e.key === "ArrowRight" || e.key === "ArrowDown") next = (current + 1) % tabs.length;
        else if (e.key === "ArrowLeft" || e.key === "ArrowUp") next = (current + tabs.length - 1) % tabs.length;
        else if (e.key === "Home") next = 0;
        else if (e.key === "End") next = tabs.length - 1;
        if (next === null) return;
        e.preventDefault();
        e.stopPropagation();
        tabs[next].focus();
        tabs[next].click();
    });
}

function setMobilePane(pane) {
    if (!["code", "visual", "ai"].includes(pane)) return;
    if (pane !== "ai") state.mobileReturn = pane;
    if (pane === "ai" && innerWidth < 768) DS.ai.setCollapsed(false);
    document.body.dataset.mobilePane = pane;
    for (const button of $("paneSwitcher").querySelectorAll("button[data-pane]")) {
        const active = button.dataset.pane === pane;
        button.classList.toggle("active", active);
        button.setAttribute("aria-pressed", active ? "true" : "false");
    }
    if (pane === "visual" && state.autoFit)
        requestAnimationFrame(() => state.scene.fitToWindow());
}

// --- init ---------------------------------------------------------------------------------
function init() {
    state.scene = new DS.scene.SceneView($("sceneHost"));
    state.scene.onUserAdjust = () => { state.autoFit = false; };

    DS.editor.init((text) => {
        state.source = text;
        state.edited = true;
        updateEditMode();
    });
    DS.execview.reset();
    DS.ai.init({
        getTrace: () => state.trace,
        getSource: () => state.source,
        getStep: () => state.stepIndex
    });
    DS.kb.init();
    DS.settings.init({ onConfig: applyConfig });
    DS.help.init();
    DS.kb.ensureLoaded().then(() => { if (state.trace) renderDiagnostics(); });

    $("slider").addEventListener("input", () => goTo(Number($("slider").value), true));
    $("playBtn").addEventListener("click", togglePlayback);
    $("playSpeed").addEventListener("change", () => {
        state.playRate = Number($("playSpeed").value) || 1;
        if (state.playing) schedulePlayback();
    });
    state.playRate = Number($("playSpeed").value) || 1;
    $("firstBtn").addEventListener("click", () => goTo(0, false));
    $("lastBtn").addEventListener("click", () => goTo(state.trace ? state.trace.steps.length - 1 : 0, false));
    $("prevBtn").addEventListener("click", () => {
        if (state.stepIndex < 1) { setStatus("已经是第一步了"); return; }
        goTo(state.stepIndex - 1, true);
    });
    $("nextBtn").addEventListener("click", () => {
        if (!state.trace || state.stepIndex + 1 >= state.trace.steps.length) {
            setStatus("已经是最后一步了"); return;
        }
        goTo(state.stepIndex + 1, true);
    });
    $("fitBtn").addEventListener("click", () => { state.autoFit = true; state.scene.fitToWindow(); });
    $("pngBtn").addEventListener("click", exportPng);
    $("kindCombo").addEventListener("change", onOverrideChange);
    $("objectCombo").addEventListener("change", () => { syncKindCombo(); renderExplanation(currentStep()); });
    $("animateChk").addEventListener("change", () => {
        if (!$("animateChk").checked) state.scene.finish();
        setStatus($("animateChk").checked ? "动画已开启（单步前进时增量动画）" : "动画已关闭");
    });
    $("runLang").addEventListener("change", () => DS.editor.setLanguage($("runLang").value));
    $("stdoutHead").addEventListener("click", () => {
        const collapsed = $("stdoutView").classList.toggle("collapsed");
        $("stdoutHead").setAttribute("aria-expanded", collapsed ? "false" : "true");
        $("stdoutHead").querySelector(".stdout-hint").textContent = collapsed ? "点击展开" : "点击折叠";
    });

    for (const [kind, label] of KIND_CHOICES) {
        const opt = document.createElement("option");
        opt.value = kind;
        opt.textContent = label + " (" + kind + ")";
        $("kindCombo").appendChild(opt);
    }
    refreshBackendCombo();

    for (const t of document.querySelectorAll("#tabBar .tab"))
        t.addEventListener("click", () => switchTab(t.dataset.tab));
    wireTabKeyboard($("tabBar"), ".tab");
    for (const button of $("paneSwitcher").querySelectorAll("button[data-pane]"))
        button.addEventListener("click", () => setMobilePane(button.dataset.pane));
    wireSplitter($("split1"), $("leftCol"), 1);
    wireSplitter($("split2"), $("aiSidebar"), -1);
    let resizeTimer = 0;
    window.addEventListener("resize", () => {
        clearTimeout(resizeTimer);
        resizeTimer = setTimeout(() => {
            if (state.autoFit && $("structTab").classList.contains("active")) state.scene.fitToWindow();
        }, 120);
    });

    $("fileInput").addEventListener("change", (ev) => {
        if (ev.target.files.length) readFile(ev.target.files[0]);
        ev.target.value = "";
    });
    $("openBtn").addEventListener("click", () => $("fileInput").click());
    $("kbBtn").addEventListener("click", () => DS.kb.open());

    const host = $("sceneHost");
    host.addEventListener("dragover", (ev) => { ev.preventDefault(); host.classList.add("dragover"); });
    host.addEventListener("dragleave", () => host.classList.remove("dragover"));
    host.addEventListener("drop", (ev) => {
        ev.preventDefault();
        host.classList.remove("dragover");
        if (ev.dataTransfer.files.length) readFile(ev.dataTransfer.files[0]);
    });

    document.addEventListener("keydown", (ev) => {
        if (DS.ui.hasOpenDialog()) return;
        const tag = (ev.target.tagName || "").toLowerCase();
        const inInput = tag === "input" || tag === "textarea" || tag === "select" ||
            tag === "button" || ev.target.isContentEditable;
        if (ev.ctrlKey && !ev.altKey && !ev.shiftKey) {
            const k = ev.key.toLowerCase();
            if (k === "r") { ev.preventDefault(); DS.server.run(); return; }
            if (k === "f") { ev.preventDefault(); goTo(0, false); return; }
            if (k === "p") { ev.preventDefault(); if (state.stepIndex < 1) setStatus("已经是第一步了"); else goTo(state.stepIndex - 1, true); return; }
            if (k === "n") { ev.preventDefault(); if (!state.trace || state.stepIndex + 1 >= state.trace.steps.length) setStatus("已经是最后一步了"); else goTo(state.stepIndex + 1, true); return; }
            if (k === "l") { ev.preventDefault(); goTo(state.trace ? state.trace.steps.length - 1 : 0, false); return; }
            if (k === "j") { ev.preventDefault(); DS.settings.open(); return; }
            if (k === "k") { ev.preventDefault(); DS.kb.open(); return; }
        }
        if (inInput) return;
        if (ev.key === "ArrowLeft") { goTo(state.stepIndex - 1, true); ev.preventDefault(); }
        else if (ev.key === "ArrowRight" || ev.key === " ") { goTo(state.stepIndex + 1, true); ev.preventDefault(); }
        else if (ev.key === "Home") { goTo(0, false); ev.preventDefault(); }
        else if (ev.key === "End") { goTo(state.trace ? state.trace.steps.length - 1 : 0, false); ev.preventDefault(); }
    });

    initSamples();
    if (!state.trace) {
        $("emptyHint").textContent = "选择内置示例，或打开 / 拖入 ds_run 导出的 trace JSON。";
        $("emptyHint").style.display = "";
    }
    switchTab("exec");
    updateNavigation();
    DS.server.init({ loadTrace, setStatus, onHealth, onRunState: setRunState });
}

document.addEventListener("DOMContentLoaded", init);

global.DS.app = { state, loadTrace, loadTraceText, goTo, exportPng, setStatus, applyConfig,
    setMobilePane, togglePlayback, stopPlayback };
})(typeof globalThis !== "undefined" ? globalThis : this);