// AI sidebar ported from ui/panels/ai_sidebar.cpp + code_analysis/src/ai_analyzer.cpp.
// Online requests go through the local server proxy (/api/ai) which holds the
// API key server-side; the browser never sees the key. On file:// (or without a
// configured key) only the offline rule-based explain + retrieval bubbles work.
(function (global) {
"use strict";
const DS = global.DS;

const SYSTEM_MSG =
    "You are an expert programming teacher who analyses C/C++ and Python code. " +
    "You explain what the code does, identify bugs, suggest improvements, " +
    "and highlight data-structure / OOP / language concepts. " +
    "When an execution context is provided, it comes from a real debugger or " +
    "tracer: ground every claim in it, quote the real line numbers and variable " +
    "names it contains, and say so explicitly when something is uncertain. " +
    "Never invent variables, values or line numbers that are not in the context. " +
    "Always respond in the following JSON format exactly — do NOT include markdown fences or extra text:\n" +
    "{\n" +
    "  \"explanation\": \"...high level overview...\",\n" +
    "  \"stepByStep\": \"...detailed step-by-step walkthrough...\",\n" +
    "  \"suggestions\": \"...improvement ideas...\",\n" +
    "  \"potentialBugs\": \"...bugs or issues found...\",\n" +
    "  \"concepts\": \"...data structures / OOP / language concepts demonstrated...\"\n" +
    "}\n" +
    "Use proper JSON escaping for quotes and newlines inside string values.";

const state = {
    mode: "manual",          // "manual" | "ai"  (Qt: MANUAL / AI_TEACHING)
    serverAvailable: false,
    hasKey: false,
    history: [],             // [{role, content}] follow-up conversation
    firstAnalysisDone: false,
    inFlight: false,
    stopRequested: false,
    jobId: null,
    opts: null,
    els: {}
};

function esc(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;")
        .replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}
function nl2br(s) { return esc(s).replace(/\n/g, "<br>"); }

// ---- Markdown detection / rendering (ports of ai_sidebar.cpp helpers) ----
function looksLikeMarkdown(text) {
    let totalLines = 0, mdLines = 0;
    for (const line of text.split("\n")) {
        const t = line.trim();
        if (t === "") continue;
        totalLines++;
        if (t.startsWith("#") || t.startsWith("```") ||
            t.startsWith("- ") || t.startsWith("* ") ||
            /^\d+\.\s/.test(t) || t.startsWith("> ") ||
            (t.startsWith("|") && t.endsWith("|")) ||
            t === "---" || t === "***" || t === "___" ||
            t.includes("**") || t.includes("`")) mdLines++;
    }
    return totalLines > 0 && (mdLines >= 2 || mdLines / totalLines >= 0.2);
}

function mdToBubbleHtml(mdText) {
    let html = DS.markdown.toHtml(mdText, "", () => false);
    const bodyStart = html.indexOf("<body");
    const open = bodyStart >= 0 ? html.indexOf(">", bodyStart) + 1 : html.indexOf(">") + 1;
    const close = html.lastIndexOf("</body>");
    if (close > open) html = html.slice(open, close);
    return "<div class='md'>" + html + "</div>";
}

function plainBubble(text, tone) {
    return "<div class='ai-plain " + (tone || "info") + "'>" + nl2br(text) + "</div>";
}

function infoBubble(text) {
    return plainBubble(text, "info");
}

// ---- chat DOM ----
function appendBubble(sender, html, extraClass) {
    const chat = state.els.chat;
    const nearBottom = chat.scrollHeight - chat.scrollTop - chat.clientHeight < 80;
    const div = document.createElement("div");
    div.className = "bubble " + sender + (extraClass ? " " + extraClass : "");
    div.innerHTML = html;
    chat.appendChild(div);
    if (nearBottom || sender === "user") chat.scrollTop = chat.scrollHeight;
    return div;
}

function setLoading(on) {
    state.els.send.style.display = on ? "none" : "";
    state.els.stop.style.display = on ? "" : "none";
    state.els.chat.setAttribute("aria-busy", on ? "true" : "false");
    let loading = document.getElementById("aiLoadingBubble");
    if (on && !loading) {
        loading = appendBubble("ai", "<span class='muted ai-loading'><span class='spinner' aria-hidden='true'></span>AI 正在分析…可点击停止</span>", "loading");
        loading.id = "aiLoadingBubble";
        loading.setAttribute("role", "status");
    } else if (!on && loading) {
        loading.remove();
    }
}

// ---- AIAnalyzer ports ----
function stripFences(s) {
    s = s.trim();
    if (s.startsWith("```json")) s = s.slice(7);
    else if (s.startsWith("```")) s = s.slice(3);
    if (s.endsWith("```")) s = s.slice(0, -3);
    return s.trim();
}

function parseResponse(raw, allowPlainText) {
    const result = { success: false, explanation: "", stepByStep: "", suggestions: "",
                     potentialBugs: "", concepts: "", rawResponse: raw, errorMessage: "" };
    const text = raw.trim();
    if (text === "") { result.errorMessage = "Empty response from AI API"; return result; }
    const inner = stripFences(text);
    let doc = null;
    try { doc = JSON.parse(inner); } catch (e) { /* not JSON */ }
    if (doc && typeof doc === "object" && !Array.isArray(doc)) {
        const str = (k) => typeof doc[k] === "string" ? doc[k] : "";
        result.explanation = str("explanation");
        result.stepByStep = str("stepByStep");
        result.suggestions = str("suggestions");
        result.potentialBugs = str("potentialBugs");
        result.concepts = str("concepts");
        if (result.explanation !== "" || result.stepByStep !== "") {
            result.success = true;
            return result;
        }
    }
    if (allowPlainText) {
        result.success = true;
        result.explanation = inner;
        return result;
    }
    result.errorMessage = "Could not parse AI response JSON. Raw response:\n" + raw;
    return result;
}

function buildPrompt(sourceCode, extraContext) {
    let prompt = "请分析以下代码，给出完整的中文教学讲解。\n\n";
    prompt += "=== 源代码 ===\n" + sourceCode + "\n\n";
    if (extraContext !== "")
        prompt += "=== 真实执行上下文（由调试器/跟踪器采集，讲解必须以此为准）===\n" + extraContext + "\n\n";
    prompt += "基于以上信息，给出包含 explanation、stepByStep、suggestions、" +
              "potentialBugs、concepts 五个字段的 JSON 响应。" +
              "stepByStep 必须引用上下文中真实出现的行号与变量名。";
    return prompt;
}

// ---- response rendering (formatAIResponse / renderAIResponse ports) ----
const SECTIONS = [
    ["explanation", "代码解释"],
    ["stepByStep", "逐步分析"],
    ["suggestions", "改进建议"],
    ["potentialBugs", "潜在问题"],
    ["concepts", "涉及概念"]
];

function formatAIResponse(result) {
    let html = "";
    for (const [key, title] of SECTIONS) {
        if (!result[key]) continue;
        html += "<section class='ai-section ai-section-" + key + "'>" +
            "<h4>" + title + "</h4><div>" + nl2br(result[key]) + "</div></section>";
    }
    return html;
}

function renderAIResponse(result) {
    if (result.success) {
        const onlyExplanation = result.explanation !== "" &&
            result.stepByStep === "" && result.suggestions === "" &&
            result.potentialBugs === "" && result.concepts === "";
        if (onlyExplanation && looksLikeMarkdown(result.explanation))
            return mdToBubbleHtml(result.explanation);
        if (result.explanation !== "" || result.stepByStep !== "" ||
            result.suggestions !== "" || result.potentialBugs !== "" || result.concepts !== "")
            return formatAIResponse(result);
    }
    const text = (result.rawResponse || "").trim();
    if (text === "") {
        return "<div class='ai-error' role='alert'><b>AI 分析失败</b><br>" +
            nl2br(result.errorMessage) + "</div>";
    }
    if (looksLikeMarkdown(text)) return mdToBubbleHtml(text);
    return "<div class='ai-text'>" + nl2br(text) + "</div>";
}

// ---- grounded context (buildGroundedContext / retrievalQuery ports) ----
function kbDocs() {
    if (DS.kb && typeof DS.kb.docs === "function") return DS.kb.docs();
    if (DS.kbBundle && DS.kbBundle.files) {
        const idx = DS.notebook.buildIndex(DS.kbBundle.files);
        return idx.knowledge.concat(idx.errors).map((e) => ({ title: e.title, body: e.body }));
    }
    return [];
}

function retrievalQuery(question) {
    const trace = state.opts.getTrace();
    let query = question;
    if (trace) {
        for (const d of trace.diagnostics) query += "\n" + d.message;
        if (trace.steps.length > 0) {
            for (const obj of trace.steps[trace.steps.length - 1].objects) {
                if (obj.kind === DS.ck.Object) continue;
                query += " " + DS.aicontext.kindLabel(obj.kind);
            }
        }
    }
    return query;
}

function buildGroundedContext(question, step) {
    const trace = state.opts.getTrace();
    const docs = kbDocs();
    const hits = DS.retrieval.rank(docs, retrievalQuery(question), 2);
    const entries = hits.map((h) => [docs[h.index].title, docs[h.index].body]);
    return DS.aicontext.build({
        source: state.opts.getSource(),
        language: trace ? trace.language : "",
        trace: trace && trace.steps.length > 0 ? trace : null,
        currentStep: step,
        entries
    });
}

// ---- server proxy call ----
async function callChat(messages) {
    const jobId = "web-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 10);
    state.jobId = jobId;
    const res = await fetch("/api/ai", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ jobId, messages })
    });
    const body = await res.json().catch(() => null);
    if (!res.ok || !body)
        return { error: (body && body.error) || ("AI 请求失败（HTTP " + res.status + "）") };
    if (body.cancelled) return { cancelled: true };
    return { content: body.content };
}

