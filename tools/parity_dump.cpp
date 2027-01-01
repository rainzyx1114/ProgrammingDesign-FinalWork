// Ground-truth exporter for the full-parity web ports (markdown / notebook /
// ai context+retrieval / syntax highlighting / interpreter class views).
//
// Each subcommand runs the exact production code path and dumps its result as
// JSON; tests/web/parity_full.mjs feeds the same inputs to web/js and compares.
//
// usage:
//   parity_dump markdown <file.md> [--base-dir DIR] [--out path]
//   parity_dump notebook <root> [--queries file.json] [--out path]
//   parity_dump ai <trace.json> <step> <sourceFile> [--entries file.json] [--query TEXT] [--out path]
//   parity_dump highlight <sourceFile> <cpp|python> [--out path]
//   parity_dump classviews <source.cpp> [--out path]

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QString>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

#include <nlohmann/json.hpp>

#include "ai_context_builder.h"
#include "ai_retrieval.h"
#include "code_highlighter.h"
#include "markdownparser.h"
#include "notebook_index.h"
#include "trace_json.h"
#include "trace_model.h"
#include "trace_session.h"

using Json = nlohmann::json;

namespace {

bool readFile(const std::string& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

int writeOut(const Json& j, const std::string& outPath)
{
    const std::string out = j.dump(2);
    if (!outPath.empty()) {
        std::ofstream f(outPath, std::ios::binary);
        if (!f) {
            std::fprintf(stderr, "cannot write output: %s\n", outPath.c_str());
            return 2;
        }
        f.write(out.data(), static_cast<std::streamsize>(out.size()));
    } else {
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fputc('\n', stdout);
    }
    return 0;
}

std::string s(const QString& q) { return q.toStdString(); }
QString q(const std::string& t) { return QString::fromUtf8(t.c_str()); }
Json qsl(const QStringList& list)
{
    Json a = Json::array();
    for (const auto& t : list) a.push_back(s(t));
    return a;
}

// ---------------------------------------------------------------- markdown
int cmdMarkdown(int argc, char** argv)
{
    std::string path, baseDir, outPath;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--base-dir" || a == "--out") {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); return 2; }
            (a == "--base-dir" ? baseDir : outPath) = argv[++i];
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str()); return 2;
        } else if (path.empty()) path = a;
        else { std::fprintf(stderr, "unexpected argument: %s\n", a.c_str()); return 2; }
    }
    if (path.empty()) { std::fprintf(stderr, "markdown needs a file\n"); return 2; }
    std::string text;
    if (!readFile(path, text)) { std::fprintf(stderr, "cannot read: %s\n", path.c_str()); return 2; }
    if (baseDir.empty()) baseDir = s(QFileInfo(q(path)).absolutePath());
    return writeOut(Json{{"html", s(MarkdownParser::toHtml(q(text), q(baseDir)))}}, outPath);
}

// ---------------------------------------------------------------- notebook
Json entryJson(const NotebookEntry& e, const QDir& root)
{
    return Json{{"relPath", s(root.relativeFilePath(e.path))},
                {"title", s(e.title)},
                {"category", s(e.category)},
                {"errorType", s(e.errorType)},
                {"links", qsl(e.links)},
                {"created", s(e.created)},
                {"body", s(e.body)}};
}

Json matchesJson(const QVector<NotebookMatch>& matches, const QDir& root)
{
    Json a = Json::array();
    for (const auto& m : matches)
        a.push_back(Json{{"relPath", s(root.relativeFilePath(m.entry->path))}, {"score", m.score}});
    return a;
}

