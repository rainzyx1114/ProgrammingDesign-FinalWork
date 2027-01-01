// Syntax highlighting ported from ui/code_highlighter.cpp. Produces the same
// per-block span runs the Qt highlighter paints: rules apply in order, later
// rules override earlier ones per character (comments win over keywords).
//
// QRegularExpression uses PCRE2 with UTF support but UCP OFF, so \b \d \w \s
// are ASCII-only. JS \b \d \w are also ASCII-only and match exactly; JS \s is
// Unicode-wide (includes NBSP), so the preproc rule uses an explicit ASCII space
// class instead. Verified against the C++ highlighter: CJK adjacent to a keyword
// still highlights (ASCII \b), fullwidth/Arabic digits do not (ASCII \d), and a
// leading NBSP defeats the preproc rule (ASCII \s).
(function (global) {
"use strict";

const kCppKeywords = [
    "alignas", "alignof", "auto", "bool", "break", "case", "catch", "char", "class",
    "const", "constexpr", "continue", "decltype", "default", "delete", "do", "double",
    "else", "enum", "explicit", "false", "float", "for", "friend", "if", "inline",
    "int", "long", "namespace", "new", "nullptr", "operator", "private", "protected",
    "public", "return", "short", "signed", "sizeof", "static", "struct", "switch",
    "template", "this", "throw", "true", "try", "typedef", "typename", "union",
    "unsigned", "using", "virtual", "void", "volatile", "while"];

const kPythonKeywords = [
    "and", "as", "assert", "async", "await", "break", "class", "continue", "def",
    "del", "elif", "else", "except", "False", "finally", "for", "from", "global",
    "if", "import", "in", "is", "lambda", "None", "nonlocal", "not", "or", "pass",
    "raise", "return", "True", "try", "while", "with", "yield"];

const kStlNames = [
    "vector", "list", "forward_list", "deque", "array", "stack", "queue",
    "priority_queue", "map", "unordered_map", "set", "unordered_set", "string",
    "pair", "tuple", "cout", "cin", "endl", "printf", "scanf", "std"];

const kPythonBuiltins = [
    "print", "len", "range", "enumerate", "zip", "sum", "min", "max", "sorted",
    "list", "dict", "set", "tuple", "int", "float", "str", "bool", "input",
    "append", "pop", "appendleft", "popleft", "heappush", "heappop", "heapify",
    "self", "deque", "defaultdict", "Counter"];

const FMT = {
    keyword: { color: "#1d4ed8", bold: true, italic: false },
    library: { color: "#7c3aed", bold: false, italic: false },
    number: { color: "#b45309", bold: false, italic: false },
    string: { color: "#15803d", bold: false, italic: false },
    comment: { color: "#6b7280", bold: false, italic: true },
    preproc: { color: "#be185d", bold: false, italic: false },
    plain: { color: "", bold: false, italic: false }
};

// PCRE2 ASCII \s = HT LF VT FF CR space (no NBSP, unlike JS \s).
const S = "[\\t\\n\\v\\f\\r ]";

function buildRules(cpp) {
    const words = cpp ? kCppKeywords : kPythonKeywords;
    const names = cpp ? kStlNames : kPythonBuiltins;
    const rules = [
        { re: new RegExp("\\b(?:" + words.join("|") + ")\\b", "g"), fmt: FMT.keyword },
        { re: new RegExp("\\b(?:" + names.join("|") + ")\\b", "g"), fmt: FMT.library },
        { re: /\b\d+(?:\.\d+)?(?:[eE][+-]?\d+)?[fFuUlL]*\b/g, fmt: FMT.number },
        { re: /"(?:[^"\\]|\\[^\n])*"/g, fmt: FMT.string },
        { re: /'(?:[^'\\]|\\[^\n])*'/g, fmt: FMT.string }
    ];
    if (cpp) {
        rules.push({ re: new RegExp("^" + S + "*#" + S + "*\\w+", "g"), fmt: FMT.preproc });
        rules.push({ re: /\/\/[^\n]*/g, fmt: FMT.comment });
    } else {
        rules.push({ re: /#[^\n]*/g, fmt: FMT.comment });
    }
    return rules;
}

// QTextDocument::setPlainText paragraph separators: \r\n, \r, \n, U+2029.
// U+2028 (line separator), VT and FF stay inside the block (verified).
function splitBlocks(text) {
    return text.split(/\r\n|\r|\n|\u2029/);
}

function highlight(source, lang) {
    const cpp = lang === "cpp";
    const rules = buildRules(cpp);
    const texts = splitBlocks(source);
    const blocks = [];
    let blockState = 0;  // 1 = inside /* */ comment

    for (let bi = 0; bi < texts.length; ++bi) {
        const text = texts[bi];
        const len = text.length;
        const attrs = new Array(len);
        for (let i = 0; i < len; ++i) attrs[i] = FMT.plain;
        const paint = (start, length, fmt) => {
            const a = Math.max(0, start), b = Math.min(len, start + length);
            for (let i = a; i < b; ++i) attrs[i] = fmt;
        };

        for (const rule of rules) {
            rule.re.lastIndex = 0;
            let m;
            while ((m = rule.re.exec(text)) !== null) {
                paint(m.index, m[0].length, rule.fmt);
                if (m[0].length === 0) ++rule.re.lastIndex;
            }
        }

        if (cpp) {
            // Multi-line /* */ comments carry state across blocks.
            const continuing = blockState === 1;
            blockState = 0;
            let startIndex = 0;
            if (!continuing) {
                const m = /\/\*/.exec(text);
                startIndex = m ? m.index : -1;
            }
            let inside = continuing;
            while (startIndex >= 0) {
                const endRe = /\*\//g;
                endRe.lastIndex = startIndex + (inside ? 0 : 2);
                const em = endRe.exec(text);
                let length;
                if (em) {
                    length = em.index + 2 - startIndex;
                } else {
                    blockState = 1;
                    length = len - startIndex;
                }
                paint(startIndex, length, FMT.comment);
                inside = false;
                const nextRe = /\/\*/g;
                nextRe.lastIndex = startIndex + length;
                const nm = nextRe.exec(text);
                startIndex = nm ? nm.index : -1;
            }
        } else {
            blockState = 0;
        }

        const spans = [];
        let i = 0;
        while (i < len) {
            let j = i + 1;
            while (j < len && attrs[j] === attrs[i]) ++j;
            const a = attrs[i];
            spans.push({ start: i, length: j - i, color: a.color, bold: a.bold, italic: a.italic });
            i = j;
        }
        blocks.push({ block: bi, text, spans });
    }
    return { blocks };
}

global.DS = global.DS || {};
global.DS.highlight = { highlight, splitBlocks, FMT };
})(typeof globalThis !== "undefined" ? globalThis : this);