// ---- request shell (beginAIRequest port) ----
async function beginRequest(work) {
    if (state.inFlight) return;
    state.inFlight = true;
    state.stopRequested = false;
    setLoading(true);
    let outcome;
    try {
        outcome = await work();
    } catch (e) {
        outcome = { error: "无法连接本地服务（是否已停止？）。离线讲解不受影响。" };
    }
    setLoading(false);
    state.inFlight = false;
    state.jobId = null;
    if (state.stopRequested) { state.stopRequested = false; return; }
    if (outcome.cancelled) {
        appendBubble("ai", plainBubble("请求已取消。", "warning"));
        return;
    }
    if (outcome.error) {
        appendBubble("ai", renderAIResponse({ success: false, rawResponse: "", errorMessage: outcome.error }));
        return;
    }
    const result = outcome.result;
    if (result.success || result.rawResponse !== "") state.firstAnalysisDone = true;
    appendBubble("ai", renderAIResponse(result));
}

// ---- analyze / follow-up (AIAnalyzer ports) ----
function analyze(sourceCode, extraContext) {
    state.history = [];
    const prompt = buildPrompt(sourceCode, extraContext);
    const messages = [{ role: "system", content: SYSTEM_MSG }, { role: "user", content: prompt }];
    return callChat(messages).then((resp) => {
        if (resp.error || resp.cancelled) return resp;
        const result = parseResponse(resp.content, false);
        state.history.push({ role: "user", content: prompt });
        if (result.success) state.history.push({ role: "assistant", content: resp.content });
        return { result };
    });
}

