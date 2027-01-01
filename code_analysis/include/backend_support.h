#ifndef BACKEND_SUPPORT_H
#define BACKEND_SUPPORT_H

// Helpers shared by the trace backends: per-run scratch workspaces and the
// translation of a finished child process into trace diagnostics.

#include <string>

#include "process_runner.h"
#include "trace_backend.h"
#include "trace_model.h"

struct RunWorkspace {
    std::string dir;
    std::string sourcePath;
    bool valid = false;
    std::string error;
};

// Creates <repoRoot>/build/runs/<id>/ and writes the source under a fixed name
// (main.cpp / main.py). A fixed name keeps compiler diagnostics and GDB symtab
// matching independent of whatever the user called their file.
RunWorkspace createRunWorkspace(const RunRequest& req);

// Removes a successful run's workspace. Failed runs are kept for inspection.
void discardRunWorkspace(const RunWorkspace& ws);

std::string pathJoin(const std::string& a, const std::string& b);
bool writeTextFile(const std::string& path, const std::string& text, std::string* error);
bool readTextFile(const std::string& path, std::string* out, std::string* error);

// Feeds tracer stdout through the NDJSON collector and appends diagnostics for
// spawn failure, wall-clock kill, output caps and nonzero exit. Steps emitted
// before a kill are preserved.
void collectTracerOutput(const ProcessResult& res, TTrace& trace);

// Extracts "file:line:col: error: message" from compiler stderr.
// Returns false when no diagnostic line matched.
bool parseCompilerError(const std::string& stderrText, TDiagnostic* out);

#endif  // BACKEND_SUPPORT_H