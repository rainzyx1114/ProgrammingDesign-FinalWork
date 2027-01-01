// TF-IDF retrieval ported from code_analysis/src/ai_retrieval.cpp. Same
// tokenization (ASCII words + CJK bigrams), title double weight, cosine score.
// std::map iterates in key order, so sums here walk sorted keys too; the parity
// harness compares scores within 1e-6.
(function (global) {
"use strict";

function isCjk(cp) { return cp >= 0x4E00 && cp <= 0x9FFF; }

function tokenize(text) {
    const cps = Array.from(text);  // code points, like decodeUtf8
    const out = [];
    let word = "";
    const flush = () => {
        if (word.length >= 2) out.push(word);
        word = "";
    };
    for (const ch of cps) {
        const cp = ch.codePointAt(0);
        if (cp >= 0x80) { flush(); continue; }
        const lower = (cp >= 65 && cp <= 90) ? String.fromCharCode(cp + 32) : ch;
        const letter = (lower >= "a" && lower <= "z") || lower === "_";
        const digit = lower >= "0" && lower <= "9";
        if (letter || (digit && word !== "")) word += lower;
        else flush();
    }
    flush();

    for (let i = 0; i + 1 < cps.length; ++i) {
        const a = cps[i].codePointAt(0), b = cps[i + 1].codePointAt(0);
        if (isCjk(a) && isCjk(b)) out.push(cps[i] + cps[i + 1]);
    }
    return [...new Set(out)];
}

// std::map<std::string,...> order = UTF-8 byte order = code point order.
function cpLess(a, b) {
    const ca = Array.from(a), cb = Array.from(b);
    const n = Math.min(ca.length, cb.length);
    for (let i = 0; i < n; ++i) {
        const x = ca[i].codePointAt(0), y = cb[i].codePointAt(0);
        if (x !== y) return x - y;
    }
    return ca.length - cb.length;
}
function sortedKeys(map) { return [...map.keys()].sort(cpLess); }

function rank(docs, query, limit) {
    const hits = [];
    if (docs.length === 0 || limit <= 0) return hits;

    const n = docs.length;
    const tf = [];
    const df = new Map();
    for (let i = 0; i < n; ++i) {
        const counts = new Map();
        for (const t of tokenize(docs[i].title)) counts.set(t, (counts.get(t) || 0) + 2.0);
        for (const t of tokenize(docs[i].body)) counts.set(t, (counts.get(t) || 0) + 1.0);
        let total = 0;
        for (const k of sortedKeys(counts)) total += counts.get(k);
        tf.push(new Map());
        if (total <= 0) continue;
        for (const k of sortedKeys(counts)) {
            tf[i].set(k, counts.get(k) / total);
            df.set(k, (df.get(k) || 0) + 1);
        }
    }

    const idf = (t) => Math.log((n + 1) / ((df.get(t) || 0) + 1)) + 1.0;

    const qvec = new Map();
    for (const t of tokenize(query)) qvec.set(t, (qvec.get(t) || 0) + idf(t));
    let qnorm = 0;
    for (const k of sortedKeys(qvec)) qnorm += qvec.get(k) * qvec.get(k);
    qnorm = Math.sqrt(qnorm);
    if (qnorm <= 0) return hits;

    for (let i = 0; i < n; ++i) {
        let dot = 0, dnorm = 0;
        for (const k of sortedKeys(tf[i])) {
            const w = tf[i].get(k) * idf(k);
            dnorm += w * w;
            if (qvec.has(k)) dot += w * qvec.get(k);
        }
        dnorm = Math.sqrt(dnorm);
        if (dnorm <= 0 || dot <= 0) continue;
        hits.push({ index: i, score: dot / (qnorm * dnorm) });
    }

    hits.sort((a, b) => b.score - a.score);  // stable
    return hits.slice(0, limit);
}

global.DS = global.DS || {};
global.DS.retrieval = { tokenize, rank };
})(typeof globalThis !== "undefined" ? globalThis : this);