#ifndef TRACE_SESSION_H
#define TRACE_SESSION_H

// Facade the UI talks to. Picks a backend, runs it, and keeps both views of the
// result: the structured v2 trace for the graphics panel and the legacy
// string-flattened trace for the existing table panels.
//
// Qt-free on purpose so the CLI test target can drive a whole session. The UI
// wraps run() in QtConcurrent + QFutureWatcher.
//
// It also owns the single AIAnalyzer instance. Previously the window and the
// CodeAnalyzer each held their own, so changing the API key in the dialog could
// leave the two out of sync.

#include <string>
#include <vector>

#include "ai_analyzer.h"
#include "toolchain_config.h"
#include "trace_backend.h"
#include "trace_model.h"
#include "visualization_data.h"

class TraceSession {
public:
    TraceSession();
    explicit TraceSession(const ToolchainConfig& cfg);
    ~TraceSession() { m_ai.cancel(); }

    void setTools(const ToolchainConfig& cfg);
    const ToolchainConfig& tools() const { return m_tools; }
    BackendAvailability availability() const;

    // Synchronous. Blocks until the backend finishes; call from a worker thread.
    TTrace run(RunRequest req, BackendChoice choice);

    const TTrace& trace() const { return m_trace; }
    const std::vector<Stepsnapshot>& legacyTrace() const { return m_legacy; }
    const std::vector<ClassView>& classViews() const { return m_classViews; }
    BackendChoice lastChoice() const { return m_choice; }
    const std::string& lastBackendName() const { return m_backendName; }

    AIAnalyzer& ai() { return m_ai; }
    void applyAiConfig();

private:
    ToolchainConfig m_tools;
    TTrace m_trace;
    std::vector<Stepsnapshot> m_legacy;
    std::vector<ClassView> m_classViews;
    BackendChoice m_choice = BackendChoice::Auto;
    std::string m_backendName;
    AIAnalyzer m_ai;
};

#endif  // TRACE_SESSION_H