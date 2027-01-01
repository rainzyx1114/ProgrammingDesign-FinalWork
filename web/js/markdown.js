// Markdown renderer ported from knowledgebook/markdownparser.cpp. Classic
// script on the DS namespace; Node loads it via vm for parity_full.
//
// `exists(fullPath)` is injected: the browser checks the KB bundle / server,
// the parity harness checks the fixture dir. Everything else is a literal port,
// including the sanitization rules and the exact inline styles.
(function (global) {
"use strict";

// QChar::isSpace: ASCII \t..\r and space, NEL, NBSP, Unicode Zs/Zl/Zp.
const QSPACE = /[\t-\r \u0085\u00a0\u1680\u2000-\u200a\u2028\u2029\u202f\u205f\u3000]/;
function qTrim(s) {
    let a = 0, b = s.length;
    while (a < b && QSPACE.test(s[a])) ++a;
    while (b > a && QSPACE.test(s[b - 1])) --b;
    return s.slice(a, b);
}

function escapeText(text) {
    return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}
function escapeAttrQuotes(text) {
    return text.replace(/'/g, "&#39;").replace(/"/g, "&quot;");
}
// QString::toHtmlEscaped escapes & < > " but NOT the single quote.
function htmlEscaped(text) {
    return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
               .replace(/"/g, "&quot;");
}

function safeUrl(url) {
    let cleaned = "";
    for (const ch of url) {
        const cp = ch.codePointAt(0);
        if (cp < 0x20 || cp === 0x7F) continue;
        cleaned += ch;
    }
    const s = qTrim(cleaned).toLowerCase();
    const colon = s.indexOf(":");
    if (colon < 0) return true;
    const slash = s.indexOf("/");
    const question = s.indexOf("?");
    const hash = s.indexOf("#");
    if ((slash >= 0 && slash < colon) || (question >= 0 && question < colon) ||
        (hash >= 0 && hash < colon))
        return true;
    const scheme = s.slice(0, colon);
    if (scheme.length === 1 && /[a-z]/.test(scheme)) return true;
    return scheme === "http" || scheme === "https" || scheme === "mailto" ||
           scheme === "file" || scheme === "ftp";
}

// QFileInfo::fileName: last segment, both separators (Windows QDir semantics).
function fileName(path) {
    const parts = path.split(/[\\/]/);
    return parts[parts.length - 1];
}

function processInline(text, baseDir, exists) {
    let processed = escapeText(text);

    // 图片
    let imageProcessed = "";
    let lastPos = 0;
    const imageRe = /!\[([^\]]*)\]\(([^)]+)\)/g;
    let m;
    while ((m = imageRe.exec(processed)) !== null) {
        imageProcessed += processed.slice(lastPos, m.index);
        const alt = m[1];
        const imgPath = m[2];
        const name = fileName(imgPath);
        const fullPath = baseDir + "/" + name;
        if (exists(fullPath)) {
            imageProcessed += "<img src='" + escapeAttrQuotes(fullPath) + "' alt='" +
                              escapeAttrQuotes(alt) + "' style='max-width:100%;'>";
        } else {
            imageProcessed += "<span style='color:red;'>[图片未找到: " + escapeText(name) + "]</span>";
        }
        lastPos = m.index + m[0].length;
    }
    imageProcessed += processed.slice(lastPos);
    processed = imageProcessed;

    // 行内代码
    processed = processed.replace(/`([^`]+)`/g,
        (_m, g1) => "<code style='background-color:#F0F0F0; padding:0 2px; border-radius:2px; font-family:monospace;'>" + g1 + "</code>");
    // 粗体 / 斜体 / 删除线 — PCRE2 `.` excludes only \n, so use [^\n].
    processed = processed.replace(/\*\*([^\n]+?)\*\*/g, "<b>$1</b>");
    processed = processed.replace(/\*([^\n]+?)\*/g, "<i>$1</i>");
    processed = processed.replace(/~~([^\n]+?)~~/g, "<s>$1</s>");

    // 超链接
    let linked = "";
    let linkPos = 0;
    const linkRe = /\[([^\]]*)\]\(([^)]+)\)/g;
    while ((m = linkRe.exec(processed)) !== null) {
        linked += processed.slice(linkPos, m.index);
        const label = m[1];
        const url = qTrim(m[2]);
        if (safeUrl(url))
            linked += "<a href='" + escapeAttrQuotes(url) + "'>" + label + "</a>";
        else
            linked += label + " (" + url + ")";
        linkPos = m.index + m[0].length;
    }
    linked += processed.slice(linkPos);
    return linked;
}

function toHtml(markdown, baseDir, exists) {
    exists = exists || (() => false);
    let html = "<html><body style='font-size:14px; line-height:0.8; padding-left:8px;'>";

    const lines = markdown.split("\n");
    let inCodeBlock = false;
    let codeBlockContent = "";
    let inUnorderedList = false;
    let inOrderedList = false;
    let inTable = false;

    for (let i = 0; i < lines.length; i++) {
        const line = lines[i];
        const trimmed = qTrim(line);

        // 代码块
        if (trimmed.startsWith("```")) {
            if (inUnorderedList) { html += "</ul>"; inUnorderedList = false; }
            if (inOrderedList) { html += "</ol>"; inOrderedList = false; }
            if (inTable) { html += "</table>"; inTable = false; }
            if (!inCodeBlock) {
                inCodeBlock = true;
                codeBlockContent = "";
            } else {
                inCodeBlock = false;
                html += "<pre style='background-color:#F0F0F0; padding:4px 8px; margin:0; border-radius:4px; font-family:monospace;'>"
                        + htmlEscaped(codeBlockContent) + "</pre>";
            }
            continue;
        }
        if (inCodeBlock) {
            if (codeBlockContent !== "") codeBlockContent += "\n";
            codeBlockContent += line;
            continue;
        }

        const isTableRow = trimmed.startsWith("|") && trimmed.endsWith("|");
        if (inTable && !isTableRow) { html += "</table>"; inTable = false; }

        // 水平线
        if (trimmed === "---" || trimmed === "***" || trimmed === "___") {
            if (inUnorderedList) { html += "</ul>"; inUnorderedList = false; }
            if (inOrderedList) { html += "</ol>"; inOrderedList = false; }
            html += "<hr style='border:0; border-top:1px solid #CCC; margin:0;'>";
            continue;
        }

        // 表格
        if (isTableRow) {
            if (inUnorderedList) { html += "</ul>"; inUnorderedList = false; }
            if (inOrderedList) { html += "</ol>"; inOrderedList = false; }
            if (!inTable) {
                html += "<table style='border-collapse:collapse; margin:4px 0;'>";
                inTable = true;
            }
            const cells = trimmed.split("|");
            if (cells.length > 1 && qTrim(cells[0]) === "") cells.shift();
            if (cells.length > 1 && qTrim(cells[cells.length - 1]) === "") cells.pop();

            let isHeaderRow = false;
            if (i + 1 < lines.length) {
                const nextTrimmed = qTrim(lines[i + 1]);
                if (nextTrimmed.startsWith("|") && nextTrimmed.includes("---"))
                    isHeaderRow = true;
            }

            const rowTag = isHeaderRow ? "th" : "td";
            const style = isHeaderRow
                ? "style='background-color:#E0E0E0; font-weight:bold; padding:4px 8px; border:1px solid #CCC;'"
                : "style='padding:4px 8px; border:1px solid #CCC;'";
            html += "<tr>";
            for (const cell of cells) {
                html += "<" + rowTag + " " + style + ">" + processInline(qTrim(cell), baseDir, exists)
                        + "</" + rowTag + ">";
            }
            html += "</tr>";
            if (isHeaderRow) i++;
            continue;
        }

        // 无序列表
        if (trimmed.startsWith("- ") || trimmed.startsWith("* ")) {
            if (!inUnorderedList) {
                html += "<ul style='list-style-type:disc; list-style-position:inside; padding-left:0; margin-left:0;'>";
                inUnorderedList = true;
            }
            if (inOrderedList) { html += "</ol>"; inOrderedList = false; }
            html += "<li>" + processInline(trimmed.slice(2), baseDir, exists) + "</li>";
            continue;
        } else if (inUnorderedList) {
            html += "</ul>";
            inUnorderedList = false;
        }

        // 有序列表 — QRegularExpression UCP is OFF: \d = [0-9], \s = ASCII space
        // (NBSP/fullwidth digits do NOT match, verified); PCRE2 `.` excludes only \n.
        const orderedMatch = /^(\d+)\.[\t\n\v\f\r ]+([^\n]+)/.exec(trimmed);
        if (orderedMatch) {
            if (!inOrderedList) {
                html += "<ol style='list-style-position:inside; padding-left:0; margin-left:0;'>";
                inOrderedList = true;
            }
            if (inUnorderedList) { html += "</ul>"; inUnorderedList = false; }
            html += "<li>" + processInline(orderedMatch[2], baseDir, exists) + "</li>";
            continue;
        } else if (inOrderedList) {
            html += "</ol>";
            inOrderedList = false;
        }

        // 引用
        if (trimmed.startsWith("> ")) {
            html += "<blockquote style='border-left:3px solid #CCC; padding-left:4px; margin:0; color:#666;'>"
                    + processInline(trimmed.slice(2), baseDir, exists) + "</blockquote>";
            continue;
        }

        // 标题
        const headings = [
            ["###### ", 7, "h6", 14], ["##### ", 6, "h5", 15], ["#### ", 5, "h4", 16],
            ["### ", 4, "h3", 18], ["## ", 3, "h2", 20], ["# ", 2, "h1", 22]
        ];
        let matchedHeading = false;
        for (const [prefix, skip, tag, size] of headings) {
            if (trimmed.startsWith(prefix)) {
                html += "<" + tag + " style='font-size:" + size + "px; font-weight:bold; margin:0;'>"
                        + htmlEscaped(trimmed.slice(skip)) + "</" + tag + ">";
                matchedHeading = true;
                break;
            }
        }
        if (matchedHeading) continue;

        // 空行
        if (trimmed === "") {
            html += "<br>";
            continue;
        }

        // 普通段落
        html += "<p style='margin:0;'>" + processInline(trimmed, baseDir, exists) + "</p>";
    }

    // 收尾
    if (inCodeBlock) {
        html += "<pre style='background-color:#F0F0F0; padding:8px; border-radius:4px; font-family:monospace;'>"
                + htmlEscaped(codeBlockContent) + "</pre>";
    }
    if (inUnorderedList) html += "</ul>";
    if (inOrderedList) html += "</ol>";
    if (inTable) html += "</table>";

    html += "</body></html>";
    return html;
}

global.DS = global.DS || {};
global.DS.markdown = { toHtml, processInline, safeUrl, qTrim, escapeText, htmlEscaped };
})(typeof globalThis !== "undefined" ? globalThis : this);