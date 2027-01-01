#include "ai_analyzer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include <nlohmann/json.hpp>

#include "process_runner.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#else
#include <unistd.h>
#endif

namespace nj = nlohmann;

namespace {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' ||
                                s[start] == '\n' || s[start] == '\r'))
        ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' ||
                           s[end - 1] == '\n' || s[end - 1] == '\r'))
        --end;
    return s.substr(start, end - start);
}

std::string stripFences(std::string s) {
    s = trim(s);
    if (s.compare(0, 7, "```json") == 0) s = s.substr(7);
    else if (s.compare(0, 3, "```") == 0) s = s.substr(3);
    if (s.size() >= 3 && s.compare(s.size() - 3, 3, "```") == 0)
        s = s.substr(0, s.size() - 3);
    return trim(s);
}

std::string jsonGetString(const nj::json& obj, const char* key) {
    auto it = obj.find(key);
    if (it != obj.end() && it->is_string()) return it->get<std::string>();
    return std::string();
}

// Pulls a human-readable message out of an OpenAI-style {"error": {...}} body.
std::string apiErrorMessage(const nj::json& doc) {
    auto it = doc.find("error");
    if (it == doc.end()) return std::string();
    if (it->is_string()) return it->get<std::string>();
    if (it->is_object()) {
        std::string msg = jsonGetString(*it, "message");
        if (!msg.empty()) return msg;
    }
    return it->dump();
}

#ifdef _WIN32

struct UrlParts {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTP_PORT;
    bool ssl = false;
};

std::wstring toWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

bool parseUrl(const std::string& url, UrlParts& out) {
    std::string u = url;
    if (u.compare(0, 8, "https://") == 0) {
        out.ssl = true;
        out.port = INTERNET_DEFAULT_HTTPS_PORT;
        u = u.substr(8);
    } else if (u.compare(0, 7, "http://") == 0) {
        u = u.substr(7);
    } else {
        return false;
    }
    size_t slash = u.find('/');
    std::string hostPort = slash == std::string::npos ? u : u.substr(0, slash);
    out.path = slash == std::string::npos ? L"/" : toWide(u.substr(slash));
    size_t colon = hostPort.rfind(':');
    if (colon != std::string::npos) {
        out.port = static_cast<INTERNET_PORT>(std::stoi(hostPort.substr(colon + 1)));
        hostPort = hostPort.substr(0, colon);
    }
    out.host = toWide(hostPort);
    return !out.host.empty();
}

#endif  // _WIN32 (URL helpers)

}  // namespace

#ifdef _WIN32

