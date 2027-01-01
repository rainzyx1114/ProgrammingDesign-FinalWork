// Qt-free toolchain probe + config bridge for web/serve.py. Single-sources the
// real ToolchainConfig::load / probeAvailability / saveLocal logic so the web
// server never reimplements (and drifts from) the desktop's discovery rules.
//
// Usage:
//   ds_probe status [--repo DIR] [--out path]
//   ds_probe save --config <file.json> [--repo DIR] [--out path]
//
// `status` prints backend availability, resolved toolchain paths and MASKED AI
// settings (hasKey/endpoint/model). The API key is NEVER printed. `save` merges
// the provided fields into config.local.json (gitignored) via saveLocal, then
// prints the same masked status. Exit 0 on success, 2 on usage/IO error.

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "toolchain_config.h"

using Json = nlohmann::json;

namespace {

std::string readFile(const std::string& path, bool* ok)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) { *ok = false; return {}; }
    std::ostringstream ss;
    ss << in.rdbuf();
    *ok = true;
    return ss.str();
}

int writeOut(const Json& j, const std::string& outPath)
{
    const std::string out = j.dump(2);
    if (outPath.empty()) {
        std::cout << out << "\n";
    } else {
        std::ofstream f(outPath, std::ios::binary | std::ios::trunc);
        if (!f) { std::fprintf(stderr, "cannot write output: %s\n", outPath.c_str()); return 2; }
        f << out;
    }
    return 0;
}

Json statusJson(const ToolchainConfig& cfg)
{
    const BackendAvailability a = probeAvailability(cfg);
    return Json{
        {"availability", {
            {"gdbCpp", a.gdbCpp}, {"pythonTracer", a.pythonTracer},
            {"interpreter", a.interpreter}, {"golden", a.golden},
            {"gdbWhy", a.gdbWhy}, {"pythonWhy", a.pythonWhy}}},
        {"toolchain", {
            {"gxx", cfg.gxx}, {"gdb", cfg.gdb}, {"python", cfg.python},
            {"repoRoot", cfg.repoRoot}, {"tracerDir", cfg.tracerDir}}},
        // Masked: hasKey only, never the key itself.
        {"ai", {
            {"hasKey", !cfg.apiKey.empty()},
            {"endpoint", cfg.apiEndpoint}, {"model", cfg.apiModel}}},
        {"version", 1}};
}

void usage()
{
    std::fprintf(stderr,
                 "usage: ds_probe status [--repo DIR] [--out path]\n"
                 "       ds_probe save --config <file.json> [--repo DIR] [--out path]\n");
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2) { usage(); return 2; }
    const std::string cmd = argv[1];
    std::string repo, outPath, configPath;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char* name) -> std::string {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", name); std::exit(2); }
            return argv[++i];
        };
        if (a == "--repo") repo = next("--repo");
        else if (a == "--out") outPath = next("--out");
        else if (a == "--config") configPath = next("--config");
        else { std::fprintf(stderr, "unknown option: %s\n", a.c_str()); usage(); return 2; }
    }

    ToolchainConfig cfg = ToolchainConfig::load(repo);

    if (cmd == "status") {
        return writeOut(statusJson(cfg), outPath);
    }
    if (cmd == "save") {
        if (configPath.empty()) { std::fprintf(stderr, "save needs --config <file.json>\n"); return 2; }
        bool ok = false;
        const std::string text = readFile(configPath, &ok);
        if (!ok) { std::fprintf(stderr, "cannot read config: %s\n", configPath.c_str()); return 2; }
        const Json j = Json::parse(text, nullptr, false);
        if (j.is_discarded() || !j.is_object()) { std::fprintf(stderr, "config must be a JSON object\n"); return 2; }
        auto applyStr = [&](const char* key, std::string& field) {
            if (j.contains(key) && j[key].is_string()) field = j[key].get<std::string>();
        };
        applyStr("gxx", cfg.gxx);
        applyStr("gdb", cfg.gdb);
        applyStr("python", cfg.python);
        applyStr("apiKey", cfg.apiKey);
        applyStr("apiEndpoint", cfg.apiEndpoint);
        applyStr("apiModel", cfg.apiModel);
        if (!cfg.saveLocal()) { std::fprintf(stderr, "cannot write config.local.json\n"); return 2; }
        // Re-load so the reported status reflects env overrides and re-resolution.
        cfg = ToolchainConfig::load(repo);
        return writeOut(statusJson(cfg), outPath);
    }
    std::fprintf(stderr, "unknown subcommand: %s\n", cmd.c_str());
    usage();
    return 2;
}