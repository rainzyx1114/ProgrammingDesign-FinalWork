#ifndef AI_ANALYZER_H
#define AI_ANALYZER_H

// OpenAI-compatible chat client used for the teaching assistant.
//
// Qt-free on purpose (the CLI test target and the ai_eval replay link it).
// JSON is handled by nlohmann/json so \uXXXX escapes decode correctly — the
// previous hand-rolled parser left Chinese text as literal escape sequences.
//
// Transport hardening:
//   * HTTP status is checked; a 401 body is reported as an error, not analysis.
//   * WinHTTP gets explicit timeouts; POSIX curl gets --connect-timeout/--max-time.
//   * On POSIX the API key travels through `curl --config -` on stdin, never argv.
//   * cancel() really aborts the in-flight request (closes the WinHTTP handle /
//     kills the curl child) instead of merely ignoring its result.

#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

enum class AnalysisMode {
    MANUAL,        // Existing hand-built static + execution analysis
    AI_TEACHING    // AI-powered detailed teaching, using user's own API key
};

struct AIAnalysisResult {
    bool success = false;
    bool cancelled = false;          // true when the user stopped the request
    std::string rawResponse;         // Full text response from the AI
    std::string explanation;         // General explanation of what the code does
    std::string stepByStep;          // Step-by-step execution walkthrough
    std::string suggestions;         // Improvement suggestions
    std::string potentialBugs;       // Identified issues / bugs
    std::string concepts;            // OOP / language concepts demonstrated
    std::string errorMessage;        // Non-empty if something went wrong
};

class AIAnalyzer {
public:
    AIAnalyzer();

    // Configuration — call before analyze()
    void setAPIKey(const std::string& key);
    void setEndpoint(const std::string& endpoint);
    void setModel(const std::string& model);

    bool isConfigured() const { return configured; }
    const std::string& getModel() const { return model; }

    // Starts a new conversation. extraContext is the grounded execution context
    // produced by ai_context_builder (real trace, diagnostics, notebook hits);
    // it may be empty for callers that only have source code.
    AIAnalysisResult analyze(const std::string& sourceCode,
                             const std::string& extraContext = std::string());

    // Continues the existing conversation; plain-text answers are accepted.
    AIAnalysisResult askFollowUp(const std::string& question);

    // Aborts the in-flight HTTP request, if any. Safe to call from the UI thread.
    void cancel();

    // Public for the offline ai_eval replay: parses a raw chat-completions body
    // (OpenAI wrapper, bare teaching JSON, or an API error object).
    static AIAnalysisResult parseResponse(const std::string& raw,
                                          bool allowPlainText = false);

private:
    struct ChatResponse {
        int status = 0;
        std::string body;
        std::string error;      // transport-level failure (timeout, HTTP, spawn)
        bool cancelled = false;
    };

    std::string buildPrompt(const std::string& sourceCode,
                            const std::string& extraContext) const;
    ChatResponse callChatAPI(const std::vector<std::pair<std::string, std::string>>& messages);

    // Platform transport: WinHTTP on Windows, curl subprocess on POSIX.
    ChatResponse postPlatform(const std::string& url, const std::string& apiKey,
                              const std::string& body);

    std::string apiKey;
    std::string apiEndpoint;
    std::string model;
    bool configured = false;

    std::vector<std::pair<std::string, std::string>> conversationHistory;

    std::atomic<bool> m_cancel{false};
#ifdef _WIN32
    // The monitor thread closes this handle to abort a blocking WinHTTP call.
    std::mutex m_handleMutex;
    void* m_activeRequest = nullptr;  // HINTERNET, guarded by m_handleMutex
#endif
};

#endif  // AI_ANALYZER_H