AIAnalyzer::ChatResponse AIAnalyzer::postPlatform(const std::string& url,
                                                  const std::string& apiKey,
                                                  const std::string& body) {
    AIAnalyzer::ChatResponse out;
    UrlParts urlParts;
    if (!parseUrl(url, urlParts)) {
        out.error = "无效的 API 端点 URL：" + url;
        return out;
    }

    HINTERNET hSession = WinHttpOpen(L"DS-CodeAnalyzer/2.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        out.error = "WinHttpOpen 失败";
        return out;
    }
    // resolve / connect / send / receive
    WinHttpSetTimeouts(hSession, 10000, 10000, 30000, 60000);

    HINTERNET hConnect = WinHttpConnect(hSession, urlParts.host.c_str(), urlParts.port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        out.error = "无法连接到 API 服务器";
        return out;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", urlParts.path.c_str(),
                                            nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            urlParts.ssl ? WINHTTP_FLAG_SECURE : 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        out.error = "WinHttpOpenRequest 失败";
        return out;
    }

    {
        std::lock_guard<std::mutex> lk(m_handleMutex);
        m_activeRequest = hRequest;
    }

    // Closing the request handle from this thread aborts the blocking call on
    // the worker thread — that is the documented WinHTTP cancellation mechanism.
    std::atomic<bool> done{false};
    std::thread monitor([&]() {
        while (!done.load()) {
            if (m_cancel.load()) {
                std::lock_guard<std::mutex> lk(m_handleMutex);
                if (m_activeRequest) {
                    WinHttpCloseHandle(static_cast<HINTERNET>(m_activeRequest));
                    m_activeRequest = nullptr;
                }
                break;
            }
            Sleep(50);
        }
    });

    auto finish = [&](bool requestHandleStillOurs) {
        done.store(true);
        monitor.join();
        {
            std::lock_guard<std::mutex> lk(m_handleMutex);
            m_activeRequest = nullptr;
        }
        if (requestHandleStillOurs) WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
    };

    std::wstring headers = L"Content-Type: application/json\r\n" +
                           toWide("Authorization: Bearer " + apiKey) + L"\r\n";
    WinHttpAddRequestHeaders(hRequest, headers.c_str(), static_cast<DWORD>(-1),
                             WINHTTP_ADDREQ_FLAG_ADD);

    BOOL sent = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   const_cast<char*>(body.data()),
                                   static_cast<DWORD>(body.size()),
                                   static_cast<DWORD>(body.size()), 0);
    if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err = GetLastError();
        bool cancelled = m_cancel.load();
        bool stillOurs;
        {
            std::lock_guard<std::mutex> lk(m_handleMutex);
            stillOurs = m_activeRequest == hRequest;
        }
        finish(stillOurs);
        if (cancelled) {
            out.cancelled = true;
        } else if (err == ERROR_WINHTTP_TIMEOUT) {
            out.error = "请求超时（连接 10 秒 / 接收 60 秒）。请检查网络或稍后重试。";
        } else {
            out.error = "HTTP 请求失败（WinHTTP 错误 " + std::to_string(err) + "）";
        }
        return out;
    }

    DWORD status = 0;
    DWORD size = sizeof(status);
    DWORD index = 0;
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, &index);
    out.status = static_cast<int>(status);

    char buffer[4096];
    DWORD bytesRead = 0;
    BOOL readOk = TRUE;
    while (readOk) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &available)) break;
        if (available == 0) break;
        DWORD toRead = available < sizeof(buffer) ? available : sizeof(buffer);
        readOk = WinHttpReadData(hRequest, buffer, toRead, &bytesRead);
        if (readOk && bytesRead > 0) out.body.append(buffer, bytesRead);
        if (m_cancel.load()) break;
    }

    bool stillOurs;
    {
        std::lock_guard<std::mutex> lk(m_handleMutex);
        stillOurs = m_activeRequest == hRequest;
    }
    finish(stillOurs);

    if (m_cancel.load()) {
        out.cancelled = true;
        out.body.clear();
    }
    return out;
}

#else

AIAnalyzer::ChatResponse AIAnalyzer::postPlatform(const std::string& url,
                                                  const std::string& apiKey,
                                                  const std::string& body) {
    AIAnalyzer::ChatResponse out;

    // The request body goes into a private temp file; the Authorization header
    // goes into curl's stdin config, so the key never appears in argv (where
    // any local user could read it from /proc/<pid>/cmdline).
    std::string pattern =
        (std::filesystem::temp_directory_path() / "ds_ai_body_XXXXXX").string();
    std::vector<char> tmpl(pattern.begin(), pattern.end());
    tmpl.push_back('\0');
    int fd = mkstemp(tmpl.data());
    if (fd < 0) {
        out.error = "无法创建临时请求文件";
        return out;
    }
    std::string bodyPath = tmpl.data();
    ssize_t written = write(fd, body.data(), body.size());
    close(fd);
    if (written != static_cast<ssize_t>(body.size())) {
        unlink(bodyPath.c_str());
        out.error = "写入临时请求文件失败";
        return out;
    }

    ProcessSpec spec;
    spec.argv = {"curl", "-sS", "-X", "POST", url,
                 "--config", "-",
                 "--data-binary", "@" + bodyPath,
                 "-w", "\n%{http_code}",
                 "--connect-timeout", "10",
                 "--max-time", "60"};
    spec.stdinText = "header = \"Content-Type: application/json\"\n"
                     "header = \"Authorization: Bearer " + apiKey + "\"\n";
    spec.cancelFlag = &m_cancel;
    spec.timeoutMs = 70000;
    spec.maxOutputBytes = 16 * 1024 * 1024;
    ProcessResult r = runProcess(spec);
    unlink(bodyPath.c_str());

    if (r.cancelled) {
        out.cancelled = true;
        return out;
    }
    if (r.spawnFailed) {
        out.error = "无法启动 curl（" + r.errorMessage + "）。POSIX 平台需要安装 curl。";
        return out;
    }
    if (r.timedOut) {
        out.error = "请求超时（60 秒）。请检查网络或稍后重试。";
        return out;
    }
    if (r.exitCode != 0) {
        out.error = "curl 失败（退出码 " + std::to_string(r.exitCode) + "）：" +
                    trim(r.stderrText);
        return out;
    }

    // -w appends "\n<status>" after the body.
    const std::string& text = r.stdoutText;
    size_t lastNl = text.rfind('\n');
    if (lastNl != std::string::npos && lastNl + 1 < text.size()) {
        out.status = std::atoi(text.c_str() + lastNl + 1);
        out.body = text.substr(0, lastNl);
    } else {
        out.body = text;
    }
    return out;
}

