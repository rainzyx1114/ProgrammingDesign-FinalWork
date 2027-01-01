#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include "markdownparser.h"
#include "test_harness.h"

namespace {

std::string html(const QString& md, const QString& baseDir = QString())
{
    return MarkdownParser::toHtml(md, baseDir).toStdString();
}

int countOf(const std::string& hay, const std::string& sub)
{
    int n = 0;
    size_t p = 0;
    while ((p = hay.find(sub, p)) != std::string::npos) {
        ++n;
        p += sub.size();
    }
    return n;
}

}  // namespace

void testMarkdown()
{
    // Headings.
    CHECK(contains(html(QStringLiteral("# 标题")), "<h1"));
    CHECK(contains(html(QStringLiteral("### 小节")), "<h3"));

    // Tables: header row detected from the separator line.
    {
        const std::string h = html(QStringLiteral("| 名称 | 值 |\n| --- | --- |\n| a | 1 |"));
        CHECK(contains(h, "<table"));
        CHECK(contains(h, "<th"));
        CHECK(contains(h, "<td"));
        CHECK(contains(h, ">a<"));
        CHECK(contains(h, ">1<"));
    }

    // Angle brackets in prose and inline code survive escaping.
    CHECK(contains(html(QStringLiteral("`vector<int>`")), "vector&lt;int&gt;"));
    CHECK(contains(html(QStringLiteral("a < b & c > d")), "a &lt; b &amp; c &gt; d"));

    // Inline emphasis.
    CHECK(contains(html(QStringLiteral("**粗体**")), "<b>粗体</b>"));
    CHECK(contains(html(QStringLiteral("*斜体*")), "<i>斜体</i>"));
    CHECK(contains(html(QStringLiteral("~~删除~~")), "<s>删除</s>"));

    // Links: safe URLs become anchors, script URLs are defanged to plain text.
    CHECK(contains(html(QStringLiteral("[文档](https://example.com)")),
                 "<a href='https://example.com'>文档</a>"));
    {
        const std::string h = html(QStringLiteral("[点我](javascript:alert(1))"));
        CHECK(!contains(h, "<a href='javascript"));
        CHECK(contains(h, "点我 (javascript:alert(1))"));
    }
    {
        const std::string h = html(QStringLiteral("[x](data:text/html,evil)"));
        CHECK(!contains(h, "<a href='data:"));
    }
    {
        const std::string h = html(QStringLiteral("[x](vbscript:msgbox)"));
        CHECK(!contains(h, "<a href='vbscript"));
    }
    // Control characters inside a scheme are stripped by browsers, so the
    // allowlist must strip them too (java\tscript: bypass regression).
    {
        const std::string h = html(QStringLiteral("[x](java\tscript:alert(1))"));
        CHECK(!contains(h, "<a href='java"));
        CHECK(contains(h, "x (java\tscript:alert(1))"));
    }
    // Known-safe schemes and relative targets still become anchors.
    CHECK(contains(html(QStringLiteral("[邮件](mailto:a@b.c)")), "<a href='mailto:a@b.c'>"));
    CHECK(contains(html(QStringLiteral("[笔记](../notes/x.md)")), "<a href='../notes/x.md'>"));

    // Quotes in attribute values are escaped (attribute-injection regression).
    {
        const std::string h = html(QStringLiteral("[x](https://a' style='color:red)"));
        CHECK(contains(h, "<a href='https://a&#39;"));
        CHECK(!contains(h, "style='color:red'"));
    }
    {
        QTemporaryDir dir;
        CHECK(dir.isValid());
        QFile f(dir.path() + QStringLiteral("/pic.png"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        const std::string h =
            html(QStringLiteral("![a' onerror='alert(1) x](pic.png)"), dir.path());
        CHECK(contains(h, "<img src='"));
        CHECK(contains(h, "alt='a&#39; onerror=&#39;alert(1) x'"));
        CHECK(!contains(h, "onerror='alert"));
    }
    {
        QTemporaryDir dir;
        CHECK(dir.isValid());
        QFile f(dir.path() + QStringLiteral("/pi'c.png"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        const std::string h = html(QStringLiteral("![x](pi'c.png)"), dir.path());
        CHECK(contains(h, "pi&#39;c.png"));
        CHECK(!contains(h, "src='" + dir.path().toStdString() + "/pi'c.png"));
    }

    // Missing image reports honestly instead of a broken tag.
    CHECK(contains(html(QStringLiteral("![图](definitely_missing.png)")), "图片未找到"));

    // Fenced code blocks are escaped, not parsed as markdown.
    {
        const std::string h = html(QStringLiteral("```\nint a = 1 < 2; **not bold**\n```"));
        CHECK(contains(h, "<pre"));
        CHECK(contains(h, "1 &lt; 2"));
        CHECK(!contains(h, "<b>not bold</b>"));
    }

    // Lists, rules, quotes.
    {
        const std::string h = html(QStringLiteral("- 甲\n- 乙"));
        CHECK(contains(h, "<ul"));
        CHECK(contains(h, "<li>甲</li>"));
        CHECK(contains(h, "<li>乙</li>"));
    }
    {
        const std::string h = html(QStringLiteral("1. 甲\n2. 乙"));
        CHECK(contains(h, "<ol"));
        CHECK(contains(h, "<li>甲</li>"));
    }
    CHECK(contains(html(QStringLiteral("---")), "<hr"));
    CHECK(contains(html(QStringLiteral("> 引用")), "<blockquote"));

    // Unclosed constructs still produce balanced-enough HTML to render.
    {
        const std::string h = html(QStringLiteral("- 甲\n```\ncode"));
        CHECK(contains(h, "<pre"));
        CHECK(contains(h, "code"));
    }

    // --- images ------------------------------------------------------------------
    {
        QTemporaryDir dir;
        CHECK(dir.isValid());
        QFile f(dir.path() + QStringLiteral("/pic.png"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        const std::string h = html(QStringLiteral("![描述](pic.png)"), dir.path());
        CHECK(contains(h, "<img src='"));
        CHECK(contains(h, "alt='描述'"));
    }
    {
        // Path traversal is neutralized: only the file name is joined to baseDir.
        QTemporaryDir dir;
        CHECK(dir.isValid());
        QFile f(dir.path() + QStringLiteral("/secret.png"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        const std::string h = html(QStringLiteral("![x](../../../secret.png)"), dir.path());
        CHECK(contains(h, "<img src='"));
        CHECK(contains(h, dir.path().toStdString()));
        CHECK(!contains(h, "../"));
    }

    // --- rules, headings, empty input ---------------------------------------------
    CHECK(contains(html(QStringLiteral("***")), "<hr"));
    CHECK(contains(html(QStringLiteral("___")), "<hr"));
    CHECK(contains(html(QStringLiteral("## 二级")), "<h2"));
    CHECK(contains(html(QStringLiteral("#### 四级")), "<h4"));
    CHECK(contains(html(QStringLiteral("##### 五级")), "<h5"));
    CHECK(contains(html(QStringLiteral("###### 六级")), "<h6"));
    {
        const std::string h = html(QString());
        CHECK(contains(h, "<html>"));
        CHECK(contains(h, "<br>"));
    }
    {
        // Headings escape but do not parse inline markup; "#无空格" is prose.
        const std::string h = html(QStringLiteral("# **粗**"));
        CHECK(contains(h, "<h1"));
        CHECK(contains(h, "**粗**"));
        CHECK(!contains(h, "<b>"));
        CHECK(!contains(html(QStringLiteral("#无空格")), "<h1"));
    }

    // --- tables --------------------------------------------------------------------
    {
        // A table that ends at EOF is still closed.
        const std::string h = html(QStringLiteral("| a | b |\n| --- | --- |"));
        CHECK(contains(h, "<th"));
        CHECK(contains(h, "</table>"));
        const std::string single = html(QStringLiteral("| a |"));
        CHECK(contains(single, "<td"));
        CHECK(contains(single, ">a<"));
        CHECK(contains(single, "</table>"));
    }
    {
        // Header detection is "next line starts with | and contains ---"; a data
        // row that happens to contain --- is mistaken for a separator (pinned).
        const std::string h = html(QStringLiteral("| x | y |\n| a---b | c |"));
        CHECK(contains(h, "<th"));
        CHECK(contains(h, ">x<"));
        CHECK(!contains(h, "a---b"));
    }

    // --- nested lists are flattened (pinned) -----------------------------------------
    {
        const std::string h = html(QStringLiteral("- a\n  - b\n- c"));
        CHECK_EQ(countOf(h, "<ul"), 1);
        CHECK_EQ(countOf(h, "<li>"), 3);
        CHECK(contains(h, "<li>b</li>"));
    }
}