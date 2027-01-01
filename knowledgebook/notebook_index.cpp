#include "notebook_index.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

namespace {

// The notebook lives in the repository, not next to the executable: launching
// from build/gui used to create a second, empty KnowledgeBase in the build tree.
QString findRoot()
{
    QDir dir(QCoreApplication::applicationDirPath());
    for (int i = 0; i < 8; ++i) {
        if (dir.exists(QStringLiteral("knowledgebook")) && dir.exists(QStringLiteral("code_analysis")))
            return dir.absoluteFilePath(QStringLiteral("knowledgebook"));
        if (!dir.cdUp()) break;
    }
    return QCoreApplication::applicationDirPath();
}

QStringList splitLinks(const QString& raw)
{
    QStringList out;
    const QStringList parts = raw.split(QRegularExpression(QStringLiteral("[,，]")));
    for (const QString& p : parts) {
        const QString t = p.trimmed();
        if (!t.isEmpty() && t != QLatin1String("/")) out << t;
    }
    return out;
}

int countOverlap(const QStringList& a, const QStringList& b)
{
    int n = 0;
    for (const QString& t : a)
        if (b.contains(t)) ++n;
    return n;
}

}  // namespace

QStringList notebookTokens(const QString& text)
{
    QStringList out;
    const QString lower = text.toLower();
    static const QRegularExpression word(QStringLiteral("[a-z_][a-z0-9_]{1,}"));
    auto it = word.globalMatch(lower);
    while (it.hasNext()) out << it.next().captured(0);

    // CJK has no spaces, so adjacent character pairs are the cheapest unit that
    // still distinguishes 链表 from 队列.
    for (int i = 0; i + 1 < lower.size(); ++i) {
        const ushort a = lower.at(i).unicode();
        const ushort b = lower.at(i + 1).unicode();
        if (a >= 0x4E00 && a <= 0x9FFF && b >= 0x4E00 && b <= 0x9FFF)
            out << lower.mid(i, 2);
    }
    out.removeDuplicates();
    return out;
}

QStringList NotebookIndex::splitLinks(const QString& raw)
{
    return ::splitLinks(raw);
}

QMap<QString, QString> NotebookIndex::frontMatter(const QString& text, QString* body)
{
    // Direct callers may pass CRLF text (files read via QIODevice::Text are
    // already LF); normalize so the --- delimiters match either way.
    const QString normalized = QString(text).replace(QLatin1String("\r\n"), QLatin1String("\n"));
    QMap<QString, QString> fields;
    if (body) *body = normalized;
    if (!normalized.startsWith(QLatin1String("---\n"))) return fields;
    const int end = normalized.indexOf(QLatin1String("\n---\n"), 4);
    if (end < 0) return fields;
    if (body) {
        QString rest = normalized.mid(end + 5);
        if (rest.startsWith(QLatin1Char('\n'))) rest.remove(0, 1);
        *body = rest;
    }

    static const QRegularExpression line(
        QStringLiteral("^(错误类型|关联知识点|创建时间)\\s*[:：]\\s*(.*)$"));
    const QStringList lines = normalized.mid(4, end - 4).split(QLatin1Char('\n'));
    for (const QString& l : lines) {
        const auto m = line.match(l.trimmed());
        if (m.hasMatch()) fields.insert(m.captured(1), m.captured(2).trimmed());
    }
    return fields;
}

QString NotebookIndex::composeFrontMatter(const QString& errorType, const QStringList& links,
                                          const QString& created, const QString& body)
{
    QString out = QStringLiteral("---\n");
    out += QStringLiteral("错误类型：") + (errorType.isEmpty() ? QStringLiteral("/") : errorType) + "\n";
    out += QStringLiteral("关联知识点：") + (links.isEmpty() ? QStringLiteral("/") : links.join(QStringLiteral(", "))) + "\n";
    out += QStringLiteral("创建时间：") + created + "\n";
    out += QStringLiteral("---\n\n");
    out += body;
    return out;
}

NotebookIndex::NotebookIndex(QObject* parent) : QObject(parent)
{
    const QString root = findRoot();
    init(root + QStringLiteral("/KnowledgeBase"), root + QStringLiteral("/ErrorNotebook"));
}

NotebookIndex::NotebookIndex(const QString& knowledgeRoot, const QString& errorRoot, QObject* parent)
    : QObject(parent)
{
    init(knowledgeRoot, errorRoot);
}

