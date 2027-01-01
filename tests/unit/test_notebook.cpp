#include <QString>
#include <QStringList>

#include "notebook_index.h"
#include "test_harness.h"

namespace {

bool qhas(const QStringList& list, const QString& s)
{
    return list.contains(s);
}

}  // namespace

void testNotebook()
{
    // --- front matter roundtrip -------------------------------------------------
    {
        const QString body = QStringLiteral("# 段错误记录\n\n解引用了空指针：`p->x`。\n");
        const QString text = NotebookIndex::composeFrontMatter(
            QStringLiteral("段错误"), {QStringLiteral("指针"), QStringLiteral("内存")},
            QStringLiteral("2027-01-01"), body);
        QString outBody;
        const auto fields = NotebookIndex::frontMatter(text, &outBody);
        CHECK_EQ(fields.value(QStringLiteral("错误类型")).toStdString(), std::string("段错误"));
        CHECK_EQ(fields.value(QStringLiteral("关联知识点")).toStdString(), std::string("指针, 内存"));
        CHECK_EQ(fields.value(QStringLiteral("创建时间")).toStdString(), std::string("2027-01-01"));
        CHECK(outBody == body);
    }

    // Regression: older entries used half-width colons and silently lost metadata.
    {
        const QString text = QStringLiteral(
            "---\n错误类型: 段错误\n关联知识点: 指针, 内存\n创建时间: 2026-12-01\n---\n\n正文\n");
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK_EQ(fields.value(QStringLiteral("错误类型")).toStdString(), std::string("段错误"));
        CHECK_EQ(fields.value(QStringLiteral("创建时间")).toStdString(), std::string("2026-12-01"));
        CHECK(body == QStringLiteral("正文\n"));
    }

    // CRLF front matter parses the same as LF (direct-callers regression).
    {
        const QString text = QStringLiteral(
            "---\r\n错误类型：段错误\r\n关联知识点：指针\r\n创建时间：2027-01-01\r\n---\r\n\r\n正文\r\n");
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK_EQ(fields.value(QStringLiteral("错误类型")).toStdString(), std::string("段错误"));
        CHECK_EQ(fields.value(QStringLiteral("关联知识点")).toStdString(), std::string("指针"));
        CHECK(body == QStringLiteral("正文\n"));
    }

    // No front matter: the whole text is body, no fields invented.
    {
        const QString text = QStringLiteral("# 普通笔记\n内容");
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK(fields.isEmpty());
        CHECK(body == text);
    }

    // Empty metadata is written as "/" and reads back as no links.
    {
        const QString text = NotebookIndex::composeFrontMatter(
            QString(), {}, QStringLiteral("2027-01-01"), QStringLiteral("body"));
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK_EQ(fields.value(QStringLiteral("错误类型")).toStdString(), std::string("/"));
        CHECK(NotebookIndex::splitLinks(fields.value(QStringLiteral("关联知识点"))).isEmpty());
    }

    // --- splitLinks ---------------------------------------------------------------
    {
        const QStringList links = NotebookIndex::splitLinks(QStringLiteral("指针，内存, /"));
        CHECK_EQ(links.size(), 2);
        CHECK(qhas(links, QStringLiteral("指针")));
        CHECK(qhas(links, QStringLiteral("内存")));
        CHECK(NotebookIndex::splitLinks(QStringLiteral("/")).isEmpty());
        CHECK(NotebookIndex::splitLinks(QString()).isEmpty());
    }

    // --- tokenizer ------------------------------------------------------------------
    {
        const QStringList tokens = notebookTokens(QStringLiteral("Vector push_back 链表反转"));
        CHECK(qhas(tokens, QStringLiteral("vector")));
        CHECK(qhas(tokens, QStringLiteral("push_back")));
        CHECK(qhas(tokens, QStringLiteral("链表")));
        CHECK(qhas(tokens, QStringLiteral("表反")));
        CHECK(qhas(tokens, QStringLiteral("反转")));
        // CJK bigrams, deduplicated.
        const QStringList dup = notebookTokens(QStringLiteral("链表链表"));
        CHECK_EQ(dup.count(QStringLiteral("链表")), 1);
        // Single CJK characters and lone ASCII letters are not tokens.
        CHECK(notebookTokens(QStringLiteral("链 a")).isEmpty());
    }

    // --- front matter degenerate cases -------------------------------------------
    {
        // An unterminated --- delimiter yields no fields and the whole text as body.
        const QString text = QStringLiteral("---\n错误类型：段错误\n正文没有闭合分隔符");
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK(fields.isEmpty());
        CHECK(body == text);
    }
    {
        // Duplicate keys: the last occurrence wins.
        const QString text = QStringLiteral("---\n错误类型：甲\n错误类型：乙\n---\n正文");
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK_EQ(fields.value(QStringLiteral("错误类型")).toStdString(), std::string("乙"));
    }
    {
        const QString text = QStringLiteral("---\n错误类型：\n---\n正文");
        QString body;
        const auto fields = NotebookIndex::frontMatter(text, &body);
        CHECK(fields.contains(QStringLiteral("错误类型")));
        CHECK(fields.value(QStringLiteral("错误类型")).isEmpty());
    }
    {
        // A null body out-pointer is allowed.
        const QString text = QStringLiteral("---\n错误类型：段错误\n---\n正文");
        const auto fields = NotebookIndex::frontMatter(text, nullptr);
        CHECK_EQ(fields.value(QStringLiteral("错误类型")).toStdString(), std::string("段错误"));
    }

    // --- index search boundaries ---------------------------------------------------
    {
        NotebookIndex idx;
        CHECK(idx.search(true, QString(), 40).isEmpty());
        CHECK(idx.search(true, QStringLiteral("   "), 40).isEmpty());
        CHECK(idx.search(false, QString(), 40).isEmpty());
        CHECK(idx.matchErrors({}, 3).isEmpty());
        CHECK(idx.matchErrors({QStringLiteral("指针")}, 0).isEmpty());
        CHECK(idx.byPath(QStringLiteral("Z:/definitely/missing.md")) == nullptr);
        if (!idx.knowledge().isEmpty()) {
            const NotebookEntry& first = idx.knowledge().first();
            CHECK(idx.byPath(first.path) == &first);
            const QString needle = first.title;
            CHECK(!idx.search(true, needle, 1000).isEmpty());
            CHECK(idx.search(true, needle, 0).isEmpty());
            const auto one = idx.search(true, needle, 1);
            CHECK_EQ(one.size(), 1);
            CHECK(one[0].score >= 3.0);  // a title hit ranks at least 3
        }
    }
}