int cmdNotebook(int argc, char** argv)
{
    std::string rootArg, queriesPath, outPath;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--queries" || a == "--out") {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); return 2; }
            (a == "--queries" ? queriesPath : outPath) = argv[++i];
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str()); return 2;
        } else if (rootArg.empty()) rootArg = a;
        else { std::fprintf(stderr, "unexpected argument: %s\n", a.c_str()); return 2; }
    }
    if (rootArg.empty()) { std::fprintf(stderr, "notebook needs a root dir\n"); return 2; }

    Json queries = Json::object();
    if (!queriesPath.empty()) {
        std::string text;
        if (!readFile(queriesPath, text)) { std::fprintf(stderr, "cannot read: %s\n", queriesPath.c_str()); return 2; }
        queries = Json::parse(text, nullptr, false);
        if (queries.is_discarded() || !queries.is_object()) {
            std::fprintf(stderr, "queries file must be a JSON object\n"); return 2;
        }
    }

    const QString root = QDir(q(rootArg)).absolutePath();
    NotebookIndex index(root + QStringLiteral("/KnowledgeBase"), root + QStringLiteral("/ErrorNotebook"));
    const QDir rootDir(root);

    Json knowledge = Json::array();
    for (const auto& e : index.knowledge()) knowledge.push_back(entryJson(e, rootDir));
    Json errors = Json::array();
    for (const auto& e : index.errors()) errors.push_back(entryJson(e, rootDir));

    Json search = Json::array();
    if (queries.contains("search") && queries["search"].is_array()) {
        for (const auto& sq : queries["search"]) {
            const bool kb = sq.value("knowledgeBase", true);
            const std::string text = sq.value("text", std::string());
            const int limit = sq.value("limit", 40);
            search.push_back(Json{{"knowledgeBase", kb},
                                  {"text", text},
                                  {"limit", limit},
                                  {"results", matchesJson(index.search(kb, q(text), limit), rootDir)}});
        }
    }
    Json matchErrors = Json::array();
    if (queries.contains("matchErrors") && queries["matchErrors"].is_array()) {
        for (const auto& mq : queries["matchErrors"]) {
            QStringList tokens;
            if (mq.contains("tokens") && mq["tokens"].is_array())
                for (const auto& t : mq["tokens"])
                    if (t.is_string()) tokens << q(t.get<std::string>());
            const int limit = mq.value("limit", 3);
            matchErrors.push_back(Json{{"tokens", mq.value("tokens", Json::array())},
                                       {"limit", limit},
                                       {"results", matchesJson(index.matchErrors(tokens, limit), rootDir)}});
        }
    }
    Json frontMatter = Json::array();
    if (queries.contains("frontMatter") && queries["frontMatter"].is_array()) {
        for (const auto& fm : queries["frontMatter"]) {
            if (!fm.is_string()) continue;
            QString body;
            const auto fields = NotebookIndex::frontMatter(q(fm.get<std::string>()), &body);
            Json fj = Json::object();
            for (auto it = fields.begin(); it != fields.end(); ++it)
                fj[s(it.key())] = s(it.value());
            frontMatter.push_back(Json{{"fields", fj}, {"body", s(body)}});
        }
    }
    Json compose = Json::array();
    if (queries.contains("compose") && queries["compose"].is_array()) {
        for (const auto& cq : queries["compose"]) {
            QStringList links;
            if (cq.contains("links") && cq["links"].is_array())
                for (const auto& l : cq["links"])
                    if (l.is_string()) links << q(l.get<std::string>());
            compose.push_back(s(NotebookIndex::composeFrontMatter(
                q(cq.value("errorType", std::string())), links,
                q(cq.value("created", std::string())), q(cq.value("body", std::string())))));
        }
    }
    Json splitLinks = Json::array();
    if (queries.contains("splitLinks") && queries["splitLinks"].is_array()) {
        for (const auto& raw : queries["splitLinks"])
            if (raw.is_string()) splitLinks.push_back(qsl(NotebookIndex::splitLinks(q(raw.get<std::string>()))));
    }
    Json tokens = Json::array();
    if (queries.contains("tokens") && queries["tokens"].is_array()) {
        for (const auto& text : queries["tokens"])
            if (text.is_string()) tokens.push_back(qsl(notebookTokens(q(text.get<std::string>()))));
    }

    return writeOut(Json{{"knowledge", knowledge},
                         {"errors", errors},
                         {"search", search},
                         {"matchErrors", matchErrors},
                         {"frontMatter", frontMatter},
                         {"compose", compose},
                         {"splitLinks", splitLinks},
                         {"tokens", tokens}},
                    outPath);
}

