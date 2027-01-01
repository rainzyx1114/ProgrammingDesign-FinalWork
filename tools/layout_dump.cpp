// Ground-truth exporter for the web port's parity tests.
//
// Runs the exact GUI pipeline per step -- annotateStep -> groupStep ->
// layoutGroup -- and dumps groups, annotated objects (with role markers) and
// cell/edge geometry as JSON. The JS port in web/js must reproduce this output;
// tests/web/parity.mjs compares the two. Qt-free: layouts.cpp is compiled in
// directly, like ds_tests does.

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "layouts.h"
#include "scene_projection.h"
#include "structure_infer.h"
#include "trace_json.h"
#include "trace_model.h"

using Json = nlohmann::json;

namespace {

bool readFile(const std::string& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

Json groupToJson(const infer::Group& g)
{
    return Json{{"rootId", g.rootId},
                {"kind", g.kind},
                {"variant", g.variant},
                {"members", g.members},
                {"confidence", g.confidence},
                {"explanation", g.explanation},
                {"alternatives", g.alternatives}};
}

Json projectionToJson(const sceneproj::Projection& projection)
{
    Json groups = Json::array();
    for (const auto& g : projection.visibleGroups) groups.push_back(groupToJson(g));
    return Json{{"visibleGroups", groups},
                {"hiddenRootIds", projection.hiddenRootIds},
                {"visibleObjectIds", projection.visibleObjectIds},
                {"hasVisibleScene", projection.hasVisibleScene}};
}

Json objectToJson(const TObject& o)
{
    Json roles = Json::object();
    for (const auto& e : o.elements)
        if (!e.role.empty()) roles[e.key] = e.role;
    return Json{{"id", o.id},
                {"kind", o.kind},
                {"confidence", o.confidence},
                {"explanation", o.explanation},
                {"alternatives", o.alternatives},
                {"roles", roles}};
}

Json layoutToJson(const std::string& rootId, const dsl::Layout& l)
{
    Json cells = Json::array();
    for (const auto& c : l.cells) {
        cells.push_back(Json{{"id", c.id},
                             {"text", c.text},
                             {"caption", c.caption},
                             {"role", c.role},
                             {"x", c.pos.x},
                             {"y", c.pos.y},
                             {"width", c.width},
                             {"height", c.height},
                             {"isKey", c.isKey},
                             {"isRef", c.isRef},
                             {"roleRight", c.roleRight}});
    }
    Json edges = Json::array();
    for (const auto& e : l.edges) {
        edges.push_back(Json{{"fromId", e.fromId},
                             {"toId", e.toId},
                             {"label", e.label},
                             {"kind", e.kind}});
    }
    return Json{{"rootId", rootId},
                {"width", l.width},
                {"height", l.height},
                {"cells", cells},
                {"edges", edges}};
}

void usage()
{
    std::fprintf(stderr,
                 "usage: layout_dump <trace.json> [--overrides map.json] [--projection] [--out path]\n");
}

}  // namespace

int main(int argc, char** argv)
{
    std::string tracePath, overridesPath, outPath;
    bool includeProjection = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--projection") {
            includeProjection = true;
        } else if (arg == "--overrides" || arg == "--out") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", arg.c_str());
                return 2;
            }
            (arg == "--overrides" ? overridesPath : outPath) = argv[++i];
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            usage();
            return 2;
        } else if (tracePath.empty()) {
            tracePath = arg;
        } else {
            std::fprintf(stderr, "unexpected argument: %s\n", arg.c_str());
            usage();
            return 2;
        }
    }
    if (tracePath.empty()) {
        usage();
        return 2;
    }

    std::string text;
    if (!readFile(tracePath, text)) {
        std::fprintf(stderr, "cannot read trace file: %s\n", tracePath.c_str());
        return 2;
    }
    TTrace trace = trace_json::parseTraceFile(text);
    if (!trace.diagnostics.empty()) {
        std::fprintf(stderr, "trace parse failed: %s\n",
                     trace.diagnostics.front().message.c_str());
        return 1;
    }

    infer::Overrides overrides;
    if (!overridesPath.empty()) {
        std::string ovText;
        if (!readFile(overridesPath, ovText)) {
            std::fprintf(stderr, "cannot read overrides file: %s\n", overridesPath.c_str());
            return 2;
        }
        Json ov = Json::parse(ovText, nullptr, false);
        if (ov.is_discarded() || !ov.is_object()) {
            std::fprintf(stderr, "overrides file must be a JSON object of id -> kind\n");
            return 2;
        }
        for (auto it = ov.begin(); it != ov.end(); ++it) {
            if (!it.value().is_string()) {
                std::fprintf(stderr, "overrides values must be strings (key: %s)\n",
                             it.key().c_str());
                return 2;
            }
            overrides[it.key()] = it.value().get<std::string>();
        }
    }

    Json steps = Json::array();
    for (auto& step : trace.steps) {
        infer::annotateStep(step, overrides);
        Json groups = Json::array();
        Json layouts = Json::array();
        for (const auto& g : infer::groupStep(step, overrides)) {
            groups.push_back(groupToJson(g));
            layouts.push_back(layoutToJson(g.rootId, dsl::layoutGroup(step, g)));
        }
        Json objects = Json::array();
        for (const auto& o : step.objects) objects.push_back(objectToJson(o));
        Json dumped{{"stepIndex", step.stepIndex},
                    {"groups", groups},
                    {"objects", objects},
                    {"layouts", layouts}};
        if (includeProjection)
            dumped["projection"] = projectionToJson(sceneproj::projectStep(step, overrides));
        steps.push_back(dumped);
    }

    const std::string out = steps.dump(2);
    if (!outPath.empty()) {
        std::ofstream f(outPath, std::ios::binary);
        if (!f) {
            std::fprintf(stderr, "cannot write output: %s\n", outPath.c_str());
            return 2;
        }
        f.write(out.data(), static_cast<std::streamsize>(out.size()));
    } else {
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fputc('\n', stdout);
    }
    return 0;
}