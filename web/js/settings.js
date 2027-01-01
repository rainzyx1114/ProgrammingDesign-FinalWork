// Settings dialog ported from ui/toolchain_dialog.cpp. Server mode reads/writes
// through /api/config (ds_probe single-sources the desktop discovery rules).
// The API key is write-only: the server reports hasKey, never the key itself.
// file:// mode shows a read-only notice -- config needs the local server.
(function (global) {
"use strict";
const DS = global.DS;

let onConfig = null;

function esc(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;")
        .replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}

function isServer() {
    return location.protocol === "http:" || location.protocol === "https:";
}

function availLabel(ok, why) {
    return ok
        ? "<span class='avail avail-ok'>可用</span>"
        : "<span class='avail avail-error' title='" + esc(why || "") + "'>不可用" +
          (why ? "（" + esc(why) + "）" : "") + "</span>";
}

function renderForm(data) {
    const body = document.getElementById("settingsBody");
    const writable = isServer() && !!data;
    const a = (data && data.availability) || {};
    const t = (data && data.toolchain) || {};
    const ai = (data && data.ai) || {};
    let html = "<div id='settingsFeedback' class='form-feedback' role='status' aria-live='polite'></div>";
    if (!isServer()) {
        html += "<div class='banner diag-banner settings-notice'>" +
            "file:// 离线模式无法读取或修改工具链配置。请以服务模式打开（python web/serve.py）后使用设置。</div>";
    } else if (!data) {
        html += "<div class='banner error settings-notice'>" +
            "无法读取配置：本地服务未响应 /api/config（ds_probe 是否已构建？）。</div>";
    }
    html += "<h4 class='settings-section-title'>工具链</h4>";
    const rows = [
        ["gxx", "g++ 路径", t.gxx, availLabel(a.gdbCpp, a.gdbWhy)],
        ["gdb", "GDB 路径", t.gdb, availLabel(a.gdbCpp, a.gdbWhy)],
        ["python", "Python 路径", t.python, availLabel(a.pythonTracer, a.pythonWhy)]
    ];
    for (const [key, label, value, avail] of rows) {
        html += "<div class='field'><label for='cfg_" + key + "'>" + label + "</label>" +
            "<input type='text' id='cfg_" + key + "' value='" + esc(value || "") + "'" +
            (writable ? "" : " disabled") + ">" + avail + "</div>";
    }
    html += "<div class='field'><label>内置解释器</label><span class='avail avail-ok'>始终可用（离线兜底）</span></div>";
    html += "<h4 class='settings-section-title'>AI 设置（密钥只保存在服务端）</h4>";
    html += "<div class='field'><label for='cfg_apiKey'>API Key</label>" +
        "<input type='password' id='cfg_apiKey' autocomplete='off' placeholder='" +
        (ai.hasKey ? "已配置（留空保持不变）" : "未配置") + "'" + (writable ? "" : " disabled") + ">" +
        (ai.hasKey ? "<span class='avail avail-ok'>已配置</span>"
                   : "<span class='avail'>未配置</span>") + "</div>";
    html += "<div class='field'><label for='cfg_apiEndpoint'>API 端点</label>" +
        "<input type='text' id='cfg_apiEndpoint' value='" + esc(ai.endpoint || "") + "'" +
        (writable ? "" : " disabled") + "></div>";
    html += "<div class='field'><label for='cfg_apiModel'>模型</label>" +
        "<input type='text' id='cfg_apiModel' value='" + esc(ai.model || "") + "'" +
        (writable ? "" : " disabled") + "></div>";
    html += "<p class='muted settings-note'>密钥写入仓库根目录的 config.local.json（已 gitignore），" +
        "也可用环境变量 DS_API_KEY 提供；浏览器永远不会收到密钥本身。" +
        "服务端仅绑定 127.0.0.1。代码以当前用户权限运行，没有沙箱。</p>";
    body.innerHTML = html;
    document.getElementById("settingsSaveBtn").disabled = !writable;
    document.getElementById("settingsProbeBtn").disabled = !isServer();
}

function feedback(message, error) {
    const el = document.getElementById("settingsFeedback");
    if (!el) return;
    el.textContent = message;
    el.classList.toggle("error-text", !!error);
    el.setAttribute("role", error ? "alert" : "status");
}

async function fetchConfig() {
    try {
        const res = await fetch("/api/config");
        if (!res.ok) return null;
        return await res.json();
    } catch (e) {
        return null;
    }
}

async function open() {
    const overlay = document.getElementById("settingsOverlay");
    DS.ui.openDialog(overlay, { initialFocus: "#settingsProbeBtn" });
    renderForm(null);
    if (!isServer()) return;
    const data = await fetchConfig();
    renderForm(data);
    if (data && onConfig) onConfig(data);
}

async function probe() {
    const button = document.getElementById("settingsProbeBtn");
    DS.ui.setBusy(button, true);
    feedback("正在重新探测工具链…");
    try {
        const res = await fetch("/api/probe");
        const data = await res.json().catch(() => null);
        if (!res.ok || !data) {
            feedback("探测失败：" + ((data && data.error) || ("HTTP " + res.status)), true);
            return;
        }
        const typed = {};
        for (const k of ["gxx", "gdb", "python", "apiEndpoint", "apiModel"]) {
            const el = document.getElementById("cfg_" + k);
            if (el) typed[k] = el.value;
        }
        renderForm(data);
        for (const k of Object.keys(typed)) {
            const el = document.getElementById("cfg_" + k);
            if (el) el.value = typed[k];
        }
        feedback("工具链状态已更新");
        if (onConfig) onConfig(data);
    } catch (e) {
        feedback("无法连接本地服务（是否已停止？）", true);
    } finally {
        DS.ui.setBusy(button, false);
    }
}

async function save() {
    const payload = {};
    for (const k of ["gxx", "gdb", "python", "apiEndpoint", "apiModel"]) {
        const el = document.getElementById("cfg_" + k);
        if (el) payload[k] = el.value;
    }
    const keyEl = document.getElementById("cfg_apiKey");
    if (keyEl && keyEl.value !== "") payload.apiKey = keyEl.value;
    const button = document.getElementById("settingsSaveBtn");
    DS.ui.setBusy(button, true);
    feedback("正在保存设置…");
    try {
        const res = await fetch("/api/config", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify(payload)
        });
        const data = await res.json().catch(() => null);
        if (!res.ok || !data) {
            feedback("保存失败：" + ((data && data.error) || ("HTTP " + res.status)), true);
            return;
        }
        if (onConfig) onConfig(data);
        DS.ui.closeDialog(document.getElementById("settingsOverlay"));
        if (DS.app && DS.app.setStatus) DS.app.setStatus("设置已保存");
    } catch (e) {
        feedback("无法连接本地服务（是否已停止？）。输入内容已保留。", true);
    } finally {
        DS.ui.setBusy(button, false);
    }
}

function init(opts) {
    onConfig = opts && opts.onConfig;
    const overlay = document.getElementById("settingsOverlay");
    document.getElementById("settingsBtn").addEventListener("click", open);
    document.getElementById("settingsSaveBtn").addEventListener("click", save);
    document.getElementById("settingsProbeBtn").addEventListener("click", probe);
    for (const btn of document.querySelectorAll("[data-close='settingsOverlay']"))
        btn.addEventListener("click", () => DS.ui.closeDialog(overlay));
    overlay.addEventListener("click", (e) => {
        if (e.target === overlay) DS.ui.closeDialog(overlay);
    });
}

global.DS.settings = { init, open, probe };
})(typeof globalThis !== "undefined" ? globalThis : this);