#endif  // _WIN32 (transport)

AIAnalyzer::AIAnalyzer()
    : apiEndpoint("https://api.openai.com/v1/chat/completions"),
      model("gpt-4o"),
      configured(false) {}

void AIAnalyzer::setAPIKey(const std::string& key) {
    apiKey = key;
    configured = !key.empty();
}

void AIAnalyzer::setEndpoint(const std::string& endpoint) {
    if (!endpoint.empty()) apiEndpoint = endpoint;
}

void AIAnalyzer::setModel(const std::string& m) {
    if (!m.empty()) model = m;
}

void AIAnalyzer::cancel() {
    // Windows: the monitor thread inside postPlatform notices the flag and
    // closes the active WinHTTP handle. POSIX: runProcess polls the same flag
    // and kills the curl child.
    m_cancel.store(true);
}

AIAnalyzer::ChatResponse AIAnalyzer::callChatAPI(
    const std::vector<std::pair<std::string, std::string>>& messages) {
    m_cancel.store(false);

    const std::string systemMsg =
        "You are an expert programming teacher who analyses C/C++ and Python code. "
        "You explain what the code does, identify bugs, suggest improvements, "
        "and highlight data-structure / OOP / language concepts. "
        "When an execution context is provided, it comes from a real debugger or "
        "tracer: ground every claim in it, quote the real line numbers and variable "
        "names it contains, and say so explicitly when something is uncertain. "
        "Never invent variables, values or line numbers that are not in the context. "
        "Always respond in the following JSON format exactly — do NOT include markdown fences or extra text:\n"
        "{\n"
        "  \"explanation\": \"...high level overview...\",\n"
        "  \"stepByStep\": \"...detailed step-by-step walkthrough...\",\n"
        "  \"suggestions\": \"...improvement ideas...\",\n"
        "  \"potentialBugs\": \"...bugs or issues found...\",\n"
        "  \"concepts\": \"...data structures / OOP / language concepts demonstrated...\"\n"
        "}\n"
        "Use proper JSON escaping for quotes and newlines inside string values.";

    nj::json req;
    req["model"] = model;
    req["temperature"] = 0.3;
    req["messages"] = nj::json::array();
    req["messages"].push_back({{"role", "system"}, {"content", systemMsg}});
    for (const auto& msg : messages)
        req["messages"].push_back({{"role", msg.first}, {"content", msg.second}});
    const std::string payload = req.dump();

    ChatResponse resp = postPlatform(apiEndpoint, apiKey, payload);

    if (resp.cancelled) return resp;
    if (!resp.error.empty()) return resp;
    if (resp.status != 200) {
        std::string detail;
        nj::json doc = nj::json::parse(resp.body, nullptr, false);
        if (!doc.is_discarded()) detail = apiErrorMessage(doc);
        if (detail.empty()) {
            const std::string body = trim(resp.body);
            size_t cut = std::min<size_t>(300, body.size());
            while (cut > 0 && cut < body.size() &&
                   (static_cast<unsigned char>(body[cut]) & 0xC0) == 0x80)
                --cut;  // never split a UTF-8 character
            detail = body.substr(0, cut);
        }
        resp.error = "API 返回 HTTP " + std::to_string(resp.status) +
                     (detail.empty() ? "" : "：" + detail);
        if (resp.status == 401 || resp.status == 403)
            resp.error += "（请检查 API Key 是否正确、是否有该模型的访问权限）";
        return resp;
    }
    if (trim(resp.body).empty())
        resp.error = "API 返回了空响应。请检查 API Key、端点与网络连接。";
    return resp;
}

