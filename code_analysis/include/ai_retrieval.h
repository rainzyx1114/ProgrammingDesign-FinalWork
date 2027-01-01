#ifndef AI_RETRIEVAL_H
#define AI_RETRIEVAL_H

// TF-IDF retrieval over notebook entries, used to ground the AI assistant in
// what the student has actually written down. Qt-free so the CLI tests can
// exercise it; the UI feeds it entries from NotebookIndex.
//
// Tokenization mirrors knowledgebook's notebookTokens: lower-cased ASCII words
// plus CJK bigrams, which is the cheapest unit that still separates 链表 from
// 队列 without a dictionary segmenter.

#include <cstddef>
#include <string>
#include <vector>

namespace ai_retrieval {

struct Doc {
    std::string title;
    std::string body;
};

struct Hit {
    size_t index = 0;
    double score = 0.0;
};

std::vector<std::string> tokenize(const std::string& text);

// Cosine similarity between the query's TF-IDF vector and each document's.
// Documents are title + body; title tokens get double weight. Returns at most
// `limit` hits with score > 0, best first.
std::vector<Hit> rank(const std::vector<Doc>& docs, const std::string& query, int limit);

}  // namespace ai_retrieval

#endif  // AI_RETRIEVAL_H