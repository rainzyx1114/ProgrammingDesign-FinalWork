// Full-parity harness: markdown / notebook / ai context+retrieval / highlight
// fixtures go through parity_dump (C++ production code) and web/js (Node vm);
// classviews fixtures additionally check ds_run's additive JSON contract.
//
// usage: node parity_full.mjs --parity-dump <exe> --ds-run <exe>
//                             --fixtures <dir> [--golden <dir>] [--repo <dir>]

import { readFileSync, readdirSync, writeFileSync, mkdirSync, mkdtempSync, rmSync } from "node:fs";
import { join, dirname, isAbsolute } from "node:path";
import { tmpdir } from "node:os";
import { spawnSync } from "node:child_process";
import vm from "node:vm";
import { fileURLToPath } from "node:url";

const args = process.argv.slice(2);
function argOf(name) {
    const i = args.indexOf(name);
    return i >= 0 && i + 1 < args.length ? args[i + 1] : null;
}
const parityDump = argOf("--parity-dump");
const dsRun = argOf("--ds-run");
const fixturesDir = argOf("--fixtures");
const goldenDir = argOf("--golden");
const repoRoot = argOf("--repo") || join(fileURLToPath(import.meta.url), "..", "..", "..");
if (!parityDump || !fixturesDir) {
    console.error("usage: node parity_full.mjs --parity-dump <exe> --ds-run <exe> --fixtures <dir> [--golden <dir>]");
    process.exit(2);
}

const context = vm.createContext({
    console, TextEncoder, TextDecoder, Math, JSON, Set, Map, Array, Object,
    String, Number, RegExp, parseInt, parseFloat, isNaN
});
for (const f of ["model.js", "markdown.js", "notebook.js", "retrieval.js", "aicontext.js", "highlight.js"]) {
    vm.runInContext(readFileSync(join(repoRoot, "web", "js", f), "utf8"), context, { filename: f });
}
const DS = context.DS;

const EPS = 1e-6;
let checks = 0;
let failures = 0;
const fail = (where, msg) => {
    ++failures;
    if (failures <= 25) console.error(`FAIL ${where}: ${msg}`);
};

function compare(a, b, path, where) {
    ++checks;
    if (typeof a === "number" && typeof b === "number") {
        if (Math.abs(a - b) > EPS) fail(where, `${path}: C++ ${a} vs JS ${b}`);
        return;
    }
    if (Array.isArray(a) && Array.isArray(b)) {
        if (a.length !== b.length) {
            fail(where, `${path}: length C++ ${a.length} vs JS ${b.length}`);
            return;
        }
        for (let i = 0; i < a.length; ++i) compare(a[i], b[i], `${path}[${i}]`, where);
        return;
    }
    if (a !== null && b !== null && typeof a === "object" && typeof b === "object" &&
        !Array.isArray(a) && !Array.isArray(b)) {
        const ka = Object.keys(a).sort();
        const kb = Object.keys(b).sort();
        if (ka.join(",") !== kb.join(",")) {
            fail(where, `${path}: keys C++ [${ka}] vs JS [${kb}]`);
            return;
        }
        for (const k of ka) compare(a[k], b[k], `${path}.${k}`, where);
        return;
    }
    if (a !== b) fail(where, `${path}: C++ ${JSON.stringify(a)} vs JS ${JSON.stringify(b)}`);
}

const tmp = mkdtempSync(join(tmpdir(), "ds-parity-full-"));
let fixtureCount = 0;

function runDump(argv, where) {
    const outPath = join(tmp, "out-" + Math.random().toString(36).slice(2) + ".json");
    const proc = spawnSync(parityDump, [...argv, "--out", outPath], { encoding: "utf8" });
    if (proc.status !== 0) {
        fail(where, `parity_dump exit ${proc.status}: ${proc.stderr.trim()}`);
        return null;
    }
    return JSON.parse(readFileSync(outPath, "utf8"));
}

function writeTmp(name, content) {
    const p = isAbsolute(name) ? name : join(tmp, name);
    mkdirSync(dirname(p), { recursive: true });
    writeFileSync(p, content);
    return p;
}