function askFollowUp(question) {
    if (state.history.length === 0)
        return Promise.resolve({ error: "No active analysis session. Call analyze() first." });
    const messages = [{ role: "system", content: SYSTEM_MSG }].concat(state.history, [{
        role: "user",
        content: "This is a follow-up question. Please answer naturally in plain text " +
                 "without requiring any special JSON format.\n\n" + question
    }]);
    return callChat(messages).then((resp) => {
        if (resp.error || resp.cancelled) return resp;
        const result = parseResponse(resp.content, true);
        if (result.success) {
            state.history.push({ role: "user", content: question });
            state.history.push({ role: "assistant", content: resp.content });
        }
        return { result };
    });
}

// ---- public actions ----
function analyzeCurrent() {
    const source = state.opts.getSource();
    if (state.inFlight || !source || state.mode !== "ai" || !state.hasKey) return;
    const context = buildGroundedContext("", -1);
    beginRequest(() => analyze(source, context));
}

function askAI(question) {
    if (state.inFlight) return;
    if (state.mode !== "ai") {
        appendBubble("ai", infoBubble("请先点击侧边栏顶部的模式按钮切换到 AI 分析模式。"));
        return;
    }
    if (!state.serverAvailable) {
        appendBubble("ai", infoBubble("当前为 file:// 离线模式，无法联网调用 AI。请以服务模式打开（python web/serve.py），或在下方使用「解释这一步」的离线讲解。"));
        return;
    }
    if (!state.hasKey) {
        appendBubble("ai", infoBubble("请先在「设置 → 工具链与 AI 设置」中配置 API Key（密钥只保存在服务端，不会下发到浏览器）。"));
        return;
    }
    appendBubble("user", nl2br(question));
    const context = buildGroundedContext(question, state.opts.getStep());
    const source = state.opts.getSource();
    const firstDone = state.firstAnalysisDone;
    beginRequest(() => firstDone ? askFollowUp(question)
                                 : analyze(source + "\n\n用户的问题：" + question, context));
}

