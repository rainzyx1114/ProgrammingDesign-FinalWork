#include <filesystem>

#include "backend_support.h"
#include "process_runner.h"
#include "trace_backend.h"

namespace {

class PythonTracerBackend : public ITraceBackend {
public:
    explicit PythonTracerBackend(const ToolchainConfig& cfg) : m_cfg(cfg) {}

    std::string name() const override { return "python_tracer"; }

    bool available(std::string* why) const override {
        if (m_cfg.python.empty()) {
            if (why) *why = "未找到 Python 解释器（可在设置中指定，或设置环境变量 DS_PYTHON）。";
            return false;
        }
        if (!std::filesystem::exists(scriptPath())) {
            if (why) *why = "缺少追踪脚本: " + scriptPath();
            return false;
        }
        return true;
    }

    TTrace run(const RunRequest& req) override {
        TTrace trace;
        trace.language = "python";
        trace.backend = name();

        std::string why;
        if (!available(&why)) {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = why;
            trace.diagnostics.push_back(d);
            return trace;
        }
        if (req.language != "python") {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = "Python 追踪后端只能执行 Python 代码，请把语言切换为 Python 或改用 C++ 后端。";
            trace.diagnostics.push_back(d);
            return trace;
        }

        RunWorkspace ws = createRunWorkspace(req);
        if (!ws.valid) {
            TDiagnostic d;
            d.kind = TDiagnostic::RuntimeError;
            d.message = ws.error;
            trace.diagnostics.push_back(d);
            return trace;
        }

        ProcessSpec spec;
        spec.argv = {m_cfg.python, scriptPath(), ws.sourcePath,
                     "--step-limit", std::to_string(req.stepLimit),
                     "--timeout-ms", std::to_string(req.timeoutMs)};
        spec.workDir = ws.dir;
        // The tracer enforces its own budget and exits cleanly; the host kill is
        // a last resort, so it gets a grace period on top.
        spec.timeoutMs = req.timeoutMs + 5000;

        ProcessResult res = runProcess(spec);
        collectTracerOutput(res, trace);
        if (trace.ok()) discardRunWorkspace(ws);
        return trace;
    }

private:
    std::string scriptPath() const {
        return pathJoin(m_cfg.tracerDir, "python_tracer.py");
    }

    ToolchainConfig m_cfg;
};

}  // namespace

std::unique_ptr<ITraceBackend> makePythonTracerBackend(const ToolchainConfig& cfg) {
    return std::unique_ptr<ITraceBackend>(new PythonTracerBackend(cfg));
}