// ---------------------------------------------------------------- ai
int cmdAi(int argc, char** argv)
{
    std::string tracePath, sourcePath, entriesPath, outPath, query, queryFile;
    int step = -1;
    bool stepSeen = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--entries" || a == "--query" || a == "--query-file" || a == "--out") {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); return 2; }
            const std::string v = argv[++i];
            if (a == "--entries") entriesPath = v;
            else if (a == "--query") query = v;
            else if (a == "--query-file") queryFile = v;
            else outPath = v;
        } else if (!a.empty() && a[0] == '-' && (a.size() == 1 || a[1] < '0' || a[1] > '9')) {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str()); return 2;
        } else if (tracePath.empty()) tracePath = a;
        else if (!stepSeen) {
            char* end = nullptr;
            const long v = std::strtol(a.c_str(), &end, 10);
            if (end == a.c_str() || *end != '\0') { std::fprintf(stderr, "invalid step: %s\n", a.c_str()); return 2; }
            step = static_cast<int>(v);
            stepSeen = true;
        } else if (sourcePath.empty()) sourcePath = a;
        else { std::fprintf(stderr, "unexpected argument: %s\n", a.c_str()); return 2; }
    }
    if (tracePath.empty() || !stepSeen || sourcePath.empty()) {
        std::fprintf(stderr, "ai needs <trace.json> <step> <sourceFile>\n"); return 2;
    }
    std::string text;
    if (!readFile(tracePath, text)) { std::fprintf(stderr, "cannot read: %s\n", tracePath.c_str()); return 2; }
    // A successfully parsed trace may legitimately carry diagnostics; only a
    // discarded/non-object JSON document is a parse failure.
    const Json tj = Json::parse(text, nullptr, false);
    if (tj.is_discarded() || !tj.is_object()) {
        std::fprintf(stderr, "trace parse failed: not a JSON object\n");
        return 1;
    }
    const TTrace trace = trace_json::traceFromJson(tj);
    std::string source;
    if (!readFile(sourcePath, source)) { std::fprintf(stderr, "cannot read: %s\n", sourcePath.c_str()); return 2; }
    // CJK queries must not travel through argv (Windows codepage corruption);
    // read them from a UTF-8 file instead.
    if (!queryFile.empty() && !readFile(queryFile, query)) {
        std::fprintf(stderr, "cannot read: %s\n", queryFile.c_str()); return 2;
    }

    ai_context::Input in;
    in.source = source;
    in.language = trace.language;
    in.trace = &trace;
    in.currentStep = step;
    std::vector<ai_retrieval::Doc> docs;
    if (!entriesPath.empty()) {
        std::string etext;
        if (!readFile(entriesPath, etext)) { std::fprintf(stderr, "cannot read: %s\n", entriesPath.c_str()); return 2; }
        const Json ej = Json::parse(etext, nullptr, false);
        if (ej.is_discarded() || !ej.is_array()) { std::fprintf(stderr, "entries must be a JSON array\n"); return 2; }
        for (const auto& e : ej) {
            const std::string title = e.value("title", std::string());
            const std::string body = e.value("body", std::string());
            in.entries.emplace_back(title, body);
            docs.push_back({title, body});
        }
    }

    Json hits = Json::array();
    for (const auto& h : ai_retrieval::rank(docs, query, 2))
        hits.push_back(Json{{"index", h.index}, {"score", h.score}});

    return writeOut(Json{{"context", ai_context::build(in)},
                         {"offline", ai_context::offlineExplain(trace, step)},
                         {"tokens", ai_retrieval::tokenize(query)},
                         {"hits", hits}},
                    outPath);
}