function explainCurrentStep() {
    const trace = state.opts.getTrace();
    const step = state.opts.getStep();
    if (!trace || trace.steps.length === 0 || step < 0 || step >= trace.steps.length) {
        appendBubble("ai", infoBubble("请先点击「运行」执行代码。"));
        return;
    }
    if (!state.hasKey || !state.serverAvailable) {
        const text = DS.aicontext.offlineExplain(trace, step);
        appendBubble("ai", plainBubble(text, "warning"), "offline");
        const docs = kbDocs();
        const hits = DS.retrieval.rank(docs, retrievalQuery(""), 2);
        for (const h of hits) {
            const body = docs[h.index].body.slice(0, 600);
            appendBubble("ai", mdToBubbleHtml("### 相关条目：" + docs[h.index].title + "\n\n" + body));
        }
        return;
    }
    const s = trace.steps[step];
    const vars = [];
    if (s.frames.length > 0) {
        for (const v of s.frames[0].locals)
            vars.push(v.name + " (" + v.type + ") = " + v.value.display);
    }
    const question = "请只解释第 " + step + " 步：源文件第 " + s.line + " 行，函数 " +
        s.function + "，事件 " + s.event + "。该步执行前最内层栈帧的局部变量为：" +
        (vars.length === 0 ? "（无）" : vars.join(", ")) +
        "。请说明这一行做了什么、变量为何是这些值。";
    askAI(question);
}

function send() {
    if (state.inFlight) return;
    const trace = state.opts.getTrace();
    if (!trace || trace.steps.length === 0) {
        appendBubble("ai", infoBubble("请先点击「运行」执行代码后再提问。"));
        return;
    }
    const question = state.els.input.value.trim();
    if (question === "") return;
    state.els.input.value = "";
    askAI(question);
}

async function stop() {
    if (!state.inFlight) return;
    state.stopRequested = true;
    if (state.jobId) {
        try {
            await fetch("/api/ai/cancel", {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({ jobId: state.jobId })
            });
        } catch (e) { /* server gone; result will be discarded anyway */ }
    }
    setLoading(false);
    appendBubble("ai", plainBubble("已停止生成", "warning"));
}

function setMode(mode) {
    state.mode = mode;
    const ai = mode === "ai";
    state.els.modeBtn.textContent = ai ? "AI 分析" : "标准模式";
    state.els.modeBtn.classList.toggle("offline", !ai);
    state.els.modeBtn.setAttribute("aria-pressed", ai ? "true" : "false");
    state.els.modeLabel.textContent = ai
        ? "AI 深度分析模式 — 运行代码后自动分析，可追问"
        : "标准模式 — 切换到 AI 模式以提问（离线讲解始终可用）";
    state.els.modeLabel.classList.toggle("active", ai);
    state.els.input.disabled = !ai;
    state.els.send.disabled = !ai;
    state.els.input.placeholder = ai ? "向 AI 提问，分析这段代码…" : "切换到 AI 模式以向 AI 提问…";
}

