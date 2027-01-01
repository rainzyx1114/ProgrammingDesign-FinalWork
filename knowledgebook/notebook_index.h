#ifndef NOTEBOOK_INDEX_H
#define NOTEBOOK_INDEX_H

#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

// One markdown entry, already split from its YAML front matter.
struct NotebookEntry {
    QString path;      // absolute, '/' separators
    QString title;     // file name without extension
    QString category;  // directory relative to its root, "" at the root
    QString errorType;
    QStringList links;  // 关联知识点
    QString created;
    QString body;  // markdown without front matter
};

struct NotebookMatch {
    const NotebookEntry* entry = nullptr;
    double score = 0.0;
};

// Everything needed to turn a failed run into a notebook entry.
struct NotebookCapture {
    QString language;
    QString snippet;
    QString diagnostic;
    int line = -1;
    QString stepSummary;
    QStringList dsKinds;
    QStringList relatedTitles;  // matched notebook entries, offered as links
};

// In-memory index of KnowledgeBase/ and ErrorNotebook/.
//
// Search used to re-read every file on every keystroke; this reads once and keeps
// the text, so typing costs a scan of memory instead of the disk. A watcher
// reloads the single file that changed, and a directory change rescans.
//
// The same index backs the AI retrieval, so the notebook and the assistant can
// never disagree about what the user has written down.
class NotebookIndex : public QObject
{
    Q_OBJECT
public:
    explicit NotebookIndex(QObject* parent = nullptr);
    // Explicit roots, for tools/tests that index a tree other than the repo's.
    NotebookIndex(const QString& knowledgeRoot, const QString& errorRoot, QObject* parent = nullptr);

    QString knowledgeRoot() const { return m_kbRoot; }
    QString errorRoot() const { return m_errorRoot; }

    void rebuild();

    const QVector<NotebookEntry>& knowledge() const { return m_knowledge; }
    const QVector<NotebookEntry>& errors() const { return m_errors; }

    const NotebookEntry* byPath(const QString& path) const;

    // Substring search over title, category and body. Title hits rank first.
    QVector<NotebookMatch> search(bool knowledgeBase, const QString& text, int limit = 40) const;

    // Weighted token overlap: error type x3, title x2, body x1.
    QVector<NotebookMatch> matchErrors(const QStringList& tokens, int limit = 3) const;

    // Front matter with either colon width: entries written by older versions
    // used "错误类型: " while the reader only accepted "错误类型：", silently losing
    // the metadata. Both are accepted here and the writer emits the full-width one.
    static QMap<QString, QString> frontMatter(const QString& text, QString* body);
    static QStringList splitLinks(const QString& raw);
    static QString composeFrontMatter(const QString& errorType, const QStringList& links,
                                      const QString& created, const QString& body);

signals:
    void changed();

private:
    void init(const QString& kbRoot, const QString& errorRoot);
    void scan(const QString& root, QVector<NotebookEntry>& out);
    void loadEntry(const QString& path, const QString& root, QVector<NotebookEntry>& out);
    void rewatch();

    QString m_kbRoot;
    QString m_errorRoot;
    QVector<NotebookEntry> m_knowledge;
    QVector<NotebookEntry> m_errors;
    QFileSystemWatcher m_watcher;
    QTimer m_rescan;
};

// Lower-cased ASCII words plus CJK bigrams, so Chinese text is searchable without
// a dictionary segmenter.
QStringList notebookTokens(const QString& text);

#endif  // NOTEBOOK_INDEX_H