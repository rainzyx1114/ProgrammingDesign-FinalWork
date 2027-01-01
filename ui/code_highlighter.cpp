#include "code_highlighter.h"

#include <iterator>

namespace {

QTextCharFormat makeFormat(const QColor &color, bool bold = false) {
    QTextCharFormat f;
    f.setForeground(color);
    if (bold) f.setFontWeight(QFont::Bold);
    return f;
}

const char *kCppKeywords[] = {
    "alignas", "alignof", "auto", "bool", "break", "case", "catch", "char", "class",
    "const", "constexpr", "continue", "decltype", "default", "delete", "do", "double",
    "else", "enum", "explicit", "false", "float", "for", "friend", "if", "inline",
    "int", "long", "namespace", "new", "nullptr", "operator", "private", "protected",
    "public", "return", "short", "signed", "sizeof", "static", "struct", "switch",
    "template", "this", "throw", "true", "try", "typedef", "typename", "union",
    "unsigned", "using", "virtual", "void", "volatile", "while"};

const char *kPythonKeywords[] = {
    "and", "as", "assert", "async", "await", "break", "class", "continue", "def",
    "del", "elif", "else", "except", "False", "finally", "for", "from", "global",
    "if", "import", "in", "is", "lambda", "None", "nonlocal", "not", "or", "pass",
    "raise", "return", "True", "try", "while", "with", "yield"};

const char *kStlNames[] = {
    "vector", "list", "forward_list", "deque", "array", "stack", "queue",
    "priority_queue", "map", "unordered_map", "set", "unordered_set", "string",
    "pair", "tuple", "cout", "cin", "endl", "printf", "scanf", "std"};

const char *kPythonBuiltins[] = {
    "print", "len", "range", "enumerate", "zip", "sum", "min", "max", "sorted",
    "list", "dict", "set", "tuple", "int", "float", "str", "bool", "input",
    "append", "pop", "appendleft", "popleft", "heappush", "heappop", "heapify",
    "self", "deque", "defaultdict", "Counter"};

}  // namespace

CodeHighlighter::CodeHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document) {
    rebuild();
}

void CodeHighlighter::setLanguage(Language language) {
    if (m_language == language) return;
    m_language = language;
    rebuild();
    rehighlight();
}

void CodeHighlighter::rebuild() {
    m_rules.clear();

    const bool cpp = m_language == Language::Cpp;
    const bool dark = document()->property("dsVizDarkTheme").toBool();
    QTextCharFormat keyword = makeFormat(QColor(dark ? "#93C5FD" : "#1D4ED8"), true);
    QTextCharFormat library = makeFormat(QColor(dark ? "#C4B5FD" : "#7C3AED"));
    QTextCharFormat number = makeFormat(QColor(dark ? "#FBBF24" : "#B45309"));
    QTextCharFormat string = makeFormat(QColor(dark ? "#6EE7B7" : "#15803D"));
    QTextCharFormat comment = makeFormat(QColor(dark ? "#8B98AB" : "#6B7280"));
    comment.setFontItalic(true);
    QTextCharFormat preproc = makeFormat(QColor(dark ? "#F0ABFC" : "#BE185D"));

    const auto joinWords = [](const char *const *words, int count) {
        QString out;
        for (int i = 0; i < count; ++i) {
            if (i > 0) out += '|';
            out += QString::fromLatin1(words[i]);
        }
        return out;
    };

    const QString words = cpp
        ? joinWords(kCppKeywords, static_cast<int>(std::size(kCppKeywords)))
        : joinWords(kPythonKeywords, static_cast<int>(std::size(kPythonKeywords)));
    m_rules.push_back({QRegularExpression(QStringLiteral("\\b(?:%1)\\b").arg(words)), keyword});

    const QString names = cpp
        ? joinWords(kStlNames, static_cast<int>(std::size(kStlNames)))
        : joinWords(kPythonBuiltins, static_cast<int>(std::size(kPythonBuiltins)));
    m_rules.push_back({QRegularExpression(QStringLiteral("\\b(?:%1)\\b").arg(names)), library});

    m_rules.push_back({QRegularExpression(QStringLiteral("\\b\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?[fFuUlL]*\\b")), number});
    m_rules.push_back({QRegularExpression(QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\"")), string});
    m_rules.push_back({QRegularExpression(QStringLiteral("'(?:[^'\\\\]|\\\\.)*'")), string});

    if (cpp) {
        m_rules.push_back({QRegularExpression(QStringLiteral("^\\s*#\\s*\\w+")), preproc});
        m_rules.push_back({QRegularExpression(QStringLiteral("//[^\n]*")), comment});
        m_hasBlockComments = true;
        m_blockCommentStart = QRegularExpression(QStringLiteral("/\\*"));
        m_blockCommentEnd = QRegularExpression(QStringLiteral("\\*/"));
        m_blockCommentFormat = comment;
    } else {
        m_rules.push_back({QRegularExpression(QStringLiteral("#[^\n]*")), comment});
        m_hasBlockComments = false;
    }
}

void CodeHighlighter::highlightBlock(const QString &text) {
    for (const Rule &rule : m_rules) {
        auto it = rule.pattern.globalMatch(text);
        while (it.hasNext()) {
            const auto match = it.next();
            setFormat(match.capturedStart(), match.capturedLength(), rule.format);
        }
    }

    if (!m_hasBlockComments) {
        setCurrentBlockState(0);
        return;
    }

    // Multi-line /* */ comments carry state across blocks.
    const bool continuing = previousBlockState() == 1;
    setCurrentBlockState(0);
    int startIndex = 0;
    if (!continuing) {
        const auto match = m_blockCommentStart.match(text);
        startIndex = match.hasMatch() ? match.capturedStart() : -1;
    }
    bool inside = continuing;
    while (startIndex >= 0) {
        const auto endMatch = m_blockCommentEnd.match(text, startIndex + (inside ? 0 : 2));
        int length;
        if (endMatch.hasMatch()) {
            length = endMatch.capturedEnd() - startIndex;
        } else {
            setCurrentBlockState(1);
            length = text.length() - startIndex;
        }
        setFormat(startIndex, length, m_blockCommentFormat);
        inside = false;
        const auto next = m_blockCommentStart.match(text, startIndex + length);
        startIndex = next.hasMatch() ? next.capturedStart() : -1;
    }
}