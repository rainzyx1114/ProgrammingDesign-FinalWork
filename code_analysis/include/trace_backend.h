#ifndef TRACE_BACKEND_H
#define TRACE_BACKEND_H

// Backend interface shared by the three trace producers plus golden replay.
// Backends are Qt-free so they can be exercised from the CLI test target.

#include <memory>
#include <string>
#include <vector>

#include "toolchain_config.h"
#include "trace_model.h"
#include "visualization_data.h"

enum class BackendChoice {
    Auto,          // language default, falling back when a tool is missing
    GdbCpp,        // real g++ -g -O0 + GDB Python driver
    PythonTracer,  // real CPython + sys.settrace subprocess
    Interpreter,   // built-in hand-written interpreter (offline fallback)
    Golden         // replay a recorded trace JSON (no toolchain needed)
};

std::string backendName(BackendChoice c);

struct RunRequest {
    std::string source;
    std::string language;  // "cpp" | "python"
    std::string workDir;   // per-run scratch dir; created if empty
    int stepLimit = 2000;
    int timeoutMs = 15000;
    ToolchainConfig tools;
    std::string goldenPath;  // only for BackendChoice::Golden
};

class ITraceBackend {
public:
    virtual ~ITraceBackend() = default;
    virtual std::string name() const = 0;
    virtual bool available(std::string* why) const = 0;
    virtual TTrace run(const RunRequest& req) = 0;

    // Class definitions for the legacy class panel. Only the interpreter has a
    // class model; the debugger-backed paths leave this empty.
    virtual std::vector<ClassView> classViews() const { return {}; }
};

// Builds the backend for a choice, resolving Auto against tool availability.
// Never returns nullptr: an unavailable choice yields a backend whose run()
// reports a BackendUnavailable diagnostic, so the UI always has something to show.
std::unique_ptr<ITraceBackend> makeBackend(BackendChoice choice, const ToolchainConfig& cfg,
                                          const std::string& language = "cpp");

// Resolves Auto without constructing a backend.
BackendChoice resolveAuto(const std::string& language, const ToolchainConfig& cfg);

#endif  // TRACE_BACKEND_H