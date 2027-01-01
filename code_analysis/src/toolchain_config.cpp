#include "toolchain_config.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>
#include "process_runner.h"

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

std::string envOr(const char* name, const std::string& def) {
    const char* v = std::getenv(name);
    return (v && *v) ? std::string(v) : def;
}

std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Tries each candidate in order, returns the first that actually runs (and, when
// given, passes the extra capability check).
std::string firstWorking(const std::vector<std::string>& candidates,
                         bool (*extraCheck)(const std::string&) = nullptr) {
    for (const auto& c : candidates) {
        if (c.empty()) continue;
        if (c.find('/') != std::string::npos || c.find('\\') != std::string::npos) {
            std::error_code ec;
            if (!fs::exists(c, ec)) continue;
        }
        if (!probeExecutable(c)) continue;
        if (extraCheck && !extraCheck(c)) continue;
        return c;
    }
    return {};
}

// The GDB driver needs an embedded Python new enough for the tracer, and a GDB
// that accepts `-x script.py`. Qt's bundled MinGW ships GDB 11.2, which fails
// both, so a bare "gdb" found on PATH is not good enough.
bool gdbPythonOk(const std::string& gdbPath) {
    std::error_code ec;
    const fs::path probe = fs::temp_directory_path(ec) / "ds_gdb_probe.py";
    if (ec) return false;
    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << "import sys\nprint('DSPY %d %d' % sys.version_info[:2])\n";
    }

    ProcessSpec spec;
    spec.argv = {gdbPath, "--batch", "--nx", "-x", probe.string()};
    spec.timeoutMs = 20000;
    spec.maxOutputBytes = 64 * 1024;
    spec.prependPath = {fs::path(gdbPath).parent_path().string()};
    const ProcessResult r = runProcess(spec);
    fs::remove(probe, ec);

    const size_t at = r.stdoutText.find("DSPY ");
    if (at == std::string::npos) return false;
    int major = 0, minor = 0;
    if (sscanf(r.stdoutText.c_str() + at + 5, "%d %d", &major, &minor) != 2) return false;
    return major == 3 && minor >= 10;
}

std::vector<std::string> toolCandidates(const std::string& configured,
                                        const char* envName,
                                        const std::string& bareName,
                                        const std::vector<std::string>& knownDirs) {
    std::vector<std::string> out;
    if (!configured.empty()) out.push_back(configured);
    std::string e = envOr(envName, "");
    if (!e.empty()) out.push_back(e);
#ifdef _WIN32
    const std::string exe = ".exe";
#else
    const std::string exe = "";
#endif
    // Known install dirs come before the bare PATH lookup: on Windows the PATH
    // often fronts a Qt-bundled MinGW whose gdb/g++ are not the verified pair.
    for (const auto& d : knownDirs) out.push_back((fs::path(d) / (bareName + exe)).string());
    out.push_back(bareName);
    return out;
}

}  // namespace

std::string ToolchainConfig::findRepoRoot(const std::string& startDir) {
    std::error_code ec;
    fs::path p = fs::absolute(startDir, ec);
    if (ec) return {};
    for (int i = 0; i < 12; ++i) {
        if (fs::is_directory(p / "code_analysis", ec) && fs::exists(p / "README.md", ec))
            return p.string();
        if (!p.has_parent_path() || p.parent_path() == p) break;
        p = p.parent_path();
    }
    return {};
}

std::string ToolchainConfig::configPath() const {
    return (fs::path(repoRoot) / "config.local.json").string();
}

ToolchainConfig ToolchainConfig::load(const std::string& repoRoot) {
    ToolchainConfig cfg;
    cfg.repoRoot = repoRoot.empty() ? findRepoRoot(fs::current_path().string()) : repoRoot;
    if (cfg.repoRoot.empty()) cfg.repoRoot = fs::current_path().string();
    cfg.tracerDir = (fs::path(cfg.repoRoot) / "tracers").string();

    std::string cfgGxx, cfgGdb, cfgPython;
    const fs::path localPath = fs::path(cfg.repoRoot) / "config.local.json";
    if (fs::exists(localPath)) {
        Json j = Json::parse(readFile(localPath), nullptr, false);
        if (j.is_object()) {
            cfgGxx = j.value("gxx", std::string());
            cfgGdb = j.value("gdb", std::string());
            cfgPython = j.value("python", std::string());
            cfg.apiKey = j.value("apiKey", std::string());
            cfg.apiEndpoint = j.value("apiEndpoint", cfg.apiEndpoint);
            cfg.apiModel = j.value("apiModel", cfg.apiModel);
        }
    }

    cfg.apiKey = envOr("DS_API_KEY", cfg.apiKey);
    cfg.apiEndpoint = envOr("DS_API_ENDPOINT", cfg.apiEndpoint);
    cfg.apiModel = envOr("DS_API_MODEL", cfg.apiModel);

    const std::vector<std::string> compilerDirs = {
        "C:/msys64/ucrt64/bin", "C:/msys64/mingw64/bin", "C:/Qt/Tools/mingw1310_64/bin"};
    const std::vector<std::string> gdbDirs = {
        "C:/msys64/ucrt64/bin", "C:/msys64/mingw64/bin", "C:/Qt/Tools/mingw1310_64/bin"};
    const std::vector<std::string> pythonDirs = {
        "C:/msys64/ucrt64/bin", "C:/Python313", "C:/Python312"};

    cfg.gxx = firstWorking(toolCandidates(cfgGxx, "DS_GXX", "g++", compilerDirs));
    cfg.gdb = firstWorking(toolCandidates(cfgGdb, "DS_GDB", "gdb", gdbDirs), gdbPythonOk);
    cfg.python = firstWorking(toolCandidates(cfgPython, "DS_PYTHON", "python", pythonDirs));
    if (cfg.python.empty())
        cfg.python = firstWorking(toolCandidates("", "DS_PYTHON", "python3", pythonDirs));

    return cfg;
}

bool ToolchainConfig::saveLocal() const {
    Json j;
    j["gxx"] = gxx;
    j["gdb"] = gdb;
    j["python"] = python;
    j["apiEndpoint"] = apiEndpoint;
    j["apiModel"] = apiModel;
    // The key is intentionally persisted only if the user already set one; the
    // file is gitignored and config.example.json ships without credentials.
    if (!apiKey.empty()) j["apiKey"] = apiKey;

    std::ofstream out(configPath(), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << j.dump(2);
    return out.good();
}

BackendAvailability probeAvailability(const ToolchainConfig& cfg) {
    BackendAvailability a;
    if (cfg.gxx.empty()) {
        a.gdbWhy = "未找到 g++（可设置 DS_GXX 或 config.local.json）";
    } else if (cfg.gdb.empty()) {
        a.gdbWhy = "未找到 gdb（可设置 DS_GDB 或 config.local.json）";
    } else if (!fs::exists(fs::path(cfg.tracerDir) / "ds_trace.py")) {
        a.gdbWhy = "缺少 tracers/ds_trace.py";
    } else {
        a.gdbCpp = true;
    }

    if (cfg.python.empty()) {
        a.pythonWhy = "未找到 python（可设置 DS_PYTHON 或 config.local.json）";
    } else if (!fs::exists(fs::path(cfg.tracerDir) / "python_tracer.py")) {
        a.pythonWhy = "缺少 tracers/python_tracer.py";
    } else {
        a.pythonTracer = true;
    }
    return a;
}