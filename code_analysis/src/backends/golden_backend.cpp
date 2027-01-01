#include "backend_support.h"
#include "trace_backend.h"
#include "trace_json.h"

namespace {

// Replays a trace recorded earlier and shipped with the repository, so a grader
// without g++/gdb/Python can still step through every example.
class GoldenBackend : public ITraceBackend {
public:
    std::string name() const override { return "golden"; }

    bool available(std::string*) const override { return true; }

    TTrace run(const RunRequest& req) override {
        TTrace trace;
        trace.backend = name();

        if (req.goldenPath.empty()) {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = "未指定回放文件。请在 examples/golden/ 中选择一个 .json 轨迹。";
            trace.diagnostics.push_back(d);
            return trace;
        }

        std::string text, error;
        if (!readTextFile(req.goldenPath, &text, &error)) {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = error;
            trace.diagnostics.push_back(d);
            return trace;
        }

        try {
            trace = trace_json::parseTraceFile(text);
        } catch (const std::exception& e) {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = std::string("回放文件不是有效的轨迹 JSON: ") + e.what();
            trace.diagnostics.push_back(d);
            return trace;
        }
        // The recorded backend name is kept: it describes how the trace was
        // produced, and keeping it makes replay byte-identical to the original.
        if (trace.backend.empty()) trace.backend = name();
        // A parse diagnostic already explains the problem; don't pile a
        // misleading "no steps" message on top of it.
        if (trace.steps.empty() && trace.diagnostics.empty()) {
            TDiagnostic d;
            d.kind = TDiagnostic::BackendUnavailable;
            d.message = "回放文件中没有任何步骤: " + req.goldenPath;
            trace.diagnostics.push_back(d);
        }
        return trace;
    }
};

}  // namespace

std::unique_ptr<ITraceBackend> makeGoldenBackend(const ToolchainConfig&) {
    return std::unique_ptr<ITraceBackend>(new GoldenBackend());
}