// ---------------------------------------------------------------- markdown
function runMarkdown(name, fx) {
    ++fixtureCount;
    const where = `markdown/${name}`;
    const baseDir = join(tmp, "img-" + name.replace(/[^\w.-]/g, "_"));
    mkdirSync(baseDir, { recursive: true });
    const images = fx.images || [];
    for (const img of images) writeFileSync(join(baseDir, img), "fake-image-bytes");
    const mdPath = writeTmp(`md-${name}.md`, fx.markdown);
    const expected = runDump(["markdown", mdPath, "--base-dir", baseDir], where);
    if (!expected) return;
    const imageSet = new Set(images.map((img) => baseDir + "/" + img));
    const html = DS.markdown.toHtml(fx.markdown, baseDir, (p) => imageSet.has(p));
    compare(expected.html, html, "html", where);
}

// ---------------------------------------------------------------- notebook
function runNotebook(name, fx) {
    ++fixtureCount;
    const where = `notebook/${name}`;
    const root = join(tmp, "nb-" + name.replace(/[^\w.-]/g, "_"));
    for (const f of fx.files) writeTmp(join(root, f.relPath), f.text);
    const queries = fx.queries || {};
    const qPath = writeTmp(`nbq-${name}.json`, JSON.stringify(queries));
    const expected = runDump(["notebook", root, "--queries", qPath], where);
    if (!expected) return;

    // QIODevice::Text normalizes CRLF on read; mirror that for the JS index.
    const index = DS.notebook.buildIndex(fx.files.map((f) => ({
        relPath: f.relPath, text: f.text.replace(/\r\n/g, "\n")
    })));
    compare(expected.knowledge, index.knowledge, "knowledge", where);
    compare(expected.errors, index.errors, "errors", where);

    const expSearch = expected.search || [];
    const gotSearch = (queries.search || []).map((sq) => {
        const limit = sq.limit === undefined ? 40 : sq.limit;
        const kb = sq.knowledgeBase === undefined ? true : sq.knowledgeBase;
        return {
            knowledgeBase: kb, text: sq.text || "", limit,
            results: DS.notebook.search(index, kb, sq.text || "", limit)
                .map((m) => ({ relPath: m.entry.relPath, score: m.score }))
        };
    });
    compare(expSearch, gotSearch, "search", where);

    const expMatch = expected.matchErrors || [];
    const gotMatch = (queries.matchErrors || []).map((mq) => {
        const limit = mq.limit === undefined ? 3 : mq.limit;
        return {
            tokens: mq.tokens || [], limit,
            results: DS.notebook.matchErrors(index, mq.tokens || [], limit)
                .map((m) => ({ relPath: m.entry.relPath, score: m.score }))
        };
    });
    compare(expMatch, gotMatch, "matchErrors", where);

    const expFm = expected.frontMatter || [];
    const gotFm = (queries.frontMatter || []).map((t) => DS.notebook.frontMatter(t));
    compare(expFm, gotFm, "frontMatter", where);

    const expCompose = expected.compose || [];
    const gotCompose = (queries.compose || []).map((cq) =>
        DS.notebook.composeFrontMatter(cq.errorType || "", cq.links || [], cq.created || "", cq.body || ""));
    compare(expCompose, gotCompose, "compose", where);

    const expSplit = expected.splitLinks || [];
    const gotSplit = (queries.splitLinks || []).map((t) => DS.notebook.splitLinks(t));
    compare(expSplit, gotSplit, "splitLinks", where);

    const expTokens = expected.tokens || [];
    const gotTokens = (queries.tokens || []).map((t) => DS.notebook.notebookTokens(t));
    compare(expTokens, gotTokens, "tokens", where);
}

