#ifndef CODE_HIGHLIGHTER_H
#define CODE_HIGHLIGHTER_H

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <vector>

// Keyword / comment / string highlighting for the two supported languages.
class CodeHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    enum class Language { Cpp, Python };

    explicit CodeHighlighter(QTextDocument *document);
    void setLanguage(Language language);

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Rule {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    void rebuild();

    Language m_language = Language::Cpp;
    std::vector<Rule> m_rules;
    QRegularExpression m_blockCommentStart;
    QRegularExpression m_blockCommentEnd;
    QTextCharFormat m_blockCommentFormat;
    bool m_hasBlockComments = false;
};

#endif  // CODE_HIGHLIGHTER_H