function toggleMode() {
    if (state.mode === "manual") {
        if (!state.serverAvailable) {
            appendBubble("ai", infoBubble("file:// 离线模式无法调用在线 AI。请以服务模式打开（python web/serve.py）并在设置中配置密钥；离线讲解可直接使用「解释这一步」。"));
            return;
        }
        if (!state.hasKey) {
            appendBubble("ai", infoBubble("请先在「设置 → 工具链与 AI 设置」中配置 API Key，再切换到 AI 分析模式。"));
            return;
        }
        setMode("ai");
    } else {
        setMode("manual");
    }
}

function setCollapsed(collapsed) {
    const hadFocus = collapsed && state.els.main.contains(document.activeElement);
    if (collapsed && innerWidth < 768 && DS.app && DS.app.setMobilePane) {
        DS.app.setMobilePane(DS.app.state.mobileReturn || "code");
        if (hadFocus) {
            const pane = DS.app.state.mobileReturn || "code";
            const button = document.querySelector(`#paneSwitcher button[data-pane="${pane}"]`);
            if (button) button.focus();
        }
    } else if (hadFocus) {
        state.els.railToggle.focus();
    }
    state.els.sidebar.classList.toggle("collapsed", collapsed);
    state.els.collapseBtn.setAttribute("aria-expanded", collapsed ? "false" : "true");
    state.els.railToggle.setAttribute("aria-expanded", collapsed ? "false" : "true");
    state.els.main.setAttribute("aria-hidden", collapsed ? "true" : "false");
}

function clearChat() {
    state.els.chat.innerHTML = "";
    state.history = [];
    state.firstAnalysisDone = false;
    welcome();
}

function welcome() {
    appendBubble("ai", infoBubble(
        "欢迎使用 AI 答疑侧栏。\n" +
        "· 「解释这一步」：无密钥时给出基于真实执行轨迹的离线讲解 + 知识库检索；配置密钥后走接地式 AI 分析。\n" +
        "· 顶部模式按钮切换 AI/标准模式；AI 模式下运行代码会自动首次分析，之后可追问。\n" +
        "· 密钥只保存在本地服务端，浏览器不会接触密钥。"));
}

function setTrace() {
    state.firstAnalysisDone = false;
    state.history = [];
}

function setServer({ available, hasKey }) {
    state.serverAvailable = !!available;
    state.hasKey = !!hasKey;
    if (!state.hasKey && state.mode === "ai") setMode("manual");
}

function init(opts) {
    state.opts = opts;
    state.els = {
        sidebar: document.getElementById("aiSidebar"),
        main: document.getElementById("aiMain"),
        chat: document.getElementById("aiChat"),
        input: document.getElementById("aiInput"),
        send: document.getElementById("aiSend"),
        stop: document.getElementById("aiStop"),
        modeBtn: document.getElementById("aiModeBtn"),
        collapseBtn: document.getElementById("aiCollapseBtn"),
        railToggle: document.getElementById("aiRailToggle")
    };
    const head = document.querySelector(".ai-head");
    const label = document.createElement("div");
    label.id = "aiModeLabel";
    head.parentNode.insertBefore(label, head.nextSibling);
    state.els.modeLabel = label;

    state.els.modeBtn.addEventListener("click", toggleMode);
    state.els.collapseBtn.addEventListener("click", () => setCollapsed(true));
    state.els.railToggle.addEventListener("click", () =>
        setCollapsed(!state.els.sidebar.classList.contains("collapsed") ? true : false));
    document.getElementById("aiExplainBtn").addEventListener("click", explainCurrentStep);
    document.getElementById("aiClearBtn").addEventListener("click", clearChat);
    state.els.send.addEventListener("click", send);
    state.els.stop.addEventListener("click", stop);
    state.els.input.addEventListener("keydown", (e) => {
        if (e.key === "Enter" && !e.shiftKey) { e.preventDefault(); send(); }
    });
    setMode("manual");
    setCollapsed(innerWidth < 1200);
    welcome();
}

global.DS.ai = { init, setTrace, setServer, analyzeCurrent, explainCurrentStep, setCollapsed };
})(typeof globalThis !== "undefined" ? globalThis : this);