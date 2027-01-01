// Knowledge book dialog ported from knowledgebook/knowledgebookwidget.cpp.
// Server mode: full CRUD through /api/kb/* (writes are contained + serialized
// server-side). file:// mode: read-only browse/search over the embedded
// kb_bundle.js snapshot; write actions are honestly disabled.
(function (global) {
"use strict";
const DS = global.DS;

const state = {
    loaded: false,
    writable: false,
    files: [],
    dirs: [],                  // category dirs incl. empty ones (Qt scanFolder parity)
    imagesSet: new Set(),      // server: rel paths that exist
    bundleImages: {},          // file://: rel path -> data URI
    index: { knowledge: [], errors: [] },
    tab: "knowledge",
    currentRel: null,
    editing: false,
    dirty: false,
    filter: "",
    selectedRel: "KnowledgeBase",
    selectedKind: "folder",
    statusTimer: null,
    capture: null              // pending capture payload
};

const els = {};

function esc(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;")
        .replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}
function dirName(rel) { const p = rel.split("/"); p.pop(); return p.join("/"); }
function baseName(rel) { const p = rel.split("/"); return p[p.length - 1]; }
function rootOf(rel) { return rel.startsWith("KnowledgeBase/") ? "KnowledgeBase" : "ErrorNotebook"; }
function entryByRel(rel) {
    return state.index.knowledge.concat(state.index.errors).find((e) => e.relPath === rel) || null;
}
function knowledgeByTitle(title) {
    return state.index.knowledge.find((e) => e.title === title) || null;
}

function setStatus(text, error) {
    els.status.textContent = text;
    els.status.setAttribute("role", error ? "alert" : "status");
    clearTimeout(state.statusTimer);
    if (text) state.statusTimer = setTimeout(() => {
        els.status.textContent = "";
        els.status.setAttribute("role", "status");
    }, 3000);
}

// ---- data ------------------------------------------------------------------
async function loadData() {
    if (location.protocol === "http:" || location.protocol === "https:") {
        try {
            const res = await fetch("/api/kb/list");
            if (res.ok) {
                const data = await res.json();
                state.files = data.files || [];
                state.dirs = data.dirs || [];
                state.imagesSet = new Set(data.images || []);
                state.writable = true;
            }
        } catch (e) { /* fall back to bundle below */ }
    }
    if (!state.writable) {
        const bundle = DS.kbBundle || { files: [], images: {} };
        state.files = bundle.files || [];
        state.dirs = bundle.dirs || [];
        state.bundleImages = bundle.images || {};
    }
    state.index = DS.notebook.buildIndex(state.files);
    state.loaded = true;
}

async function ensureLoaded() {
    if (!state.loaded) await loadData();
}

function docs() {
    return state.index.knowledge.concat(state.index.errors)
        .map((e) => ({ title: e.title, body: e.body }));
}

function exists(fullPath) {
    return state.writable ? state.imagesSet.has(fullPath)
                          : Object.prototype.hasOwnProperty.call(state.bundleImages, fullPath);
}

function fixImages(container, baseDir) {
    for (const img of container.querySelectorAll("img")) {
        const full = img.getAttribute("src");
        if (state.writable) {
            if (state.imagesSet.has(full))
                img.src = "/api/kb/image?rel=" + encodeURIComponent(full);
        } else if (state.bundleImages[full]) {
            img.src = state.bundleImages[full];
        }
    }
}

// ---- tree ------------------------------------------------------------------
function buildTreeData() {
    const root = state.tab === "knowledge" ? "KnowledgeBase" : "ErrorNotebook";
    const entries = (state.tab === "knowledge" ? state.index.knowledge : state.index.errors)
        .filter((e) => !state.filter || e.title.toLowerCase().includes(state.filter.toLowerCase()));
    const folders = new Map();   // category path -> {children: Map, entries: []}
    const rootNode = { children: new Map(), entries: [] };
    function nodeFor(cat) {
        if (cat === "") return rootNode;
        if (folders.has(cat)) return folders.get(cat);
        const parts = cat.split("/");
        const name = parts.pop();
        const parent = nodeFor(parts.join("/"));
        const node = { children: new Map(), entries: [] };
        parent.children.set(name, node);
        folders.set(cat, node);
        return node;
    }
    for (const e of entries) nodeFor(e.category).entries.push(e);
    for (const d of state.dirs) {
        if (d.startsWith(root + "/")) nodeFor(d.slice(root.length + 1));
    }
    return { root, rootNode };
}

function prepareNode(div) {
    const selected = div.dataset.rel === state.selectedRel;
    div.setAttribute("role", "treeitem");
    div.setAttribute("aria-selected", selected ? "true" : "false");
    div.tabIndex = selected ? 0 : -1;
    div.classList.toggle("selected", selected);
    return div;
}

function rebuildTree() {
    const { root, rootNode } = buildTreeData();
    if (!state.selectedRel || rootOf(state.selectedRel) !== root) {
        state.selectedRel = root;
        state.selectedKind = "folder";
    }
    els.tree.innerHTML = "";
    const rootDiv = document.createElement("div");
    rootDiv.className = "kb-node folder";
    rootDiv.textContent = root;
    rootDiv.dataset.rel = root;
    rootDiv.dataset.kind = "folder";
    els.tree.appendChild(prepareNode(rootDiv));
    const kids = document.createElement("div");
    kids.className = "kb-children";
    kids.setAttribute("role", "group");
    els.tree.appendChild(kids);
    renderNode(rootNode, root, kids);
    syncCrudButtons();
}

function renderNode(node, path, container) {
    const names = [...node.children.keys()].sort();
    for (const name of names) {
        const childPath = path + "/" + name;
        const div = document.createElement("div");
        div.className = "kb-node folder";
        div.textContent = name;
        div.dataset.rel = childPath;
        div.dataset.kind = "folder";
        container.appendChild(prepareNode(div));
        const kids = document.createElement("div");
        kids.className = "kb-children";
        kids.setAttribute("role", "group");
        container.appendChild(kids);
        renderNode(node.children.get(name), childPath, kids);
    }
    for (const e of node.entries) {
        const div = document.createElement("div");
        div.className = "kb-node";
        div.textContent = e.title;
        div.dataset.rel = e.relPath;
        div.dataset.kind = "entry";
        div.title = e.relPath;
        container.appendChild(prepareNode(div));
    }
}

function selectNode(node, openEntry) {
    if (!node) return;
    if (openEntry && node.dataset.kind === "entry" && !guardDirty()) return;
    state.selectedRel = node.dataset.rel;
    state.selectedKind = node.dataset.kind;
    for (const n of els.tree.querySelectorAll(".kb-node")) {
        const selected = n === node;
        n.classList.toggle("selected", selected);
        n.setAttribute("aria-selected", selected ? "true" : "false");
        n.tabIndex = selected ? 0 : -1;
    }
    if (openEntry && node.dataset.kind === "entry") showEntry(node.dataset.rel);
    syncCrudButtons();
}

function selectedFolder() {
    if (state.selectedKind === "entry") return dirName(state.selectedRel);
    return state.selectedRel || (state.tab === "knowledge" ? "KnowledgeBase" : "ErrorNotebook");
}

function syncCrudButtons() {
    for (const id of ["kbNewItemBtn", "kbNewFolderBtn", "kbMoreBtn"]) {
        const button = document.getElementById(id);
        if (!button) continue;
        button.disabled = !state.writable;
        button.title = state.writable ? "" : "file:// 离线模式只读；编辑需服务模式";
    }
}

// ---- view / edit -----------------------------------------------------------
function guardDirty() {
    if (!state.dirty) return true;
    if (confirm("内容尚未保存。确定要放弃修改吗？")) {
        state.editing = false;
        state.dirty = false;
        return true;
    }
    return false;
}

function showEntry(rel) {
    const file = state.files.find((f) => f.relPath === rel);
    const entry = entryByRel(rel);
    if (!file || !entry) return;
    state.currentRel = rel;
    state.selectedRel = rel;
    state.selectedKind = "entry";
    state.editing = false;
    state.dirty = false;
    els.editor.style.display = "none";
    els.content.style.display = "";
    renderMeta(entry);
    renderToolbar(entry);
    const { body } = DS.notebook.frontMatter(file.text);
    const html = DS.markdown.toHtml(body, dirName(rel), exists);
    const open = html.indexOf(">", html.indexOf("<body")) + 1;
    const close = html.lastIndexOf("</body>");
    els.content.innerHTML = html.slice(open, close);
    fixImages(els.content, dirName(rel));
    for (const n of els.tree.querySelectorAll(".kb-node")) {
        const selected = n.dataset.rel === rel;
        n.classList.toggle("selected", selected);
        n.setAttribute("aria-selected", selected ? "true" : "false");
        n.tabIndex = selected ? 0 : -1;
    }
}

function renderMeta(entry) {
    const isError = entry.relPath.startsWith("ErrorNotebook/");
    let html = "";
    if (isError) {
        html += "<span>错误类型：" + esc(entry.errorType || "/") + "</span>";
        html += "<span>关联知识点：";
        if (entry.links.length === 0) html += "/";
        html += entry.links.map((l) => {
            const target = knowledgeByTitle(l);
            return target
                ? "<a href='#' data-link='" + esc(target.relPath) + "'>" + esc(l) + "</a>"
                : "<span class='dead' title='知识库中未找到该条目'>未关联：" + esc(l) + "</span>";
        }).join("，");
        html += "</span>";
        html += "<span>创建时间：" + esc(entry.created || "/") + "</span>";
    } else {
        html += "<span>分类：" + esc(entry.category || "(根目录)") + "</span>";
    }
    if (!state.writable)
        html += "<span class='read-only-note'>file:// 离线快照 · 只读（编辑需服务模式）</span>";
    els.meta.innerHTML = html;
    for (const a of els.meta.querySelectorAll("a[data-link]")) {
        a.addEventListener("click", (ev) => {
            ev.preventDefault();
            if (guardDirty()) showEntry(a.dataset.link);
        });
    }
}

function renderToolbar(entry) {
    const isError = entry.relPath.startsWith("ErrorNotebook/");
    els.toolbar.innerHTML = "";
    function btn(text, fn, disabled, title) {
        const b = document.createElement("button");
        b.className = "ghost";
        b.textContent = text;
        b.disabled = !!disabled;
        if (title) b.title = title;
        b.addEventListener("click", fn);
        els.toolbar.appendChild(b);
        return b;
    }
    const roTitle = "file:// 离线模式只读；请以服务模式打开（python web/serve.py）以编辑";
    if (!state.editing) {
        btn("编辑", () => startEdit(), !state.writable, state.writable ? "" : roTitle);
        if (isError) {
            btn("插入图片", () => insertImage(), !state.writable, state.writable ? "" : roTitle);
            btn("清理多余图片", () => cleanImages(), !state.writable, state.writable ? "" : roTitle);
            btn("浏览知识库", () => openKnowledgePicker(), !state.writable, state.writable ? "" : roTitle);
        }
    } else {
        btn("保存", (ev) => saveCurrent(ev.currentTarget));
        btn("取消编辑", () => { if (guardDirty()) showEntry(state.currentRel); });
        if (isError) btn("浏览知识库", () => openKnowledgePicker());
    }
}

function startEdit() {
    if (!state.writable || !state.currentRel) return;
    const file = state.files.find((f) => f.relPath === state.currentRel);
    if (!file) return;
    state.editing = true;
    state.dirty = false;
    els.editor.value = file.text;
    els.content.style.display = "none";
    els.editor.style.display = "block";
    els.editor.focus();
    renderToolbar(entryByRel(state.currentRel));
}

async function saveCurrent(button) {
    if (!state.currentRel) return;
    DS.ui.setBusy(button, true);
    setStatus("正在保存…");
    const text = els.editor.value;
    const ok = await kbPost("/api/kb/save", { relPath: state.currentRel, text });
    if (!ok) {
        DS.ui.setBusy(button, false);
        return;
    }
    state.dirty = false;
    await loadData();
    rebuildTree();
    showEntry(state.currentRel);
    DS.ui.setBusy(button, false);
    setStatus("已保存");
}

async function kbPost(path, payload) {
    try {
        const res = await fetch(path, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify(payload)
        });
        const body = await res.json().catch(() => null);
        if (!res.ok) {
            setStatus("操作失败：" + ((body && body.error) || ("HTTP " + res.status)), true);
            return null;
        }
        return body;
    } catch (e) {
        setStatus("无法连接本地服务（是否已停止？）", true);
        return null;
    }
}

// ---- CRUD via context menu --------------------------------------------------
function nextNumber(folderRel) {
    let max = 0;
    const prefix = folderRel + "/";
    for (const f of state.files) {
        if (!f.relPath.startsWith(prefix)) continue;
        const rest = f.relPath.slice(prefix.length);
        if (rest.includes("/")) continue;
        const m = /^(\d+)-/.exec(rest);
        if (m) max = Math.max(max, parseInt(m[1], 10));
    }
    return String(max + 1).padStart(2, "0");
}

function today() {
    const d = new Date();
    return d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0") + "-" +
           String(d.getDate()).padStart(2, "0");
}

async function createCategory(folderRel) {
    const name = prompt("新分类名称：");
    if (!name || !name.trim()) return;
    const ok = await kbPost("/api/kb/create-category", { relPath: folderRel + "/" + name.trim() });
    if (ok) { await loadData(); rebuildTree(); setStatus("已创建分类"); }
}

async function createItem(folderRel) {
    const title = prompt("新条目标题：");
    if (!title || !title.trim()) return;
    const rel = folderRel + "/" + nextNumber(folderRel) + "-" + title.trim() + ".md";
    const isError = folderRel.startsWith("ErrorNotebook");
    let text;
    if (isError) {
        const cats = folderRel.split("/").slice(1);
        text = DS.notebook.composeFrontMatter(cats.join(" / ") || "/", [], today(),
            "# " + title.trim() + "\n\n（在这里记录错误原因与修正）\n");
    } else {
        text = "# " + title.trim() + "\n\n";
    }
    const ok = await kbPost("/api/kb/create-item", { relPath: rel, text });
    if (ok) {
        await loadData(); rebuildTree(); showEntry(rel);
        setStatus("已创建条目");
        startEdit();
    }
}

async function renameNode(rel, kind) {
    const isFolder = kind === "folder";
    const oldName = isFolder ? baseName(rel) : baseName(rel).replace(/\.md$/, "");
    const name = prompt("新名称：", oldName);
    if (!name || !name.trim() || name.trim() === oldName) return;
    const parent = dirName(rel);
    const newRel = parent + "/" + name.trim() + (isFolder ? "" : ".md");
    const ok = await kbPost("/api/kb/rename", { oldRel: rel, newRel });
    if (ok) {
        if (state.selectedRel === rel) state.selectedRel = newRel;
        await loadData(); rebuildTree();
        if (!isFolder && state.currentRel === rel) showEntry(newRel);
        setStatus("已重命名");
    }
}

async function moveEntry(rel) {
    const root = rootOf(rel);
    const entry = entryByRel(rel);
    const cat = prompt("目标分类路径（相对 " + root + "，例如 Cpp/指针；留空移到根目录）：",
        entry ? entry.category : "");
    if (cat === null) return;
    const trimmed = cat.trim().replace(/^\/+|\/+$/g, "");
    const newRel = root + "/" + (trimmed ? trimmed + "/" : "") + baseName(rel);
    if (newRel === rel) return;
    const ok = await kbPost("/api/kb/move", { oldRel: rel, newRel });
    if (ok) {
        await loadData(); rebuildTree(); showEntry(newRel);
        setStatus("已移动（图片与错误类型已同步）");
    }
}

async function deleteNode(rel) {
    if (!confirm("确定删除 " + rel + " ？此操作不可恢复。")) return;
    const ok = await kbPost("/api/kb/delete", { relPath: rel });
    if (ok) {
        if (state.currentRel === rel || (state.currentRel || "").startsWith(rel + "/")) {
            state.currentRel = null;
            els.content.innerHTML = "<div class='muted kb-empty'>选择左侧条目开始阅读。</div>";
            els.meta.innerHTML = "";
            els.toolbar.innerHTML = "";
        }
        if (state.selectedRel === rel || state.selectedRel.startsWith(rel + "/")) {
            state.selectedRel = rootOf(rel);
            state.selectedKind = "folder";
        }
        await loadData(); rebuildTree();
        setStatus("已删除");
    }
}

let ctxMenu = null;
function showCtxMenu(x, y, rel, kind) {
    hideCtxMenu();
    if (!state.writable) { setStatus("file:// 离线模式只读；编辑需服务模式"); return; }
    ctxMenu = document.createElement("div");
    ctxMenu.className = "kb-context-menu";
    ctxMenu.setAttribute("role", "menu");
    ctxMenu.setAttribute("aria-label", "知识手册条目操作");
    const items = [];
    if (kind === "folder") {
        items.push(["新建分类", () => createCategory(rel)]);
        items.push(["新建条目", () => createItem(rel)]);
        if (rel !== "KnowledgeBase" && rel !== "ErrorNotebook") {
            items.push(["重命名", () => renameNode(rel, kind)]);
            items.push(["删除", () => deleteNode(rel)]);
        }
    } else {
        items.push(["编辑", () => { showEntry(rel); startEdit(); }]);
        items.push(["重命名", () => renameNode(rel, kind)]);
        items.push(["移动…", () => moveEntry(rel)]);
        items.push(["删除", () => deleteNode(rel)]);
    }
    for (const [label, fn] of items) {
        const b = document.createElement("button");
        b.type = "button";
        b.textContent = label;
        b.setAttribute("role", "menuitem");
        b.addEventListener("click", () => { hideCtxMenu(); fn(); });
        ctxMenu.appendChild(b);
    }
    ctxMenu.addEventListener("keydown", (e) => {
        const buttons = [...ctxMenu.querySelectorAll("button")];
        const index = buttons.indexOf(document.activeElement);
        if (e.key === "Escape") {
            e.preventDefault();
            e.stopPropagation();
            hideCtxMenu(true);
            return;
        }
        let next = null;
        if (e.key === "ArrowDown") next = (index + 1) % buttons.length;
        else if (e.key === "ArrowUp") next = (index + buttons.length - 1) % buttons.length;
        else if (e.key === "Home") next = 0;
        else if (e.key === "End") next = buttons.length - 1;
        if (next === null) return;
        e.preventDefault();
        buttons[next].focus();
    });
    document.body.appendChild(ctxMenu);
    const rect = ctxMenu.getBoundingClientRect();
    ctxMenu.style.left = Math.max(8, Math.min(x, innerWidth - rect.width - 8)) + "px";
    ctxMenu.style.top = Math.max(8, Math.min(y, innerHeight - rect.height - 8)) + "px";
    const first = ctxMenu.querySelector("button");
    if (first) first.focus();
}
function hideCtxMenu(restoreFocus) {
    if (!ctxMenu) return;
    ctxMenu.remove();
    ctxMenu = null;
    if (restoreFocus) {
        const node = els.tree.querySelector(".kb-node.selected");
        (node || document.getElementById("kbMoreBtn")).focus();
    }
}

// ---- images ----------------------------------------------------------------
function insertImage() {
    if (!state.writable || !state.currentRel) return;
    const input = document.createElement("input");
    input.type = "file";
    input.accept = ".png,.jpg,.jpeg,.bmp,.gif";
    input.addEventListener("change", () => {
        const file = input.files && input.files[0];
        if (!file) return;
        const reader = new FileReader();
        reader.onload = async () => {
            const b64 = String(reader.result).split(",")[1] || "";
            const folder = dirName(state.currentRel);
            const ok = await kbPost("/api/kb/insert-image",
                { relPath: folder, name: file.name, dataBase64: b64 });
            if (!ok) return;
            await loadData();
            if (!state.editing) startEdit();
            const md = "\n![" + file.name + "](" + file.name + ")\n";
            const pos = els.editor.selectionStart || els.editor.value.length;
            els.editor.value = els.editor.value.slice(0, pos) + md + els.editor.value.slice(pos);
            state.dirty = true;
            setStatus("图片已上传，已插入引用，请保存条目");
        };
        reader.readAsDataURL(file);
    });
    input.click();
}

async function cleanImages() {
    if (!state.writable || !state.currentRel) return;
    const folder = dirName(state.currentRel);
    const dry = await kbPost("/api/kb/clean-images", { relPath: folder, dryRun: true });
    if (!dry) return;
    if (!dry.unreferenced || dry.unreferenced.length === 0) { setStatus("没有多余图片"); return; }
    if (!confirm("将删除 " + dry.unreferenced.length + " 张未被引用的图片：\n" +
        dry.unreferenced.join("\n") + "\n确定清理？")) return;
    const ok = await kbPost("/api/kb/clean-images", { relPath: folder, dryRun: false });
    if (ok) { await loadData(); setStatus("已清理 " + ok.removed.length + " 张图片"); }
}

// ---- knowledge picker (📋 浏览知识库) ---------------------------------------
function openKnowledgePicker() {
    const entry = entryByRel(state.currentRel);
    if (!entry || !entry.relPath.startsWith("ErrorNotebook/")) return;
    const overlay = document.createElement("div");
    overlay.className = "overlay";
    overlay.setAttribute("aria-hidden", "true");
    const box = document.createElement("div");
    box.className = "dialog";
    box.setAttribute("role", "dialog");
    box.setAttribute("aria-modal", "true");
    box.setAttribute("aria-labelledby", "knowledgePickerTitle");
    box.innerHTML = "<div class='dialog-head'><h3 id='knowledgePickerTitle'>选择关联知识点</h3></div>";
    const body = document.createElement("div");
    body.className = "dialog-body";
    const checks = [];
    for (const k of state.index.knowledge) {
        const label = document.createElement("label");
        label.className = "kb-picker-option";
        const chk = document.createElement("input");
        chk.type = "checkbox";
        chk.checked = entry.links.includes(k.title);
        chk.dataset.title = k.title;
        label.appendChild(chk);
        label.appendChild(document.createTextNode(" " + k.title +
            (k.category ? "（" + k.category + "）" : "")));
        body.appendChild(label);
        checks.push(chk);
    }
    const foot = document.createElement("div");
    foot.className = "dialog-foot";
    const cancel = document.createElement("button");
    cancel.className = "ghost"; cancel.textContent = "取消";
    const okBtn = document.createElement("button");
    okBtn.textContent = "确定";
    foot.appendChild(cancel); foot.appendChild(okBtn);
    box.appendChild(body); box.appendChild(foot);
    overlay.appendChild(box);
    document.body.appendChild(overlay);
    DS.ui.openDialog(overlay, { removeOnClose: true,
        initialFocus: checks.length ? checks[0] : okBtn });
    cancel.addEventListener("click", () => DS.ui.closeDialog(overlay));
    okBtn.addEventListener("click", async () => {
        const links = checks.filter((c) => c.checked).map((c) => c.dataset.title);
        DS.ui.closeDialog(overlay);
        const file = state.files.find((f) => f.relPath === state.currentRel);
        if (!file) return;
        const { fields, body } = DS.notebook.frontMatter(file.text);
        const text = DS.notebook.composeFrontMatter(
            fields["错误类型"] || entry.errorType || "/", links,
            fields["创建时间"] || today(), body);
        if (state.editing) {
            els.editor.value = text;
            state.dirty = true;
            setStatus("已更新关联知识点，请保存");
        } else {
            const ok = await kbPost("/api/kb/save", { relPath: state.currentRel, text });
            if (ok) { await loadData(); rebuildTree(); showEntry(state.currentRel); setStatus("已更新关联知识点"); }
        }
    });
}

// ---- search dialog ----------------------------------------------------------
function openSearch() {
    els.searchInput.value = "";
    els.searchResults.innerHTML = "<div class='muted empty-results'>输入关键词开始搜索</div>";
    DS.ui.openDialog(els.searchOverlay, { initialFocus: els.searchInput });
}

function renderSearch() {
    const hits = DS.notebook.search(state.index, els.searchKbChk.checked, els.searchInput.value, 40);
    els.searchResults.innerHTML = "";
    if (hits.length === 0) {
        els.searchResults.innerHTML = "<div class='muted empty-results'>无匹配条目，请尝试其它关键词</div>";
        return;
    }
    for (const h of hits) {
        const div = document.createElement("button");
        div.type = "button";
        div.className = "search-hit";
        div.innerHTML = "<div class='t'>" + esc(h.entry.title) + "</div>" +
            "<div class='s'>score " + h.score + " · " + esc(h.entry.category || "(根目录)") +
            " · " + esc(h.entry.relPath) + "</div>";
        div.addEventListener("click", () => {
            DS.ui.closeDialog(els.searchOverlay);
            openEntry(h.entry.relPath);
        });
        els.searchResults.appendChild(div);
    }
}

// ---- stats (📊 统计推荐) -----------------------------------------------------
function showStats() {
    const counts = new Map();
    for (const e of state.index.errors) {
        for (const link of e.links) {
            if (knowledgeByTitle(link)) counts.set(link, (counts.get(link) || 0) + 1);
        }
    }
    const sorted = [...counts.entries()].sort((a, b) => b[1] - a[1]).slice(0, 3);
    const overlay = document.createElement("div");
    overlay.className = "overlay";
    overlay.setAttribute("aria-hidden", "true");
    const box = document.createElement("div");
    box.className = "dialog dialog-small";
    box.setAttribute("role", "dialog");
    box.setAttribute("aria-modal", "true");
    box.setAttribute("aria-labelledby", "kbStatsTitle");
    let html = "<div class='dialog-head'><h3 id='kbStatsTitle'>高频出错知识点</h3></div><div class='dialog-body kb-stats'>";
    if (sorted.length === 0) html += "<div class='muted empty-results'>暂无统计数据</div>";
    box.innerHTML = html + "</div><div class='dialog-foot'><button class='ghost' data-x>关闭</button></div>";
    const body = box.querySelector(".dialog-body");
    for (const [title, count] of sorted) {
        const k = knowledgeByTitle(title);
        const div = document.createElement("button");
        div.type = "button";
        div.className = "search-hit";
        div.innerHTML = "<span class='t'>" + esc(title) + "</span>（" + count + "次） — " +
            esc(k && k.category ? k.category : "(根目录)");
        div.addEventListener("click", () => { DS.ui.closeDialog(overlay); openEntry(k.relPath); });
        body.appendChild(div);
    }
    box.querySelector("[data-x]").addEventListener("click", () => DS.ui.closeDialog(overlay));
    overlay.addEventListener("click", (e) => { if (e.target === overlay) DS.ui.closeDialog(overlay); });
    overlay.appendChild(box);
    document.body.appendChild(overlay);
    DS.ui.openDialog(overlay, { removeOnClose: true, initialFocus: "[data-x]" });
}

// ---- capture (收录本次错误) --------------------------------------------------
function captureText(cap) {
    const stamp = (() => {
        const d = new Date();
        const p = (n) => String(n).padStart(2, "0");
        return "" + d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + "-" +
               p(d.getHours()) + p(d.getMinutes()) + p(d.getSeconds());
    })();
    const folder = "ErrorNotebook/" + (cap.language === "python" ? "Python" : "Cpp");
    const rel = folder + "/自动收录-" + stamp + ".md";
    let body = "# 自动收录：" + cap.diagnostic.slice(0, 40) + "\n\n";
    body += "## 诊断\n\n";
    body += "- 语言：" + cap.language + "\n";
    if (cap.line > 0) body += "- 位置：第 " + cap.line + " 行\n";
    if (cap.dsKinds && cap.dsKinds.length > 0)
        body += "- 涉及结构：" + cap.dsKinds.join(", ") + "\n";
    body += "\n```\n" + cap.diagnostic + "\n```\n\n";
    if (cap.stepSummary) body += "## 出错前的执行\n\n" + cap.stepSummary + "\n\n";
    const fence = cap.language === "python" ? "python" : "cpp";
    body += "## 代码\n\n```" + fence + "\n" + cap.snippet + "\n```\n\n";
    body += "## 我的分析\n\n（在这里写下原因与修正）\n";
    const type = cap.language === "python" ? "Python / 自动收录" : "Cpp / 自动收录";
    const text = DS.notebook.composeFrontMatter(type, cap.relatedTitles || [], today(), body);
    return { rel, text };
}

function capture(cap) {
    ensureLoaded().then(() => {
        const { rel, text } = captureText(cap);
        state.capture = { rel, text };
        els.captureText.value = text;
        els.captureHint.textContent = state.writable
            ? "将写入 knowledgebook/" + rel
            : "file:// 离线模式无法写盘：保存将下载 .md 文件，请手动放入 knowledgebook/" + dirName(rel) + "/";
        DS.ui.openDialog(els.captureOverlay, { initialFocus: els.captureText });
    });
}

async function saveCapture() {
    if (!state.capture) return;
    const button = document.getElementById("captureSaveBtn");
    DS.ui.setBusy(button, true);
    const text = els.captureText.value;
    const { rel } = state.capture;
    if (state.writable) {
        const ok = await kbPost("/api/kb/create-item", { relPath: rel, text });
        if (!ok) {
            DS.ui.setBusy(button, false);
            return;
        }
        DS.ui.closeDialog(els.captureOverlay);
        state.capture = null;
        await loadData();
        state.tab = "errors";
        syncTabs();
        rebuildTree();
        openOverlay();
        showEntry(rel);
        startEdit();
        DS.ui.setBusy(button, false);
        setStatus("已收录到错题本");
    } else {
        const blob = new Blob([text], { type: "text/markdown;charset=utf-8" });
        const a = document.createElement("a");
        a.href = URL.createObjectURL(blob);
        a.download = baseName(rel);
        a.click();
        URL.revokeObjectURL(a.href);
        DS.ui.closeDialog(els.captureOverlay);
        state.capture = null;
        DS.ui.setBusy(button, false);
        setStatus("已下载错题 Markdown");
    }
}

// ---- open / close -----------------------------------------------------------
function syncTabs() {
    for (const t of els.tabs.querySelectorAll(".tab")) {
        const active = t.dataset.kbtab === state.tab;
        t.classList.toggle("active", active);
        t.setAttribute("aria-selected", active ? "true" : "false");
        t.tabIndex = active ? 0 : -1;
    }
}

function requestClose() {
    if (guardDirty()) DS.ui.closeDialog(els.overlay);
}

function openOverlay() {
    DS.ui.openDialog(els.overlay, { initialFocus: "#kbFilter", requestClose });
}

async function open() {
    await ensureLoaded();
    syncTabs();
    rebuildTree();
    openOverlay();
    if (state.currentRel && entryByRel(state.currentRel)) showEntry(state.currentRel);
}

async function openEntry(rel) {
    await ensureLoaded();
    state.tab = rel.startsWith("KnowledgeBase/") ? "knowledge" : "errors";
    syncTabs();
    rebuildTree();
    openOverlay();
    showEntry(rel);
}

function matchEntries(diagnostic, dsKinds) {
    const tokens = DS.notebook.notebookTokens(diagnostic);
    for (const k of dsKinds || []) tokens.push(...DS.notebook.notebookTokens(k));
    const uniq = [...new Set(tokens)];
    return DS.notebook.matchErrors(state.index, uniq, 3)
        .map((m) => ({ title: m.entry.title, relPath: m.entry.relPath }));
}

function init() {
    els.overlay = document.getElementById("kbOverlay");
    els.tabs = document.getElementById("kbTabs");
    els.filter = document.getElementById("kbFilter");
    els.tree = document.getElementById("kbTree");
    els.meta = document.getElementById("kbMeta");
    els.toolbar = document.getElementById("kbViewToolbar");
    els.content = document.getElementById("kbContent");
    els.editor = document.getElementById("kbEditor");
    els.status = document.getElementById("kbStatus");
    els.searchOverlay = document.getElementById("searchOverlay");
    els.searchInput = document.getElementById("searchInput");
    els.searchKbChk = document.getElementById("searchKbChk");
    els.searchResults = document.getElementById("searchResults");
    els.captureOverlay = document.getElementById("captureOverlay");
    els.captureText = document.getElementById("captureText");
    els.captureHint = document.getElementById("captureHint");

    for (const t of els.tabs.querySelectorAll(".tab")) {
        t.addEventListener("click", () => {
            if (!guardDirty()) return;
            state.tab = t.dataset.kbtab;
            state.currentRel = null;
            state.selectedRel = state.tab === "knowledge" ? "KnowledgeBase" : "ErrorNotebook";
            state.selectedKind = "folder";
            els.content.innerHTML = "<div class='muted kb-empty'>选择左侧条目开始阅读，或新建条目。</div>";
            els.meta.innerHTML = "";
            els.toolbar.innerHTML = "";
            syncTabs();
            rebuildTree();
        });
    }
    els.tabs.addEventListener("keydown", (e) => {
        const tabs = [...els.tabs.querySelectorAll(".tab")];
        const index = tabs.indexOf(document.activeElement);
        if (index < 0) return;
        let next = null;
        if (e.key === "ArrowRight") next = (index + 1) % tabs.length;
        else if (e.key === "ArrowLeft") next = (index + tabs.length - 1) % tabs.length;
        else if (e.key === "Home") next = 0;
        else if (e.key === "End") next = tabs.length - 1;
        if (next === null) return;
        e.preventDefault();
        e.stopPropagation();
        tabs[next].focus();
        tabs[next].click();
    });
    els.filter.addEventListener("input", () => { state.filter = els.filter.value; rebuildTree(); });
    els.tree.addEventListener("click", (e) => {
        const node = e.target.closest(".kb-node");
        if (node) selectNode(node, true);
    });
    els.tree.addEventListener("keydown", (e) => {
        const node = e.target.closest(".kb-node");
        if (!node) return;
        const nodes = [...els.tree.querySelectorAll(".kb-node")];
        const index = nodes.indexOf(node);
        let next = null;
        if (e.key === "ArrowDown") next = Math.min(index + 1, nodes.length - 1);
        else if (e.key === "ArrowUp") next = Math.max(index - 1, 0);
        else if (e.key === "Home") next = 0;
        else if (e.key === "End") next = nodes.length - 1;
        if (next !== null) {
            e.preventDefault();
            e.stopPropagation();
            nodes[next].focus();
            return;
        }
        if (e.key === "Enter" || e.key === " ") {
            e.preventDefault();
            e.stopPropagation();
            selectNode(node, true);
        } else if (e.key === "F10" && e.shiftKey || e.key === "ContextMenu") {
            e.preventDefault();
            e.stopPropagation();
            selectNode(node, false);
            const rect = node.getBoundingClientRect();
            showCtxMenu(rect.left, rect.bottom, node.dataset.rel, node.dataset.kind);
        }
    });
    els.tree.addEventListener("contextmenu", (e) => {
        const node = e.target.closest(".kb-node");
        if (!node) return;
        e.preventDefault();
        selectNode(node, false);
        showCtxMenu(e.clientX, e.clientY, node.dataset.rel, node.dataset.kind);
    });
    document.addEventListener("click", (e) => {
        if (ctxMenu && !ctxMenu.contains(e.target)) hideCtxMenu();
    });
    els.editor.addEventListener("input", () => { state.dirty = true; });
    document.getElementById("kbSearchBtn").addEventListener("click", openSearch);
    document.getElementById("kbStatsBtn").addEventListener("click", showStats);
    els.searchInput.addEventListener("input", renderSearch);
    els.searchKbChk.addEventListener("change", renderSearch);
    document.getElementById("captureSaveBtn").addEventListener("click", saveCapture);

    document.getElementById("kbNewItemBtn").addEventListener("click", () => createItem(selectedFolder()));
    document.getElementById("kbNewFolderBtn").addEventListener("click", () => createCategory(selectedFolder()));
    document.getElementById("kbMoreBtn").addEventListener("click", (e) => {
        e.stopPropagation();
        const rect = e.currentTarget.getBoundingClientRect();
        showCtxMenu(rect.left, rect.bottom, state.selectedRel, state.selectedKind);
    });
    els.searchOverlay.addEventListener("keydown", (e) => {
        const hits = [...els.searchResults.querySelectorAll(".search-hit")];
        if (!hits.length) return;
        const index = hits.indexOf(document.activeElement);
        if (e.key === "ArrowDown" && (document.activeElement === els.searchInput || index >= 0)) {
            e.preventDefault();
            hits[Math.min(index + 1, hits.length - 1)].focus();
        } else if (e.key === "ArrowUp" && index >= 0) {
            e.preventDefault();
            if (index === 0) els.searchInput.focus();
            else hits[index - 1].focus();
        } else if (e.key === "Enter" && document.activeElement === els.searchInput) {
            e.preventDefault();
            hits[0].click();
        }
    });
    for (const btn of els.overlay.querySelectorAll("[data-close='kbOverlay']"))
        btn.addEventListener("click", requestClose);
    els.overlay.addEventListener("click", (e) => {
        if (e.target === els.overlay) requestClose();
    });
    for (const btn of els.searchOverlay.querySelectorAll("[data-close]"))
        btn.addEventListener("click", () => DS.ui.closeDialog(els.searchOverlay));
    els.searchOverlay.addEventListener("click", (e) => {
        if (e.target === els.searchOverlay) DS.ui.closeDialog(els.searchOverlay);
    });
    for (const btn of els.captureOverlay.querySelectorAll("[data-close]"))
        btn.addEventListener("click", () => DS.ui.closeDialog(els.captureOverlay));
    els.captureOverlay.addEventListener("click", (e) => {
        if (e.target === els.captureOverlay) DS.ui.closeDialog(els.captureOverlay);
    });
}

global.DS.kb = { init, open, openEntry, ensureLoaded, docs, matchEntries, capture, guardDirty };
})(typeof globalThis !== "undefined" ? globalThis : this);