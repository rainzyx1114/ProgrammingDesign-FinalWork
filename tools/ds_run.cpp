// Qt-free CLI: run one source file through a trace backend and emit the
// structured trace as JSON. Used by the tracer boundary tests, the golden
// recorder and anyone who wants a trace without opening the GUI.
//
// Usage:
//   ds_run <source-file> [--lang cpp|python] [--backend auto|gdb|python|interpreter|golden]
//          [--golden <trace.json>] [--out <path>] [--steps N] [--timeout MS]
//   ds_run --backend golden --golden <trace.json>      (no source file needed)
//
// Exit codes: 0 = trace without diagnostics, 1 = diagnostics present (the trace
// is still emitted, partial results included), 2 = usage / IO error.

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "toolchain_config.h"
#include "trace_backend.h"
#include "trace_json.h"
#include "trace_session.h"

namespace {

void usage()
{
    std::fprintf(stderr,
                 "usage: ds_run <source-file> [--lang cpp|python] "
                 "[--backend auto|gdb|python|interpreter|golden] "
                 "[--golden <trace.json>] [--out <path>] [--steps N] [--timeout MS]\n");
}

std::string readFile(const std::string& path, bool* ok)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        *ok = false;
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    *ok = true;
    return ss.str();
}

// A non-numeric or non-positive budget is a usage error, not a silent default:
// falling back would mask typos like --steps 2OOO.
int parsePositiveInt(const std::string& text, const char* name)
{
    errno = 0;
    char* end = nullptr;
    const long v = std::strtol(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0' || v <= 0 || v > INT_MAX) {
        std::fprintf(stderr, "invalid value for %s: %s\n", name, text.c_str());
        std::exit(2);
    }
    return static_cast<int>(v);
}

}  // namespace

int main(int argc, char** argv)
{
    std::string sourcePath, language, outPath, goldenPath;
    std::string backendArg = "auto";
    int steps = 2000;
    int timeoutMs = 15000;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", name);
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--lang") language = next("--lang");
        else if (a == "--backend") backendArg = next("--backend");
        else if (a == "--golden") goldenPath = next("--golden");
        else if (a == "--out") outPath = next("--out");
        else if (a == "--steps") steps = parsePositiveInt(next("--steps"), "--steps");
        else if (a == "--timeout") timeoutMs = parsePositiveInt(next("--timeout"), "--timeout");
        else if (a == "--help" || a == "-h") { usage(); return 0; }
        else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str());
            usage();
            return 2;
        } else if (sourcePath.empty()) sourcePath = a;
        else {
            std::fprintf(stderr, "unexpected argument: %s\n", a.c_str());
            return 2;
        }
    }

    BackendChoice choice = BackendChoice::Auto;
    if (backendArg == "gdb") choice = BackendChoice::GdbCpp;
    else if (backendArg == "python") choice = BackendChoice::PythonTracer;
    else if (backendArg == "interpreter") choice = BackendChoice::Interpreter;
    else if (backendArg == "golden") choice = BackendChoice::Golden;
    else if (backendArg != "auto") {
        std::fprintf(stderr, "unknown backend: %s\n", backendArg.c_str());
        return 2;
    }

    if (language.empty() && !sourcePath.empty()) {
        const size_t dot = sourcePath.find_last_of('.');
        language = (dot != std::string::npos && sourcePath.substr(dot) == ".py") ? "python" : "cpp";
    }
    if (language.empty()) language = "python";

    RunRequest req;
    req.language = language;
    req.stepLimit = steps;
    req.timeoutMs = timeoutMs;
    req.goldenPath = goldenPath;

    if (choice == BackendChoice::Golden) {
        if (goldenPath.empty()) {
            std::fprintf(stderr, "golden backend needs --golden <trace.json>\n");
            return 2;
        }
    } else {
        if (sourcePath.empty()) {
            usage();
            return 2;
        }
        bool ok = false;
        req.source = readFile(sourcePath, &ok);
        if (!ok) {
            std::fprintf(stderr, "cannot read source file: %s\n", sourcePath.c_str());
            return 2;
        }
    }

    TraceSession session;
    req.tools = session.tools();
    TTrace trace = session.run(req, choice);
    trace.classViews = session.classViews();

    const std::string json = trace_json::serializeTrace(trace);
    if (outPath.empty()) {
        std::cout << json << "\n";
    } else {
        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::fprintf(stderr, "cannot write output file: %s\n", outPath.c_str());
            return 2;
        }
        out << json << "\n";
    }
    std::fprintf(stderr, "backend=%s steps=%zu diagnostics=%zu\n",
                 session.lastBackendName().c_str(), trace.steps.size(),
                 trace.diagnostics.size());
    return trace.ok() ? 0 : 1;
}