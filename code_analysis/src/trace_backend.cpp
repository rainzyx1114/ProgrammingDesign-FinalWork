#include "trace_backend.h"

std::unique_ptr<ITraceBackend> makeGdbCppBackend(const ToolchainConfig& cfg);
std::unique_ptr<ITraceBackend> makePythonTracerBackend(const ToolchainConfig& cfg);
std::unique_ptr<ITraceBackend> makeInterpreterBackend(const ToolchainConfig& cfg);
std::unique_ptr<ITraceBackend> makeGoldenBackend(const ToolchainConfig& cfg);

std::string backendName(BackendChoice c) {
    switch (c) {
        case BackendChoice::Auto: return "auto";
        case BackendChoice::GdbCpp: return "gdb_cpp";
        case BackendChoice::PythonTracer: return "python_tracer";
        case BackendChoice::Interpreter: return "interpreter";
        case BackendChoice::Golden: return "golden";
    }
    return "auto";
}

BackendChoice resolveAuto(const std::string& language, const ToolchainConfig& cfg) {
    BackendAvailability avail = probeAvailability(cfg);
    if (language == "python") {
        return avail.pythonTracer ? BackendChoice::PythonTracer : BackendChoice::Golden;
    }
    if (avail.gdbCpp) return BackendChoice::GdbCpp;
    return BackendChoice::Interpreter;
}

std::unique_ptr<ITraceBackend> makeBackend(BackendChoice choice, const ToolchainConfig& cfg,
                                          const std::string& language) {
    if (choice == BackendChoice::Auto) choice = resolveAuto(language, cfg);
    switch (choice) {
        case BackendChoice::GdbCpp: return makeGdbCppBackend(cfg);
        case BackendChoice::PythonTracer: return makePythonTracerBackend(cfg);
        case BackendChoice::Interpreter: return makeInterpreterBackend(cfg);
        case BackendChoice::Golden: return makeGoldenBackend(cfg);
        case BackendChoice::Auto: break;
    }
    return makeInterpreterBackend(cfg);
}