// ---------------------------------------------------------------- ai
function expandRepeat(v) {
    if (v && typeof v === "object" && typeof v.text === "string" && Number.isInteger(v.times))
        return v.text.repeat(v.times);
    return v;
}
function runAi(name, fx) {
    ++fixtureCount;
    const where = `ai/${name}`;
    let trace = fx.trace;
    let source = fx.sourceRepeat ? expandRepeat(fx.sourceRepeat) : fx.source;
    if (fx.golden) trace = JSON.parse(readFileSync(join(goldenDir || join(repoRoot, "tests", "golden"), fx.golden), "utf8"));
    if (fx.sourceFile) source = readFileSync(join(repoRoot, fx.sourceFile), "utf8");
    const entries = (fx.entries || []).map((e) => ({
        title: e.title || "",
        body: e.bodyRepeat ? expandRepeat(e.bodyRepeat) : (e.body || "")
    }));
    const tracePath = writeTmp(`ai-${name}.json`, JSON.stringify(trace));
    const sourcePath = writeTmp(`ai-${name}.src`, source);
    const argv = ["ai", tracePath, String(fx.step), sourcePath];
    if (fx.entries) argv.push("--entries", writeTmp(`ai-${name}.entries.json`, JSON.stringify(entries)));
    // CJK via argv is corrupted by the Windows codepage; pass the query as a file.
    argv.push("--query-file", writeTmp(`ai-${name}.query`, fx.query === undefined ? "" : fx.query));
    const expected = runDump(argv, where);
    if (!expected) return;

    const norm = DS.normalizeTrace(trace);
    const input = {
        source, language: norm.language, trace: norm,
        currentStep: fx.step, entries: entries.map((e) => [e.title, e.body])
    };
    compare(expected.context, DS.aicontext.build(input), "context", where);
    compare(expected.offline, DS.aicontext.offlineExplain(norm, fx.step), "offline", where);
    const query = fx.query === undefined ? "" : fx.query;
    compare(expected.tokens, DS.retrieval.tokenize(query), "tokens", where);
    compare(expected.hits, DS.retrieval.rank(entries, query, 2), "hits", where);
}

// ---------------------------------------------------------------- highlight
function runHighlight(name, fx) {
    ++fixtureCount;
    const where = `highlight/${name}`;
    const sourcePath = writeTmp(`hl-${name}.src`, fx.source);
    const expected = runDump(["highlight", sourcePath, fx.lang], where);
    if (!expected) return;
    compare(expected, DS.highlight.highlight(fx.source, fx.lang), "blocks", where);
}

// ---------------------------------------------------------------- classviews
function runClassviews(name, fx) {
    ++fixtureCount;
    const where = `classviews/${name}`;
    const source = fx.sourceFile ? readFileSync(join(repoRoot, fx.sourceFile), "utf8") : fx.source;
    const sourcePath = writeTmp(`cv-${name}.cpp`, source);
    const expected = runDump(["classviews", sourcePath], where);
    if (!expected) return;
    if (!dsRun) { fail(where, "ds_run not provided"); return; }
    const proc = spawnSync(dsRun, [sourcePath, "--backend", "interpreter"], { encoding: "utf8" });
    if (proc.status !== 0 && proc.status !== 1) {
        fail(where, `ds_run exit ${proc.status}: ${proc.stderr.trim()}`);
        return;
    }
    const traceJson = JSON.parse(proc.stdout);
    compare(expected.classViews, traceJson.classViews || [], "ds_run.classViews", where);
    compare(expected.classViews, DS.normalizeTrace(traceJson).classViews, "normalized.classViews", where);
}

// ---------------------------------------------------------------- drive
const runners = {
    markdown: runMarkdown, notebook: runNotebook, ai: runAi,
    highlight: runHighlight, classviews: runClassviews
};
try {
    for (const sub of Object.keys(runners)) {
        const dir = join(fixturesDir, sub);
        let files = [];
        try { files = readdirSync(dir).filter((f) => f.endsWith(".json")).sort(); } catch { continue; }
        for (const f of files) {
            const fx = JSON.parse(readFileSync(join(dir, f), "utf8"));
            runners[sub](f.replace(/\.json$/, ""), fx);
        }
    }
} finally {
    rmSync(tmp, { recursive: true, force: true });
}

console.log(`parity_full: ${checks} checks, ${failures} failures (${fixtureCount} fixtures)`);
process.exit(failures ? 1 : 0);