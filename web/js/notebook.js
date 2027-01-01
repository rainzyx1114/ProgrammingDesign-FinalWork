// Notebook index ported from knowledgebook/notebook_index.cpp (the pure parts:
// front matter, links, tokens, search, matchErrors, entry shape). No filesystem
// watcher here: the browser re-pulls from /api/kb, file:// uses the KB bundle.
//
// buildIndex takes [{relPath, text}] with text already CRLF-normalized — the
// C++ reader uses QIODevice::Text, the server/bundle normalize on read.
(function (global) {
"use strict";

const QSPACE = /[\t-\r \u0085\u00a0\u1680\u2000-\u200a\u2028\u2029\u202f\u205f\u3000]/;
function qTrim(s) {
    let a = 0, b = s.length;
    while (a < b && QSPACE.test(s[a])) ++a;
    while (b > a && QSPACE.test(s[b - 1])) --b;
    return s.slice(a, b);
}
// QRegularExpression UCP is OFF: \s = ASCII HT LF VT FF CR space (no NBSP).
const RE_SPACE = "[\\t\\n\\v\\f\\r ]";

function splitLinks(raw) {
    const out = [];
    for (const p of raw.split(/[,，]/)) {
        const t = qTrim(p);
        if (t !== "" && t !== "/") out.push(t);
    }
    return out;
}

function notebookTokens(text) {
    const lower = text.toLowerCase();
    const out = [];
    const wordRe = /[a-z_][a-z0-9_]+/g;
    let m;
    while ((m = wordRe.exec(lower)) !== null) out.push(m[0]);
    // CJK bigrams over UTF-16 code units, exactly like the QString loop.
    for (let i = 0; i + 1 < lower.length; ++i) {
        const a = lower.charCodeAt(i), b = lower.charCodeAt(i + 1);
        if (a >= 0x4E00 && a <= 0x9FFF && b >= 0x4E00 && b <= 0x9FFF)
            out.push(lower.slice(i, i + 2));
    }
    return [...new Set(out)];
}

const FM_LINE = new RegExp("^(错误类型|关联知识点|创建时间)" + RE_SPACE + "*[:：]" + RE_SPACE + "*([^\\n]*)$");

function frontMatter(text) {
    const normalized = text.replace(/\r\n/g, "\n");
    const fields = {};
    let body = normalized;
    if (!normalized.startsWith("---\n")) return { fields, body };
    const end = normalized.indexOf("\n---\n", 4);
    if (end < 0) return { fields, body };
    let rest = normalized.slice(end + 5);
    if (rest.startsWith("\n")) rest = rest.slice(1);
    body = rest;
    for (const l of normalized.slice(4, end).split("\n")) {
        const m = FM_LINE.exec(qTrim(l));
        if (m) fields[m[1]] = qTrim(m[2]);
    }
    return { fields, body };
}

function composeFrontMatter(errorType, links, created, body) {
    return "---\n" +
        "错误类型：" + (errorType === "" ? "/" : errorType) + "\n" +
        "关联知识点：" + (links.length === 0 ? "/" : links.join(", ")) + "\n" +
        "创建时间：" + created + "\n" +
        "---\n\n" + body;
}

function baseName(relPath) {
    const parts = relPath.split("/");
    return parts[parts.length - 1];
}
function dirName(relPath) {
    const parts = relPath.split("/");
    parts.pop();
    return parts.join("/");
}

// files: [{relPath, text}] — relPath relative to the notebook root, which must
// contain KnowledgeBase/ and ErrorNotebook/ prefixes.
function buildIndex(files) {
    const knowledge = [], errors = [];
    for (const f of files) {
        const root = f.relPath.startsWith("KnowledgeBase/") ? "KnowledgeBase" : "ErrorNotebook";
        const title = baseName(f.relPath).replace(/\.[^.]*$/, "");
        let category = dirName(f.relPath).slice(root.length);
        if (category.startsWith("/")) category = category.slice(1);
        if (category === "" || category === ".") category = "";
        const { fields, body } = frontMatter(f.text);
        const e = {
            relPath: f.relPath,
            title,
            category,
            errorType: fields["错误类型"] || "",
            links: splitLinks(fields["关联知识点"] || ""),
            created: fields["创建时间"] || "",
            body
        };
        (root === "KnowledgeBase" ? knowledge : errors).push(e);
    }
    const byPath = (a, b) => (a.relPath < b.relPath ? -1 : a.relPath > b.relPath ? 1 : 0);
    knowledge.sort(byPath);
    errors.sort(byPath);
    return { knowledge, errors };
}

function containsCI(haystack, needle) {
    return haystack.toLowerCase().includes(needle.toLowerCase());
}

function search(index, knowledgeBase, text, limit = 40) {
    const needle = qTrim(text);
    if (needle === "") return [];
    const list = knowledgeBase ? index.knowledge : index.errors;
    const out = [];
    for (const e of list) {
        let score = 0;
        if (containsCI(e.title, needle)) score += 3;
        if (containsCI(e.category, needle)) score += 1;
        if (containsCI(e.body, needle)) score += 1;
        if (score > 0) out.push({ entry: e, score });
    }
    out.sort((a, b) => b.score - a.score);  // V8 sort is stable
    return out.slice(0, Math.max(0, limit));
}

function countOverlap(a, b) {
    let n = 0;
    for (const t of a) if (b.includes(t)) ++n;
    return n;
}

function matchErrors(index, tokens, limit = 3) {
    if (tokens.length === 0) return [];
    const out = [];
    for (const e of index.errors) {
        const score = 3 * countOverlap(tokens, notebookTokens(e.errorType)) +
                      2 * countOverlap(tokens, notebookTokens(e.title)) +
                      1 * countOverlap(tokens, notebookTokens(e.body));
        if (score > 0) out.push({ entry: e, score });
    }
    out.sort((a, b) => b.score - a.score);
    return out.slice(0, Math.max(0, limit));
}

global.DS = global.DS || {};
global.DS.notebook = {
    qTrim, splitLinks, notebookTokens, frontMatter, composeFrontMatter,
    buildIndex, search, matchErrors
};
})(typeof globalThis !== "undefined" ? globalThis : this);