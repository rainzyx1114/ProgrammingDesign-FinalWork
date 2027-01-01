// Code editor (D2): an editable textarea with a syntax-highlight layer behind it
// and a line-number + arrow gutter (red ▶ current, green ▶ next, red ! diagnostic),
// mirroring ui/codeeditor.cpp. Highlight spans come from the parity-verified
// DS.highlight port; the light-theme colors are remapped to VS-Code dark here so
// the port itself stays byte-faithful. Appearance (font size/color) is persisted
// in localStorage — never any credential.
(function (global) {
"use strict";
const DS = global.DS;

const DARK = {
    "#1d4ed8": "#569cd6",  // keyword
    "#7c3aed": "#c586c0",  // library
    "#b45309": "#b5cea8",  // number
    "#15803d": "#ce9178",  // string
    "#6b7280": "#6a9955",  // comment
    "#be185d": "#c586c0",  // preproc
    "": ""                 // plain -> inherit
};

const state = { lang: "cpp", markers: { current: 0, next: 0, diag: [] }, fontSize: 14, color: "#e7ecf3", onChange: null };
const $ = (id) => document.getElementById(id);

function escapeHtml(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

function lineHeight() { return Math.round(state.fontSize * 1.5 * 100) / 100; }

function applyAppearance() {
    const lh = lineHeight();
    for (const el of [$("codeInput"), $("codeHighlight")]) {
        el.style.fontSize = state.fontSize + "px";
        el.style.lineHeight = lh + "px";
    }
    $("codeHighlight").style.color = state.color;
    document.querySelectorAll(".gutter-line").forEach((g) => { g.style.height = lh + "px"; });
    document.querySelectorAll("#codeHighlight .hl-line").forEach((g) => { g.style.height = lh + "px"; });
}

function loadAppearance() {
    try {
        const fs = parseInt(localStorage.getItem("ds.editor.fontSize"), 10);
        if (fs >= 6 && fs <= 48) state.fontSize = fs;
        const c = localStorage.getItem("ds.editor.color");
        if (c && /^#[0-9a-fA-F]{6}$/.test(c)) state.color = c;
    } catch (e) { /* localStorage may be unavailable on file:// in some browsers */ }
}

function renderHighlight() {
    const source = $("codeInput").value;
    const lines = source.split("\n");
    const blocks = DS.highlight.highlight(source, state.lang).blocks;
    const lh = lineHeight();
    const diag = new Set(state.markers.diag);
    let html = "";
    for (let i = 0; i < lines.length; ++i) {
        const n = i + 1;
        let cls = "";
        if (n === state.markers.current) cls = "cur";
        else if (diag.has(n)) cls = "diag";
        else if (n === state.markers.next) cls = "next";
        const b = blocks[i];
        let inner = "";
        if (b && b.text === lines[i]) {
            for (const s of b.spans) {
                const txt = escapeHtml(b.text.substr(s.start, s.length));
                const color = DARK[s.color] !== undefined ? DARK[s.color] : s.color;
                if (!color && !s.bold && !s.italic) { inner += txt; continue; }
                let style = "";
                if (color) style += "color:" + color + ";";
                if (s.bold) style += "font-weight:bold;";
                if (s.italic) style += "font-style:italic;";
                inner += "<span style='" + style + "'>" + txt + "</span>";
            }
        } else {
            inner = escapeHtml(lines[i]);
        }
        html += "<span class='hl-line " + cls + "' style='height:" + lh + "px'>" + (inner || "") + "</span>";
    }
    $("codeHighlight").innerHTML = "<span class='hl-inner'>" + html + "</span>";
    renderGutter(lines.length);
    syncScroll();
}

function renderGutter(count) {
    const lh = lineHeight();
    const diag = new Set(state.markers.diag);
    let html = "";
    for (let i = 1; i <= count; ++i) {
        let arrow = "", acls = "";
        if (i === state.markers.current) { arrow = "▶"; acls = "cur"; }
        else if (i === state.markers.next) { arrow = "▶"; acls = "next"; }
        else if (diag.has(i)) { arrow = "!"; acls = "diag"; }
        html += "<div class='gutter-line' style='height:" + lh + "px'>" +
                "<span class='gutter-arrow " + acls + "'>" + arrow + "</span>" +
                "<span class='gutter-num'>" + i + "</span></div>";
    }
    $("gutter").innerHTML = "<div class='gutter-inner'>" + html + "</div>";
}

function syncScroll() {
    const ta = $("codeInput");
    const hi = $("codeHighlight").querySelector(".hl-inner");
    const gi = $("gutter").querySelector(".gutter-inner");
    if (hi) hi.style.transform = "translate(" + (-ta.scrollLeft) + "px," + (-ta.scrollTop) + "px)";
    if (gi) gi.style.transform = "translateY(" + (-ta.scrollTop) + "px)";
}

function setSource(text, lang) {
    if (lang) state.lang = lang;
    $("codeInput").value = text == null ? "" : text;
    state.markers = { current: 0, next: 0, diag: [] };
    renderHighlight();
}
function getSource() { return $("codeInput").value; }
function setLanguage(lang) { state.lang = lang; renderHighlight(); }
function setMarkers(m) {
    state.markers = { current: m.current || 0, next: m.next || 0, diag: m.diag || [] };
    renderHighlight();
    if (state.markers.current > 0) scrollToLine(state.markers.current);
}
function scrollToLine(n) {
    const ta = $("codeInput");
    const top = (n - 1) * lineHeight();
    if (top < ta.scrollTop || top > ta.scrollTop + ta.clientHeight - lineHeight() * 2)
        ta.scrollTop = Math.max(0, top - ta.clientHeight / 3);
    syncScroll();
}

// --- font dialog (mirrors QInputDialog size + QColorDialog color) -----------
function openFontDialog() {
    let ov = $("fontOverlay");
    if (!ov) {
        ov = document.createElement("div");
        ov.id = "fontOverlay";
        ov.className = "overlay";
        ov.setAttribute("aria-hidden", "true");
        ov.innerHTML =
            "<div class='dialog dialog-font' role='dialog' aria-modal='true' aria-labelledby='fontTitle'>" +
            "<div class='dialog-head'><h3 id='fontTitle'>编辑器字体</h3><span class='spacer'></span><button class='ghost icon-only' id='fontClose' aria-label='关闭字体设置'><svg class='icon' aria-hidden='true'><use href='#i-close'/></svg></button></div>" +
            "<div class='dialog-body'>" +
            "<div class='field'><label for='fontSizeInput'>字号 (6–48)</label><input type='number' id='fontSizeInput' min='6' max='48'></div>" +
            "<div class='field'><label for='fontColorInput'>字色</label><input type='color' id='fontColorInput' style='flex:0 0 64px;height:36px;padding:2px'></div>" +
            "</div><div class='dialog-foot'><button class='ghost' id='fontCancel'>取消</button><button id='fontOk' class='primary'>应用</button></div></div>";
        document.body.appendChild(ov);
        const close = () => DS.ui.closeDialog(ov);
        $("fontClose").onclick = $("fontCancel").onclick = close;
        ov.addEventListener("click", (ev) => { if (ev.target === ov) close(); });
        $("fontOk").onclick = () => {
            const fs = parseInt($("fontSizeInput").value, 10);
            if (fs >= 6 && fs <= 48) state.fontSize = fs;
            state.color = $("fontColorInput").value;
            try {
                localStorage.setItem("ds.editor.fontSize", String(state.fontSize));
                localStorage.setItem("ds.editor.color", state.color);
            } catch (e) { /* ignore */ }
            applyAppearance();
            renderHighlight();
            close();
        };
    }
    $("fontSizeInput").value = state.fontSize;
    $("fontColorInput").value = state.color;
    DS.ui.openDialog(ov, { initialFocus: $("fontSizeInput") });
}

function init(onChange) {
    state.onChange = onChange;
    loadAppearance();
    const ta = $("codeInput");
    ta.addEventListener("input", () => { renderHighlight(); if (state.onChange) state.onChange(ta.value); });
    ta.addEventListener("scroll", syncScroll);
    ta.addEventListener("keydown", (ev) => {
        if (ev.key === "Tab") {
            ev.preventDefault();
            const s = ta.selectionStart, e = ta.selectionEnd;
            ta.value = ta.value.slice(0, s) + "    " + ta.value.slice(e);
            ta.selectionStart = ta.selectionEnd = s + 4;
            renderHighlight();
            if (state.onChange) state.onChange(ta.value);
        }
    });
    $("fontBtn").addEventListener("click", openFontDialog);
    applyAppearance();
    renderHighlight();
}

global.DS = global.DS || {};
global.DS.editor = { init, setSource, getSource, setLanguage, setMarkers, scrollToLine };
})(typeof globalThis !== "undefined" ? globalThis : this);