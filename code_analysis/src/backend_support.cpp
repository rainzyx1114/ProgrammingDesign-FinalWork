#include "backend_support.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <vector>

#include "trace_json.h"

namespace fs = std::filesystem;

std::string pathJoin(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return (fs::path(a) / fs::path(b)).string();
}

bool writeTextFile(const std::string& path, const std::string& text, std::string* error) {
    std::ofstream out(fs::path(path), std::ios::binary | std::ios::trunc);
    if (!out) {
        if (error) *error = "无法写入文件: " + path;
        return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (!out) {
        if (error) *error = "写入文件失败: " + path;
        return false;
    }
    return true;
}

bool readTextFile(const std::string& path, std::string* out, std::string* error) {
    std::ifstream in(fs::path(path), std::ios::binary);
    if (!in) {
        if (error) *error = "无法读取文件: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    *out = ss.str();
    return true;
}

namespace {

std::string makeRunId() {
    static std::atomic<unsigned long long> counter{0};
    auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    unsigned long long n = counter.fetch_add(1);
    std::ostringstream ss;
    ss << std::hex << ticks << "-" << n;
    return ss.str();
}

// Keeps the number of retained failure workspaces bounded.
void pruneWorkspaces(const fs::path& runsRoot, size_t keep) {
    std::error_code ec;
    if (!fs::is_directory(runsRoot, ec)) return;
    std::vector<fs::directory_entry> entries;
    for (const auto& e : fs::directory_iterator(runsRoot, ec)) {
        if (e.is_directory(ec)) entries.push_back(e);
    }
    if (entries.size() <= keep) return;
    std::sort(entries.begin(), entries.end(), [](const fs::directory_entry& a, const fs::directory_entry& b) {
        std::error_code e1, e2;
        return fs::last_write_time(a.path(), e1) < fs::last_write_time(b.path(), e2);
    });
    for (size_t i = 0; i + keep < entries.size(); ++i) {
        fs::remove_all(entries[i].path(), ec);
    }
}

}  // namespace

RunWorkspace createRunWorkspace(const RunRequest& req) {
    RunWorkspace ws;
    std::error_code ec;

    fs::path base;
    if (!req.workDir.empty()) {
        base = fs::path(req.workDir);
    } else {
        std::string root = req.tools.repoRoot.empty() ? fs::current_path(ec).string() : req.tools.repoRoot;
        fs::path runsRoot = fs::path(root) / "build" / "runs";
        pruneWorkspaces(runsRoot, 12);
        base = runsRoot / makeRunId();
    }

    fs::create_directories(base, ec);
    if (ec) {
        ws.error = "无法创建运行目录: " + base.string() + " (" + ec.message() + ")";
        return ws;
    }

    bool python = req.language == "python";
    ws.dir = base.string();
    ws.sourcePath = pathJoin(ws.dir, python ? "main.py" : "main.cpp");
    if (!writeTextFile(ws.sourcePath, req.source, &ws.error)) return ws;

    ws.valid = true;
    return ws;
}

void discardRunWorkspace(const RunWorkspace& ws) {
    if (!ws.valid || ws.dir.empty()) return;
    std::error_code ec;
    fs::remove_all(fs::path(ws.dir), ec);
}

void collectTracerOutput(const ProcessResult& res, TTrace& trace) {
    NdjsonCollector collector;
    collector.feed(res.stdoutText);
    TTrace collected = collector.trace();

    if (trace.language.empty()) trace.language = collected.language;
    if (trace.backend.empty()) trace.backend = collected.backend;
    trace.steps = std::move(collected.steps);
    trace.diagnostics.insert(trace.diagnostics.end(), collected.diagnostics.begin(), collected.diagnostics.end());
    trace.stdoutFull = collected.stdoutFull;

    if (collector.lineCapHit() || collector.totalCapHit()) {
        TDiagnostic d;
        d.kind = TDiagnostic::StepLimit;
        d.message = "追踪输出超过上限，已截断（程序可能产生了过多步骤或过大的数据结构）。";
        trace.diagnostics.push_back(d);
    }
    if (res.outputCapHit) {
        TDiagnostic d;
        d.kind = TDiagnostic::StepLimit;
        d.message = "子进程输出超过 16 MB 上限，已停止读取。";
        trace.diagnostics.push_back(d);
    }
    if (res.spawnFailed) {
        TDiagnostic d;
        d.kind = TDiagnostic::BackendUnavailable;
        d.message = "无法启动子进程: " + res.errorMessage;
        trace.diagnostics.push_back(d);
        return;
    }
    if (res.timedOut) {
        TDiagnostic d;
        d.kind = TDiagnostic::Timeout;
        d.message = "运行超时，进程已被强制结束。已保留超时前采集到的步骤。";
        trace.diagnostics.push_back(d);
        return;
    }
    if (res.exitCode != 0) {
        bool alreadyReported = false;
        for (const auto& d : trace.diagnostics) {
            if (d.kind == TDiagnostic::RuntimeError) alreadyReported = true;
        }
        if (!alreadyReported) {
            TDiagnostic d;
            d.kind = TDiagnostic::RuntimeError;
            std::string detail = res.stderrText;
            if (detail.size() > 2000) detail = detail.substr(0, 2000) + "\n...(已截断)";
            d.message = "程序以退出码 " + std::to_string(res.exitCode) + " 结束。" +
                        (detail.empty() ? std::string() : "\n" + detail);
            trace.diagnostics.push_back(d);
        }
    }
}

bool parseCompilerError(const std::string& stderrText, TDiagnostic* out) {
    // g++: main.cpp:7:12: error: 'x' was not declared in this scope
    // The path prefix is not matched so drive-letter colons cannot confuse it.
    static const std::regex re(R"(:(\d+):(?:\d+:)?\s*(?:fatal error|error):\s*([^\r\n]*))");
    std::smatch m;
    if (!std::regex_search(stderrText, m, re)) return false;
    out->kind = TDiagnostic::CompileError;
    out->line = std::atoi(m[1].str().c_str());
    out->message = m[2].str();
    return true;
}