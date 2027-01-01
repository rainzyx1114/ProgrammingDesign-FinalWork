#include "ai_retrieval.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>

namespace ai_retrieval {

namespace {

bool isCjk(uint32_t cp) { return cp >= 0x4E00 && cp <= 0x9FFF; }

std::string encodeUtf8(uint32_t cp) {
    std::string s;
    if (cp < 0x80) {
        s.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return s;
}

std::vector<uint32_t> decodeUtf8(const std::string& text) {
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        uint32_t cp;
        int extra;
        if (c < 0x80) { cp = c; extra = 0; }
        else if ((c >> 5) == 0x6) { cp = c & 0x1F; extra = 1; }
        else if ((c >> 4) == 0xE) { cp = c & 0x0F; extra = 2; }
        else if ((c >> 3) == 0x1E) { cp = c & 0x07; extra = 3; }
        else { ++i; continue; }
        if (i + static_cast<size_t>(extra) >= text.size()) break;
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            unsigned char cc = static_cast<unsigned char>(text[i + k]);
            if ((cc >> 6) != 0x2) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok) { ++i; continue; }
        cps.push_back(cp);
        i += static_cast<size_t>(extra) + 1;
    }
    return cps;
}

}  // namespace

std::vector<std::string> tokenize(const std::string& text) {
    const std::vector<uint32_t> cps = decodeUtf8(text);
    std::vector<std::string> out;

    // ASCII words: [a-z_][a-z0-9_]+ after lower-casing, same as notebookTokens.
    std::string word;
    auto flush = [&]() {
        if (word.size() >= 2) out.push_back(word);
        word.clear();
    };
    for (uint32_t cp : cps) {
        if (cp >= 0x80) { flush(); continue; }
        char lower = (cp >= 'A' && cp <= 'Z') ? static_cast<char>(cp + 32)
                                              : static_cast<char>(cp);
        bool letter = (lower >= 'a' && lower <= 'z') || lower == '_';
        bool digit = lower >= '0' && lower <= '9';
        if (letter || (digit && !word.empty())) word.push_back(lower);
        else flush();
    }
    flush();

    for (size_t i = 0; i + 1 < cps.size(); ++i)
        if (isCjk(cps[i]) && isCjk(cps[i + 1]))
            out.push_back(encodeUtf8(cps[i]) + encodeUtf8(cps[i + 1]));

    std::vector<std::string> unique;
    for (auto& t : out)
        if (std::find(unique.begin(), unique.end(), t) == unique.end())
            unique.push_back(std::move(t));
    return unique;
}

std::vector<Hit> rank(const std::vector<Doc>& docs, const std::string& query, int limit) {
    std::vector<Hit> hits;
    if (docs.empty() || limit <= 0) return hits;

    const size_t n = docs.size();
    std::vector<std::map<std::string, double>> tf(n);
    std::map<std::string, int> df;

    for (size_t i = 0; i < n; ++i) {
        std::map<std::string, double> counts;
        for (const auto& t : tokenize(docs[i].title)) counts[t] += 2.0;
        for (const auto& t : tokenize(docs[i].body)) counts[t] += 1.0;
        double total = 0.0;
        for (const auto& kv : counts) total += kv.second;
        if (total <= 0.0) continue;
        for (const auto& kv : counts) {
            tf[i][kv.first] = kv.second / total;
            ++df[kv.first];
        }
    }

    auto idf = [&](const std::string& t) {
        auto it = df.find(t);
        int d = it == df.end() ? 0 : it->second;
        return std::log(static_cast<double>(n + 1) / (d + 1)) + 1.0;
    };

    std::map<std::string, double> qvec;
    for (const auto& t : tokenize(query)) qvec[t] += idf(t);
    double qnorm = 0.0;
    for (const auto& kv : qvec) qnorm += kv.second * kv.second;
    qnorm = std::sqrt(qnorm);
    if (qnorm <= 0.0) return hits;

    for (size_t i = 0; i < n; ++i) {
        double dot = 0.0, dnorm = 0.0;
        for (const auto& kv : tf[i]) {
            double w = kv.second * idf(kv.first);
            dnorm += w * w;
            auto q = qvec.find(kv.first);
            if (q != qvec.end()) dot += w * q->second;
        }
        dnorm = std::sqrt(dnorm);
        if (dnorm <= 0.0 || dot <= 0.0) continue;
        hits.push_back({i, dot / (qnorm * dnorm)});
    }

    std::stable_sort(hits.begin(), hits.end(),
                     [](const Hit& a, const Hit& b) { return a.score > b.score; });
    if (static_cast<int>(hits.size()) > limit) hits.resize(static_cast<size_t>(limit));
    return hits;
}

}  // namespace ai_retrieval