// Offline replay of the AI evaluation fixtures (tests/ai_eval/cases/*.json).
//
// Each fixture is a recorded-style request/response pair. The runner feeds the
// response through the real AIAnalyzer::parseResponse and checks:
//   * parse success/failure matches the expectation,
//   * error messages contain the expected text (401 / timeout / malformed),
//   * required fields are non-empty,
//   * grounding: every identifier and 第N行 line number quoted in stepByStep
//     must actually appear in the request's source + context. The hallucination
//     probe expects this check to FAIL on the response (grounded=false).
//
// No network, no API key: reviewers can reproduce the whole evaluation with
//     ai_eval tests/ai_eval/cases

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ai_analyzer.h"

namespace fs = std::filesystem;
namespace nj = nlohmann;

namespace {

std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::string> identifiers(const std::string& text) {
    std::vector<std::string> out;
    static const std::regex re("[A-Za-z_][A-Za-z0-9_]+");
    for (auto it = std::sregex_iterator(text.begin(), text.end(), re);
         it != std::sregex_iterator(); ++it)
        out.push_back(it->str());
    return out;
}

std::vector<int> quotedLines(const std::string& text) {
    std::vector<int> out;
    // UTF-8 literal 第 ... 行
    static const std::regex re("\xe7\xac\xac\\s*([0-9]+)\\s*\xe8\xa1\x8c");
    for (auto it = std::sregex_iterator(text.begin(), text.end(), re);
         it != std::sregex_iterator(); ++it)
        out.push_back(std::stoi((*it)[1].str()));
    return out;
}

bool runCase(const fs::path& path, std::string& why) {
    nj::json case_ = nj::json::parse(readFile(path), nullptr, false);
    if (case_.is_discarded()) {
        why = "fixture itself is not valid JSON";
        return false;
    }

    const std::string response = case_.value("response", "");
    const bool allowPlainText = case_.value("allowPlainText", false);
    const nj::json expect = case_.value("expect", nj::json::object());
    const nj::json request = case_.value("request", nj::json::object());
    const std::string groundedIn =
        request.value("source", "") + "\n" + request.value("context", "");

    const AIAnalysisResult result = AIAnalyzer::parseResponse(response, allowPlainText);

    const bool wantSuccess = expect.value("parseSuccess", true);
    if (result.success != wantSuccess) {
        why = "parseSuccess=" + std::to_string(result.success) +
              ", expected " + std::to_string(wantSuccess) +
              (result.errorMessage.empty() ? "" : " (" + result.errorMessage.substr(0, 120) + ")");
        return false;
    }

    if (expect.contains("errorContains")) {
        const std::string needle = expect["errorContains"].get<std::string>();
        if (result.errorMessage.find(needle) == std::string::npos) {
            why = "errorMessage lacks '" + needle + "': " + result.errorMessage.substr(0, 120);
            return false;
        }
    }

    if (expect.contains("fieldNonEmpty")) {
        for (const auto& f : expect["fieldNonEmpty"]) {
            const std::string field = f.get<std::string>();
            std::string value;
            if (field == "explanation") value = result.explanation;
            else if (field == "stepByStep") value = result.stepByStep;
            else if (field == "suggestions") value = result.suggestions;
            else if (field == "potentialBugs") value = result.potentialBugs;
            else if (field == "concepts") value = result.concepts;
            if (value.empty()) {
                why = "field '" + field + "' is empty";
                return false;
            }
        }
    }

    if (expect.contains("grounded")) {
        const bool wantGrounded = expect["grounded"].get<bool>();
        std::vector<std::string> ungrounded;
        for (const auto& id : identifiers(result.stepByStep))
            if (groundedIn.find(id) == std::string::npos) ungrounded.push_back(id);
        for (int line : quotedLines(result.stepByStep)) {
            const std::string needle = "\xe7\xac\xac" + std::to_string(line) + "\xe8\xa1\x8c";
            if (groundedIn.find(needle) == std::string::npos)
                ungrounded.push_back("第" + std::to_string(line) + "行");
        }
        const bool isGrounded = ungrounded.empty();
        if (isGrounded != wantGrounded) {
            std::string list;
            for (const auto& u : ungrounded) list += u + " ";
            why = "grounded=" + std::to_string(isGrounded) + ", expected " +
                  std::to_string(wantGrounded) + "; ungrounded tokens: " + list;
            return false;
        }
    }

    return true;
}

}  // namespace

int main(int argc, char** argv) {
    const fs::path dir = argc > 1 ? argv[1] : fs::path("tests/ai_eval/cases");
    if (!fs::is_directory(dir)) {
        std::cerr << "cases directory not found: " << dir.string() << "\n";
        return 2;
    }
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir))
        if (entry.path().extension() == ".json") files.push_back(entry.path());
    std::sort(files.begin(), files.end());

    int passed = 0;
    for (const auto& f : files) {
        std::string why;
        const bool ok = runCase(f, why);
        std::cout << (ok ? "PASS " : "FAIL ") << f.stem().string();
        if (!ok) std::cout << " — " << why;
        std::cout << "\n";
        if (ok) ++passed;
    }
    std::cout << passed << "/" << files.size() << " ai_eval cases passed\n";
    return passed == static_cast<int>(files.size()) ? 0 : 1;
}