void NotebookIndex::init(const QString& kbRoot, const QString& errorRoot)
{
    m_kbRoot = kbRoot;
    m_errorRoot = errorRoot;
    QDir().mkpath(m_kbRoot);
    QDir().mkpath(m_errorRoot);

    m_rescan.setSingleShot(true);
    m_rescan.setInterval(200);
    connect(&m_rescan, &QTimer::timeout, this, &NotebookIndex::rebuild);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_rescan.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString& path) {
        // A save replaces the file, which drops the watch on some platforms.
        if (QFile::exists(path) && !m_watcher.files().contains(path)) m_watcher.addPath(path);
        QVector<NotebookEntry>& list = path.startsWith(m_kbRoot) ? m_knowledge : m_errors;
        const QString root = path.startsWith(m_kbRoot) ? m_kbRoot : m_errorRoot;
        for (int i = 0; i < list.size(); ++i) {
            if (list[i].path != path) continue;
            list.removeAt(i);
            break;
        }
        loadEntry(path, root, list);
        emit changed();
    });

    rebuild();
}

void NotebookIndex::loadEntry(const QString& path, const QString& root, QVector<NotebookEntry>& out)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    const QString text = QString::fromUtf8(file.readAll());
    file.close();

    NotebookEntry e;
    e.path = path;
    e.title = QFileInfo(path).completeBaseName();
    e.category = QDir(root).relativeFilePath(QFileInfo(path).absolutePath());
    if (e.category == QLatin1String(".")) e.category.clear();

    const auto fields = frontMatter(text, &e.body);
    e.errorType = fields.value(QStringLiteral("错误类型"));
    e.links = splitLinks(fields.value(QStringLiteral("关联知识点")));
    e.created = fields.value(QStringLiteral("创建时间"));
    out.push_back(e);
}

void NotebookIndex::scan(const QString& root, QVector<NotebookEntry>& out)
{
    QDirIterator it(root, QStringList() << QStringLiteral("*.md"), QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) loadEntry(it.next(), root, out);
    std::sort(out.begin(), out.end(), [](const NotebookEntry& a, const NotebookEntry& b) {
        return a.path < b.path;
    });
}

void NotebookIndex::rewatch()
{
    const QStringList old = m_watcher.directories() + m_watcher.files();
    if (!old.isEmpty()) m_watcher.removePaths(old);

    QStringList paths;
    for (const QString& root : {m_kbRoot, m_errorRoot}) {
        paths << root;
        QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) paths << it.next();
    }
    for (const auto& e : m_knowledge) paths << e.path;
    for (const auto& e : m_errors) paths << e.path;
    m_watcher.addPaths(paths);
}

void NotebookIndex::rebuild()
{
    m_knowledge.clear();
    m_errors.clear();
    scan(m_kbRoot, m_knowledge);
    scan(m_errorRoot, m_errors);
    rewatch();
    emit changed();
}

const NotebookEntry* NotebookIndex::byPath(const QString& path) const
{
    for (const auto& e : m_knowledge)
        if (e.path == path) return &e;
    for (const auto& e : m_errors)
        if (e.path == path) return &e;
    return nullptr;
}

QVector<NotebookMatch> NotebookIndex::search(bool knowledgeBase, const QString& text, int limit) const
{
    QVector<NotebookMatch> out;
    if (text.trimmed().isEmpty()) return out;
    const QString needle = text.trimmed();
    const QVector<NotebookEntry>& list = knowledgeBase ? m_knowledge : m_errors;
    for (const auto& e : list) {
        double score = 0.0;
        if (e.title.contains(needle, Qt::CaseInsensitive)) score += 3.0;
        if (e.category.contains(needle, Qt::CaseInsensitive)) score += 1.0;
        if (e.body.contains(needle, Qt::CaseInsensitive)) score += 1.0;
        if (score > 0.0) out.push_back({&e, score});
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const NotebookMatch& a, const NotebookMatch& b) { return a.score > b.score; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

QVector<NotebookMatch> NotebookIndex::matchErrors(const QStringList& tokens, int limit) const
{
    QVector<NotebookMatch> out;
    if (tokens.isEmpty()) return out;
    for (const auto& e : m_errors) {
        const double score = 3.0 * countOverlap(tokens, notebookTokens(e.errorType)) +
                             2.0 * countOverlap(tokens, notebookTokens(e.title)) +
                             1.0 * countOverlap(tokens, notebookTokens(e.body));
        if (score > 0.0) out.push_back({&e, score});
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const NotebookMatch& a, const NotebookMatch& b) { return a.score > b.score; });
    if (out.size() > limit) out.resize(limit);
    return out;
}