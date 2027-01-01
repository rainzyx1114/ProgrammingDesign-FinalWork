// Parity harness: every fixture trace goes through layout_dump (C++ ground
// truth) and through web/js/{model,infer,layouts}.js (Node vm), and the two
// outputs must agree: strings/bools/array order exactly, doubles within 1e-6.
//
// usage: node parity.mjs --layout-dump <exe> --fixtures <dir> [--golden <dir>]

import { readFileSync, readdirSync, writeFileSync, mkdtempSync, rmSync } from "node:fs";
import { join } from "node:path";
import { tmpdir } from "node:os";
import { spawnSync } from "node:child_process";
import vm from "node:vm";
import { fileURLToPath } from "node:url";

const args = process.argv.slice(2);
function argOf(name) {
    const i = args.indexOf(name);
    return i >= 0 && i + 1 < args.length ? args[i + 1] : null;
}
const layoutDump = argOf("--layout-dump");
const fixturesDir = argOf("--fixtures");
const goldenDir = argOf("--golden");
if (!layoutDump || !fixturesDir) {
    console.error("usage: node parity.mjs --layout-dump <exe> --fixtures <dir> [--golden <dir>]");
    process.exit(2);
}

const repoRoot = join(fileURLToPath(import.meta.url), "..", "..", "..");
const context = vm.createContext({ console, TextEncoder, Math, JSON, Set, Map, Array, Object, String, Number, parseInt, parseFloat, isNaN });
for (const f of ["model.js", "infer.js", "scene_projection.js", "layouts.js"]) {
    vm.runInContext(readFileSync(join(repoRoot, "web", "js", f), "utf8"), context, { filename: f });
}
const DS = context.DS;

const EPS = 1e-6;
let checks = 0;
let failures = 0;
const fail = (where, msg) => {
    ++failures;
    if (failures <= 20) console.error(`FAIL ${where}: ${msg}`);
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

const tmp = mkdtempSync(join(tmpdir(), "ds-parity-"));
let fixtureCount = 0;

function runFixture(name, trace, overrides) {
    ++fixtureCount;
    const tracePath = join(tmp, "trace.json");
    writeFileSync(tracePath, JSON.stringify(trace));
    const argv = [tracePath];
    if (overrides && Object.keys(overrides).length) {
        const ovPath = join(tmp, "overrides.json");
        writeFileSync(ovPath, JSON.stringify(overrides));
        argv.push("--overrides", ovPath);
    }
    const outPath = join(tmp, "expected.json");
    argv.push("--projection", "--out", outPath);
    const proc = spawnSync(layoutDump, argv, { encoding: "utf8" });
    if (proc.status !== 0) {
        fail(name, `layout_dump exit ${proc.status}: ${proc.stderr}`);
        return;
    }
    const expected = JSON.parse(readFileSync(outPath, "utf8"));

    const norm = DS.normalizeTrace(trace);
    if (norm.steps.length !== expected.length) {
        fail(name, `step count C++ ${expected.length} vs JS ${norm.steps.length}`);
        return;
    }
    for (let s = 0; s < norm.steps.length; ++s) {
        const step = norm.steps[s];
        const exp = expected[s];
        const where = `${name} step ${exp.stepIndex}`;
        DS.infer.annotateStep(step, overrides || {});
        const groups = DS.infer.groupStep(step, overrides || {});
        compare(exp.groups, groups, "groups", where);
        const projection = DS.sceneProjection.projectStep(step, overrides || {});
        compare(exp.projection, projection, "projection", where);
        const objects = step.objects.map((o) => {
            const roles = {};
            for (const e of o.elements) if (e.role) roles[e.key] = e.role;
            return {
                id: o.id, kind: o.kind, confidence: o.confidence,
                explanation: o.explanation, alternatives: o.alternatives, roles
            };
        });
        compare(exp.objects, objects, "objects", where);
        const layouts = groups.map((g) => {
            const l = DS.layouts.layoutGroup(step, g);
            return {
                rootId: g.rootId, width: l.width, height: l.height,
                cells: l.cells.map((c) => ({
                    id: c.id, text: c.text, caption: c.caption, role: c.role,
                    x: c.pos.x, y: c.pos.y, width: c.width, height: c.height,
                    isKey: c.isKey, isRef: c.isRef, roleRight: c.roleRight
                })),
                edges: l.edges
            };
        });
        compare(exp.layouts, layouts, "layouts", where);
    }
}

try {
    for (const f of readdirSync(fixturesDir).filter((f) => f.endsWith(".json")).sort()) {
        const j = JSON.parse(readFileSync(join(fixturesDir, f), "utf8"));
        // Fixture file: either a raw trace, or {trace, overrides}.
        if (Array.isArray(j.steps)) runFixture(f, j, {});
        else runFixture(f, j.trace, j.overrides || {});
    }
    if (goldenDir) {
        for (const f of readdirSync(goldenDir).filter((f) => f.endsWith(".json")).sort()) {
            runFixture("golden/" + f, JSON.parse(readFileSync(join(goldenDir, f), "utf8")), {});
        }
    }
} finally {
    rmSync(tmp, { recursive: true, force: true });
}

console.log(`parity: ${checks} checks, ${failures} failures (${fixtureCount} fixtures)`);
process.exit(failures ? 1 : 0);