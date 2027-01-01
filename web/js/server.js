// Local-server bridge: health probe + live runs. Activates ONLY when the page
// is served over http(s); on file:// it reports "offline" and never probes, so
// the static viewer stays fully offline. The server (web/serve.py) binds
// 127.0.0.1 only and runs user code with user privileges: there is no sandbox.
(function (global) {
"use strict";
const DS = global.DS;

let opts = null;
let running = false;

function isServer() {
    return location.protocol === "http:" || location.protocol === "https:";
}

async function init(callbacks) {
    opts = callbacks;
    if (!isServer()) { opts.onHealth(null); return; }
    let health = null;
    try {
        const res = await fetch("/api/health");
        if (res.ok) health = await res.json();
    } catch (e) { /* static hosting without the API */ }
    if (!health || !health.ok) { opts.onHealth(null); return; }
    opts.onHealth(health);
    document.getElementById("runBtn").addEventListener("click", run);
    if (!health.availability) {
        // cold probe cache: probe once so the status bar shows real availability
        try {
            const res = await fetch("/api/probe");
            const data = await res.json().catch(() => null);
            if (res.ok && data && data.availability)
                opts.onHealth(Object.assign({}, health, { availability: data.availability }));
        } catch (e) { /* stay with lazy availability */ }
    }
}

async function run() {
    if (!isServer()) {
        opts.setStatus("file:// 离线模式无法运行代码；请以服务模式打开（python web/serve.py）", 5000);
        return;
    }
    if (running) return;
    const btn = document.getElementById("runBtn");
    if (btn.disabled) {
        opts.setStatus(btn.title || "运行不可用");
        return;
    }
    const source = DS.editor.getSource();
    if (!source.trim()) {
        opts.setStatus("请先在左侧编辑器输入代码。");
        return;
    }
    running = true;
    if (opts.onRunState) opts.onRunState(true);
    DS.ui.setBusy(btn, true);
    opts.setStatus("运行中……（代码以当前用户权限在本机执行，没有沙箱）", 120000);
    try {
        const res = await fetch("/api/run", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({
                source,
                language: document.getElementById("runLang").value,
                backend: document.getElementById("runBackend").value,
                steps: Number(document.getElementById("runSteps").value) || 2000,
                timeout: Number(document.getElementById("runTimeout").value) || 10000
            })
        });
        const body = await res.json().catch(() => null);
        if (!res.ok || !body) {
            opts.setStatus("运行失败：" + ((body && body.error) || `HTTP ${res.status}`), 8000);
            return;
        }
        opts.loadTrace(body.trace, source, "浏览器运行");
        opts.setStatus(`完成：exit ${body.exitCode}` +
            (body.stderr ? "，stderr：" + body.stderr : ""), 8000);
        DS.ai.analyzeCurrent();
    } catch (e) {
        opts.setStatus("无法连接本地服务（是否已停止？）。静态回放不受影响。", 8000);
    } finally {
        running = false;
        DS.ui.setBusy(btn, false);
        if (opts.onRunState) opts.onRunState(false);
    }
}

global.DS.server = { init, run };
})(typeof globalThis !== "undefined" ? globalThis : this);