// ---------------------------------------------------------------- highlight
int cmdHighlight(int argc, char** argv)
{
    std::string sourcePath, lang, outPath;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--out") {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for --out\n"); return 2; }
            outPath = argv[++i];
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str()); return 2;
        } else if (sourcePath.empty()) sourcePath = a;
        else if (lang.empty()) lang = a;
        else { std::fprintf(stderr, "unexpected argument: %s\n", a.c_str()); return 2; }
    }
    if (sourcePath.empty() || (lang != "cpp" && lang != "python")) {
        std::fprintf(stderr, "highlight needs <sourceFile> <cpp|python>\n"); return 2;
    }
    std::string text;
    if (!readFile(sourcePath, text)) { std::fprintf(stderr, "cannot read: %s\n", sourcePath.c_str()); return 2; }

    QTextDocument doc;
    doc.setPlainText(q(text));
    CodeHighlighter hl(&doc);
    hl.setLanguage(lang == "cpp" ? CodeHighlighter::Language::Cpp : CodeHighlighter::Language::Python);
    hl.rehighlight();

    struct Attr {
        std::string color;
        bool bold = false;
        bool italic = false;
        bool operator==(const Attr& o) const
        { return color == o.color && bold == o.bold && italic == o.italic; }
    };

    Json blocks = Json::array();
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        const QString text = b.text();
        const int len = text.size();
        // Effective per-character format: ranges apply in setFormat order, so a
        // later rule (e.g. comment) overrides an earlier one (e.g. keyword).
        std::vector<Attr> attrs(static_cast<size_t>(len));
        const auto ranges = b.layout()->formats();
        for (const auto& r : ranges) {
            Attr a;
            a.color = s(r.format.foreground().color().name());
            a.bold = r.format.fontWeight() >= QFont::Bold;
            a.italic = r.format.fontItalic();
            const int start = std::max(0, r.start);
            const int end = std::min(len, r.start + r.length);
            for (int i = start; i < end; ++i) attrs[static_cast<size_t>(i)] = a;
        }
        Json spans = Json::array();
        int i = 0;
        while (i < len) {
            int j = i + 1;
            while (j < len && attrs[static_cast<size_t>(j)] == attrs[static_cast<size_t>(i)]) ++j;
            const Attr& a = attrs[static_cast<size_t>(i)];
            spans.push_back(Json{{"start", i}, {"length", j - i},
                                 {"color", a.color}, {"bold", a.bold}, {"italic", a.italic}});
            i = j;
        }
        blocks.push_back(Json{{"block", b.blockNumber()}, {"text", s(text)}, {"spans", spans}});
    }
    return writeOut(Json{{"blocks", blocks}}, outPath);
}

// ---------------------------------------------------------------- classviews
int cmdClassviews(int argc, char** argv)
{
    std::string sourcePath, outPath;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--out") {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for --out\n"); return 2; }
            outPath = argv[++i];
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str()); return 2;
        } else if (sourcePath.empty()) sourcePath = a;
        else { std::fprintf(stderr, "unexpected argument: %s\n", a.c_str()); return 2; }
    }
    if (sourcePath.empty()) { std::fprintf(stderr, "classviews needs a source file\n"); return 2; }
    std::string source;
    if (!readFile(sourcePath, source)) { std::fprintf(stderr, "cannot read: %s\n", sourcePath.c_str()); return 2; }

    TraceSession session;
    RunRequest req;
    req.source = source;
    req.language = "cpp";
    req.tools = session.tools();
    session.run(req, BackendChoice::Interpreter);

    Json views = Json::array();
    for (const auto& c : session.classViews()) views.push_back(trace_json::classViewToJson(c));
    return writeOut(Json{{"classViews", views}}, outPath);
}

void usage()
{
    std::fprintf(stderr,
                 "usage: parity_dump markdown <file.md> [--base-dir DIR] [--out path]\n"
                 "       parity_dump notebook <root> [--queries file.json] [--out path]\n"
                 "       parity_dump ai <trace.json> <step> <sourceFile> [--entries file.json] [--query TEXT] [--out path]\n"
                 "       parity_dump highlight <sourceFile> <cpp|python> [--out path]\n"
                 "       parity_dump classviews <source.cpp> [--out path]\n");
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2) { usage(); return 2; }
    const std::string cmd = argv[1];
    // QTextDocument/QSyntaxHighlighter want a GUI application; offscreen keeps
    // this tool headless. The notebook index uses QTimer/QFileSystemWatcher,
    // which need a core application.
    if (cmd == "highlight") {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QGuiApplication app(argc, argv);
        return cmdHighlight(argc - 1, argv + 1);
    }
    if (cmd == "notebook") {
        QCoreApplication app(argc, argv);
        return cmdNotebook(argc - 1, argv + 1);
    }
    if (cmd == "markdown") return cmdMarkdown(argc - 1, argv + 1);
    if (cmd == "ai") return cmdAi(argc - 1, argv + 1);
    if (cmd == "classviews") return cmdClassviews(argc - 1, argv + 1);
    std::fprintf(stderr, "unknown subcommand: %s\n", cmd.c_str());
    usage();
    return 2;
}