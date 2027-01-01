#include <filesystem>
#include <regex>

#include "backend_support.h"
#include "process_runner.h"
#include "trace_backend.h"

namespace {

std::string forwardSlashes(std::string p) {
    for (char& c : p) {
        if (c == '\\') c = '/';
    }
    return p;
}

// A fatal stop is announced on GDB's own stdout: it is outside the NDJSON
// channel and outside anything gdb.execute(to_string=True) captures inside the
// script, so the host is the only place that can see it. Windows wording is
// "Thread 1 received signal ...", elsewhere "Program received signal ...".
void noteFatalSignal(const std::string& text, TTrace& trace) {
    static const std::regex re(
        "(?:Program|Thread [0-9]+) (?:received|terminated with) signal ([A-Z0-9]+)");
    std::smatch m;
    if (!std::regex_search(text, m, re)) return;
    for (const auto& d : trace.diagnostics)
        if (d.kind == TDiagnostic::RuntimeError) return;  // already explained

    const std::string sig = m[1].str();
    std::string hint = "异常终止";
    if (sig == "SIGSEGV") hint = "段错误，通常是空指针/悬空指针解引用或数组越界";
    else if (sig == "SIGABRT") hint = "abort，通常是断言失败、未捕获异常或重复释放";
    else if (sig == "SIGFPE") hint = "算术错误，通常是整数除零";

    TDiagnostic d;
    d.kind = TDiagnostic::RuntimeError;
    d.message = "程序收到信号 " + sig + "（" + hint + "）。";
    // program_end carries line 0; the last real step is where it died.
    for (auto it = trace.steps.rbegin(); it != trace.steps.rend(); ++it) {
        if (it->line > 0) { d.line = it->line; break; }
    }
    trace.diagnostics.push_back(d);
}

// Directory holding a tool, so the child can find its runtime DLLs. Empty for a
// bare name resolved through PATH.
std::string toolDir(const std::string& tool) {
    if (tool.find('/') == std::string::npos && tool.find('\\') == std::string::npos)
        return {};
    return std::filesystem::path(tool).parent_path().string();
}

// Real toolchain path: g++ -g -O0 builds the user's program, then GDB drives it
// with a Python script. Nothing of the user's code runs inside this process.
class GdbCppBackend : public ITraceBackend {
public:
    explicit GdbCppBackend(const ToolchainConfig& cfg) : m_cfg(cfg) {}

    std::string name() const override { return "gdb_cpp"; }

    bool available(std::string* why) const override {
        if (m_cfg.gxx.empty()) {
            if (why) *why = "未找到 g++（可在设置中指定，或设置环境变量 DS_GXX）。";
            return false;
        }
        if (m_cfg.gdb.empty()) {
            if (why) *why = "未找到 gdb（可在设置中指定，或设置环境变量 DS_GDB）。";
            return false;
        }
        if (!std::filesystem::exists(scriptPath())) {
            if (why) *why = "缺少 GDB 追踪脚本: " + scriptPath();
            return false;
        }
        return true;
    }

    TTrace run(const RunRequest& req) override {
        TTrace trace;
        trace.language = "cpp";
        trace.backend = name();

        std::string why;
        if (!available(&why)) return unavailable(trace, why);
        if (req.language != "cpp") {
            return unavailable(trace, "GDB 后端只能执行 C++ 代码，请把语言切换为 C++ 或改用 Python 后端。");
        }

        RunWorkspace ws = createRunWorkspace(req);
        if (!ws.valid) {
            TDiagnostic d;
            d.kind = TDiagnostic::RuntimeError;
            d.message = ws.error;
            trace.diagnostics.push_back(d);
            return trace;
        }

#ifdef _WIN32
        const std::string exeName = "prog.exe";
#else
        const std::string exeName = "prog";
#endif
        std::string exePath = pathJoin(ws.dir, exeName);

        ProcessSpec compile;
        compile.argv = {m_cfg.gxx, "-g", "-O0", "-std=c++17", "-fno-omit-frame-pointer",
                        "main.cpp", "-o", exeName};
        compile.workDir = ws.dir;
        compile.timeoutMs = 60000;
        compile.prependPath = {toolDir(m_cfg.gxx)};
        ProcessResult built = runProcess(compile);

        if (!built.ok()) {
            TDiagnostic d;
            if (!parseCompilerError(built.stderrText, &d)) {
                d.kind = TDiagnostic::CompileError;
                d.message = built.spawnFailed ? ("无法启动 g++: " + built.errorMessage)
                            : built.timedOut ? "编译超时（60 秒）。"
                                             : "编译失败。";
            }
            std::string detail = built.stderrText;
            if (detail.size() > 4000) detail = detail.substr(0, 4000) + "\n...(已截断)";
            if (!detail.empty()) d.message += "\n" + detail;
            trace.diagnostics.push_back(d);
            return trace;  // keep the workspace so the user can inspect main.cpp
        }

        // Parameters travel in a sourced Python file, not in `-ex "py ..."`
        // strings: some GDB builds re-split quoted command-line arguments, which
        // silently drops the assignments. A file path is a single opaque argv.
        const std::string paramsPath = pathJoin(ws.dir, "ds_params.py");
        const std::string stdoutPath = forwardSlashes(pathJoin(ws.dir, "stdout.txt"));
        std::string params =
            "DS_SOURCE = '" + forwardSlashes(ws.sourcePath) + "'\n" +
            "DS_STDOUT = '" + stdoutPath + "'\n" +
            "DS_STEP_LIMIT = " + std::to_string(req.stepLimit) + "\n" +
            "DS_TIMEOUT_MS = " + std::to_string(req.timeoutMs) + "\n";
        std::string writeError;
        if (!writeTextFile(paramsPath, params, &writeError)) {
            TDiagnostic d;
            d.kind = TDiagnostic::RuntimeError;
            d.message = writeError;
            trace.diagnostics.push_back(d);
            return trace;
        }

        ProcessSpec debug;
        debug.argv = {m_cfg.gdb, "--batch", "--nx",
                      "-x", paramsPath, "-x", scriptPath(), exePath};
        debug.workDir = ws.dir;
        debug.timeoutMs = req.timeoutMs + 10000;  // host kill is the last resort
        debug.prependPath = {toolDir(m_cfg.gdb), toolDir(m_cfg.gxx)};

        ProcessResult res = runProcess(debug);
        collectTracerOutput(res, trace);
        noteFatalSignal(res.stdoutText, trace);
        if (trace.ok()) discardRunWorkspace(ws);
        return trace;
    }

private:
    static TTrace& unavailable(TTrace& trace, const std::string& why) {
        TDiagnostic d;
        d.kind = TDiagnostic::BackendUnavailable;
        d.message = why;
        trace.diagnostics.push_back(d);
        return trace;
    }

    std::string scriptPath() const { return pathJoin(m_cfg.tracerDir, "ds_trace.py"); }

    ToolchainConfig m_cfg;
};

}  // namespace

std::unique_ptr<ITraceBackend> makeGdbCppBackend(const ToolchainConfig& cfg) {
    return std::unique_ptr<ITraceBackend>(new GdbCppBackend(cfg));
}