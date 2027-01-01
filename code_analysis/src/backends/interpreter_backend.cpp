#include "analyzer.h"
#include "trace_adapter.h"
#include "trace_backend.h"

namespace {

// Offline fallback: the project's own hand-written C-like interpreter. It needs
// no external toolchain, but only covers a subset of C++ (see docs).
class InterpreterBackend : public ITraceBackend {
public:
    std::string name() const override { return "interpreter"; }

    bool available(std::string*) const override { return true; }

    std::vector<ClassView> classViews() const override { return m_classViews; }

    TTrace run(const RunRequest& req) override {
        TTrace trace;
        trace.language = "cpp";
        trace.backend = name();

        if (req.language != "cpp") {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = "内置解释器只支持 C++ 子集，无法执行 Python 代码。";
            trace.diagnostics.push_back(d);
            return trace;
        }

        CodeAnalyzer analyzer;
        analyzer.setStepBudget(req.stepLimit);
        if (!analyzer.loadCode(req.source)) {
            TDiagnostic d;
            d.kind = TDiagnostic::CompileError;
            d.message = "内置解释器无法解析这段代码。它只覆盖 C++ 的一个子集"
                        "（不支持 #include、模板、STL、++/-- 等）。"
                        "请改用 GDB 后端，或简化代码。";
            trace.diagnostics.push_back(d);
            return trace;
        }

        std::string runtimeError;
        try {
            analyzer.start();
        } catch (const std::exception& e) {
            runtimeError = e.what();
        }
        m_classViews = analyzer.getAllClassViews();
        trace = trace_adapter::fromLegacyTrace(analyzer.getExecutionTrace(), "cpp", name());
        if (!runtimeError.empty()) {
            TDiagnostic d;
            d.kind = TDiagnostic::RuntimeError;
            d.message = "运行时错误：" + runtimeError;
            trace.diagnostics.push_back(d);
        }

        if (analyzer.hitStepBudget()) {
            TDiagnostic d;
            d.kind = TDiagnostic::StepLimit;
            d.message = "已达到步数上限 " + std::to_string(req.stepLimit) +
                        "，执行被中止。已保留中止前的步骤（可能存在死循环）。";
            trace.diagnostics.push_back(d);
        }
        if (trace.steps.empty()) {
            TDiagnostic d;
            d.kind = TDiagnostic::RuntimeError;
            d.message = "解释器没有产生任何执行步骤。";
            trace.diagnostics.push_back(d);
        }
        return trace;
    }

private:
    std::vector<ClassView> m_classViews;
};

}  // namespace

std::unique_ptr<ITraceBackend> makeInterpreterBackend(const ToolchainConfig&) {
    return std::unique_ptr<ITraceBackend>(new InterpreterBackend());
}