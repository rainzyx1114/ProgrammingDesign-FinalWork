#include "trace_session.h"

#include "structure_infer.h"
#include "trace_adapter.h"

TraceSession::TraceSession() {
    m_tools = ToolchainConfig::load(std::string());
    applyAiConfig();
}

TraceSession::TraceSession(const ToolchainConfig& cfg) : m_tools(cfg) {
    applyAiConfig();
}

void TraceSession::setTools(const ToolchainConfig& cfg) {
    m_tools = cfg;
    applyAiConfig();
}

void TraceSession::applyAiConfig() {
    m_ai.setAPIKey(m_tools.apiKey);
    m_ai.setEndpoint(m_tools.apiEndpoint);
    m_ai.setModel(m_tools.apiModel);
}

BackendAvailability TraceSession::availability() const {
    return probeAvailability(m_tools);
}

TTrace TraceSession::run(RunRequest req, BackendChoice choice) {
    if (req.tools.repoRoot.empty()) req.tools = m_tools;
    m_choice = choice;

    auto backend = makeBackend(choice, req.tools, req.language);
    m_backendName = backend->name();
    m_trace = backend->run(req);
    infer::annotateTrace(m_trace);
    m_classViews = backend->classViews();
    m_legacy = trace_adapter::toLegacyTrace(m_trace);
    return m_trace;
}