std::string AIAnalyzer::buildPrompt(const std::string& sourceCode,
                                    const std::string& extraContext) const {
    std::ostringstream prompt;
    prompt << "请分析以下代码，给出完整的中文教学讲解。\n\n";
    prompt << "=== 源代码 ===\n" << sourceCode << "\n\n";
    if (!extraContext.empty()) {
        prompt << "=== 真实执行上下文（由调试器/跟踪器采集，讲解必须以此为准）===\n"
               << extraContext << "\n\n";
    }
    prompt << "基于以上信息，给出包含 explanation、stepByStep、suggestions、"
              "potentialBugs、concepts 五个字段的 JSON 响应。"
              "stepByStep 必须引用上下文中真实出现的行号与变量名。";
    return prompt.str();
}

AIAnalysisResult AIAnalyzer::parseResponse(const std::string& raw, bool allowPlainText) {
    AIAnalysisResult result;
    result.rawResponse = raw;

    const std::string text = trim(raw);
    if (text.empty()) {
        result.errorMessage = "Empty response from AI API";
        return result;
    }

    // The body may be an OpenAI wrapper, an API error object, or bare JSON.
    std::string inner = text;
    nj::json outer = nj::json::parse(text, nullptr, false);
    if (!outer.is_discarded() && outer.is_object()) {
        const std::string apiErr = apiErrorMessage(outer);
        if (!apiErr.empty()) {
            result.errorMessage = "API 错误：" + apiErr;
            return result;
        }
        auto choices = outer.find("choices");
        if (choices != outer.end() && choices->is_array() && !choices->empty()) {
            const auto& msg = (*choices)[0].value("message", nj::json::object());
            inner = jsonGetString(msg, "content");
        }
    }

    inner = stripFences(inner);
    nj::json doc = nj::json::parse(inner, nullptr, false);
    if (!doc.is_discarded() && doc.is_object()) {
        result.explanation = jsonGetString(doc, "explanation");
        result.stepByStep = jsonGetString(doc, "stepByStep");
        result.suggestions = jsonGetString(doc, "suggestions");
        result.potentialBugs = jsonGetString(doc, "potentialBugs");
        result.concepts = jsonGetString(doc, "concepts");
        if (!result.explanation.empty() || !result.stepByStep.empty()) {
            result.success = true;
            return result;
        }
    }

    if (allowPlainText) {
        result.success = true;
        result.explanation = inner;
        return result;
    }

    result.errorMessage = "Could not parse AI response JSON. Raw response:\n" + raw;
    return result;
}

AIAnalysisResult AIAnalyzer::analyze(const std::string& sourceCode,
                                     const std::string& extraContext) {
    AIAnalysisResult result;
    if (!configured) {
        result.errorMessage =
            "API key not set.  Use --api-key to provide your key, or run in MANUAL mode.";
        return result;
    }

    conversationHistory.clear();
    const std::string prompt = buildPrompt(sourceCode, extraContext);
    std::vector<std::pair<std::string, std::string>> messages{{"user", prompt}};

    ChatResponse resp = callChatAPI(messages);
    if (resp.cancelled) {
        result.cancelled = true;
        result.errorMessage = "请求已取消。";
        return result;
    }
    if (!resp.error.empty()) {
        result.errorMessage = resp.error;
        return result;
    }

    result = parseResponse(resp.body);
    conversationHistory.push_back({"user", prompt});
    if (result.success)
        conversationHistory.push_back({"assistant", result.rawResponse});
    return result;
}

AIAnalysisResult AIAnalyzer::askFollowUp(const std::string& question) {
    AIAnalysisResult result;
    if (!configured) {
        result.errorMessage = "API key not set.";
        return result;
    }
    if (conversationHistory.empty()) {
        result.errorMessage = "No active analysis session. Call analyze() first.";
        return result;
    }

    std::vector<std::pair<std::string, std::string>> messages = conversationHistory;
    messages.push_back({"user",
        "This is a follow-up question. Please answer naturally in plain text "
        "without requiring any special JSON format.\n\n" + question});

    ChatResponse resp = callChatAPI(messages);
    if (resp.cancelled) {
        result.cancelled = true;
        result.errorMessage = "请求已取消。";
        return result;
    }
    if (!resp.error.empty()) {
        result.errorMessage = resp.error;
        return result;
    }

    result = parseResponse(resp.body, true);
    if (result.success) {
        conversationHistory.push_back({"user", question});
        conversationHistory.push_back({"assistant", result.rawResponse});
    }
    return result;
}