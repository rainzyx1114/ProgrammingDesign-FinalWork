#include "panels/ai_sidebar.h"

#include <QApplication>
#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QTextBrowser>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include "ai_context_builder.h"
#include "ai_retrieval.h"
#include "graphics/scene_builder.h"
#include "knowledgebookwidget.h"
#include "markdownparser.h"
#include "notebook_index.h"
#include "theme.h"
#include "trace_session.h"

namespace {

// ---- 检测文本是否为 Markdown 格式 ----
bool looksLikeMarkdown(const QString &text)
{
    int totalLines = 0;
    int mdLines = 0;
    const QStringList lines = text.split('\n');
    for (const QString &line : lines) {
        const QString t = line.trimmed();
        if (t.isEmpty()) continue;
        totalLines++;
        if (t.startsWith('#')) { mdLines++; continue; }
        if (t.startsWith("```")) { mdLines++; continue; }
        if (t.startsWith("- ") || t.startsWith("* ")) { mdLines++; continue; }
        if (QRegularExpression("^\\d+\\.\\s").match(t).hasMatch()) { mdLines++; continue; }
        if (t.startsWith("> ")) { mdLines++; continue; }
        if (t.startsWith('|') && t.endsWith('|')) { mdLines++; continue; }
        if (t == "---" || t == "***" || t == "___") { mdLines++; continue; }
        if (t.contains("**") || t.contains('`')) { mdLines++; continue; }
    }
    return totalLines > 0 &&
           (mdLines >= 2 || static_cast<double>(mdLines) / totalLines >= 0.2);
}

// ---- Markdown 文本 → HTML 气泡内容（复用 MarkdownParser）----
QString mdToBubbleHtml(const QString &mdText)
{
    QString mdHtml = MarkdownParser::toHtml(mdText, QString());
    int bodyStart = mdHtml.indexOf(QStringLiteral("<body"));
    if (bodyStart >= 0) {
        bodyStart = mdHtml.indexOf('>', bodyStart) + 1;
    } else {
        bodyStart = mdHtml.indexOf('>') + 1;
    }
    int bodyEnd = mdHtml.lastIndexOf(QStringLiteral("</body>"));
    if (bodyEnd > bodyStart && bodyEnd < mdHtml.size()) {
        mdHtml = mdHtml.mid(bodyStart, bodyEnd - bodyStart);
    }
    mdHtml = Theme::darkRichText(mdHtml);
    mdHtml.replace(QRegularExpression("<br>\\s*"),
                   "<p style='margin:0; font-size:3px; line-height:1;'><br></p>");
    return QString(
        "<div style='font-size:14px; line-height:1.45; color:%1; "
        "background:%2; border-radius:6px; padding:8px 10px;'>%3</div>"
    ).arg(Theme::text().name(), Theme::surfaceAlt().name(), mdHtml);
}

QString plainBubble(const QString &text, const QColor &accent)
{
    return QString(
        "<div style='background:%1; border-left:4px solid %2; border-radius:6px; "
        "padding:10px 12px; margin:6px 0; font-size:14px; line-height:1.6; "
        "color:%3;'>%4</div>")
        .arg(Theme::surfaceAlt().name(), accent.name(), Theme::text().name(),
             text.toHtmlEscaped().replace("\n", "<br>"));
}

QString responseSection(const QString &title, const std::string &body,
                        const QColor &accent, const QColor &background)
{
    return QString(
        "<div style='background:%1; border-left:4px solid %2; border-radius:6px; "
        "padding:10px 12px; margin:6px 0;'>"
        "<div style='color:%2; font-weight:bold; margin-bottom:4px;'>%3</div>"
        "<div style='color:%4; line-height:1.6;'>%5</div></div>")
        .arg(background.name(), accent.name(), title.toHtmlEscaped(), Theme::text().name(),
             QString::fromStdString(body).toHtmlEscaped().replace("\n", "<br>"));
}

}  // namespace

AiSidebar::AiSidebar(QSplitter *hostSplitter, TraceSession *session, QWidget *parent)
    : QWidget(parent)
    , m_session(session)
    , m_host(hostSplitter)
{
    setMinimumWidth(44);
    setMaximumWidth(10000);
    setObjectName("aiSidebar");
    setAccessibleName(QString::fromUtf8("AI 分析侧栏"));

    QVBoxLayout *sidebarLayout = new QVBoxLayout(this);
    sidebarLayout->setContentsMargins(0, 0, 0, 0);
    sidebarLayout->setSpacing(0);

    // ---- 头部：标题 + 模式切换 + 收起按钮 ----
    m_aiHeaderArea = new QWidget();
    m_aiHeaderArea->setObjectName("aiHeader");
    m_aiHeaderArea->setFixedHeight(52);

    QHBoxLayout *headerLayout = new QHBoxLayout(m_aiHeaderArea);
    headerLayout->setContentsMargins(12, 0, 8, 0);
    headerLayout->setSpacing(8);

    m_aiTitleLabel = new QLabel(QString::fromUtf8("AI 分析"));
    m_aiTitleLabel->setProperty("variant", "sectionTitle");
    headerLayout->addWidget(m_aiTitleLabel);
    headerLayout->addStretch();

    m_aiModeButton = new QPushButton();
    m_aiModeButton->setCheckable(true);
    m_aiModeButton->setChecked(true);
    m_aiModeButton->setFixedSize(96, 32);
    m_aiModeButton->setCursor(Qt::PointingHandCursor);
    m_aiModeButton->setProperty("variant", "mode");
    m_aiModeButton->setToolTip(QString::fromUtf8("切换 AI 深度分析模式"));
    m_aiModeButton->setAccessibleName(QString::fromUtf8("AI 深度分析模式"));
    m_aiModeButton->setText(QString::fromUtf8("AI 分析"));
    connect(m_aiModeButton, &QPushButton::clicked, this, &AiSidebar::on_aiModeButton_clicked);
    headerLayout->addWidget(m_aiModeButton);

    m_aiToggleButton = new QPushButton(QString::fromUtf8("◀"));
    m_aiToggleButton->setFixedSize(32, 32);
    m_aiToggleButton->setCursor(Qt::PointingHandCursor);
    m_aiToggleButton->setProperty("variant", "quiet");
    m_aiToggleButton->setAccessibleName(QString::fromUtf8("收起 AI 分析侧栏"));
    connect(m_aiToggleButton, &QPushButton::clicked, this, &AiSidebar::on_aiToggleButton_clicked);
    headerLayout->addWidget(m_aiToggleButton);

    sidebarLayout->addWidget(m_aiHeaderArea);

    // ---- 内容区 ----
    m_aiContentArea = new QWidget();
    QVBoxLayout *contentLayout = new QVBoxLayout(m_aiContentArea);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    m_aiInputSplitter = new QSplitter(Qt::Vertical);
    m_aiInputSplitter->setChildrenCollapsible(false);
    m_aiInputSplitter->setHandleWidth(6);

    m_aiChatDisplay = new QTextBrowser();
    m_aiChatDisplay->setReadOnly(true);
    m_aiChatDisplay->setOpenExternalLinks(false);
    m_aiChatDisplay->setAccessibleName(QString::fromUtf8("AI 对话记录"));

    m_aiWelcomeLabel = new QLabel();
    m_aiWelcomeLabel->setAlignment(Qt::AlignCenter);
    m_aiWelcomeLabel->setWordWrap(true);
    m_aiWelcomeLabel->setProperty("variant", "secondaryText");
    m_aiWelcomeLabel->setText(QString::fromUtf8(
        "<div style='text-align:center; padding:32px 20px;'>"
        "<p style='color:%1; font-size:18px; font-weight:bold;'>AI 代码分析助手</p>"
        "<p style='color:%2; font-size:14px; line-height:1.6;'>"
        "当前处于 <b style='color:%3;'>AI 深度分析</b> 模式<br/><br/>"
        "请在 <b>设置 → 工具链与 AI 设置</b> 中配置 API Key<br/>"
        "运行代码后即可自动获取 AI 分析结果<br/><br/>"
        "未配置 Key 时，「解释这一步」仍提供离线规则讲解</p></div>")
        .arg(Theme::text().name(), Theme::mutedText().name(), Theme::focus().name()));

    QVBoxLayout *chatAreaWrapper = new QVBoxLayout();
    chatAreaWrapper->setContentsMargins(0, 0, 0, 0);
    chatAreaWrapper->addWidget(m_aiWelcomeLabel);
    chatAreaWrapper->addWidget(m_aiChatDisplay);
    m_aiChatDisplay->setVisible(false);

    QWidget *chatAreaContainer = new QWidget();
    chatAreaContainer->setLayout(chatAreaWrapper);

    m_aiLoadingLabel = new QLabel(QString::fromUtf8("AI 正在思考…"));
    m_aiLoadingLabel->setAlignment(Qt::AlignCenter);
    m_aiLoadingLabel->setVisible(false);
    m_aiLoadingLabel->setProperty("variant", "secondaryText");

    m_aiInputSplitter->addWidget(chatAreaContainer);

    QWidget *inputCard = new QWidget();
    inputCard->setObjectName("inputCard");

    QVBoxLayout *inputCardLayout = new QVBoxLayout(inputCard);
    inputCardLayout->setContentsMargins(10, 8, 10, 8);
    inputCardLayout->setSpacing(6);

    m_aiModeLabel = new QLabel(QString::fromUtf8(
        "AI 深度分析 · 运行后自动分析，可追问"));
    m_aiModeLabel->setWordWrap(true);
    m_aiModeLabel->setProperty("variant", "secondaryText");
    inputCardLayout->addWidget(m_aiModeLabel);

    m_aiInputEdit = new QTextEdit();
    m_aiInputEdit->setPlaceholderText(QString::fromUtf8("向 AI 提问，分析这段代码…"));
    m_aiInputEdit->setMaximumHeight(160);
    m_aiInputEdit->setMinimumHeight(40);
    m_aiInputEdit->setAcceptRichText(false);
    m_aiInputEdit->setEnabled(true);
    m_aiInputEdit->setAccessibleName(QString::fromUtf8("向 AI 提问"));
    inputCardLayout->addWidget(m_aiInputEdit);

    QWidget *buttonBar = new QWidget();
    QHBoxLayout *buttonBarLayout = new QHBoxLayout(buttonBar);
    buttonBarLayout->setContentsMargins(0, 0, 0, 0);
    buttonBarLayout->setSpacing(6);
    buttonBarLayout->addStretch();

    m_aiStopButton = new QPushButton(QString::fromUtf8("停止"));
    m_aiStopButton->setFixedSize(80, 36);
    m_aiStopButton->setCursor(Qt::PointingHandCursor);
    m_aiStopButton->setVisible(false);
    m_aiStopButton->setProperty("variant", "danger");
    m_aiStopButton->setAccessibleName(QString::fromUtf8("停止 AI 生成"));
    connect(m_aiStopButton, &QPushButton::clicked, this, &AiSidebar::on_aiStopButton_clicked);
    buttonBarLayout->addWidget(m_aiStopButton);

    m_aiSendButton = new QPushButton(QString::fromUtf8("发送"));
    m_aiSendButton->setFixedSize(80, 36);
    m_aiSendButton->setCursor(Qt::PointingHandCursor);
    m_aiSendButton->setEnabled(true);
    m_aiSendButton->setProperty("variant", "primary");
    m_aiSendButton->setAccessibleName(QString::fromUtf8("发送 AI 问题"));
    connect(m_aiSendButton, &QPushButton::clicked, this, &AiSidebar::on_aiSendButton_clicked);
    buttonBarLayout->addWidget(m_aiSendButton);

    inputCardLayout->addWidget(buttonBar);

    // Enter 发送，Shift+Enter 换行
    m_aiInputEdit->installEventFilter(this);

    m_aiInputSplitter->addWidget(inputCard);
    m_aiInputSplitter->setSizes(QList<int>() << 500 << 130);
    contentLayout->addWidget(m_aiInputSplitter);
    contentLayout->addWidget(m_aiLoadingLabel);

    sidebarLayout->addWidget(m_aiContentArea);

    m_contentOpacity = new QGraphicsOpacityEffect(m_aiContentArea);
    m_aiContentArea->setGraphicsEffect(m_contentOpacity);
    m_fadeAnimation = new QPropertyAnimation(m_contentOpacity, "opacity", this);
    m_fadeAnimation->setDuration(160);
    m_fadeAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_fadeAnimation, &QPropertyAnimation::finished, this, [this]() {
        if (m_expanded || m_contentOpacity->opacity() > 0.01) return;
        m_aiContentArea->setVisible(false);
        m_aiTitleLabel->setVisible(false);
        m_aiModeButton->setVisible(false);
        setFixedWidth(44);
    });

    if (m_host) {
        m_host->addWidget(this);
        setMinimumWidth(200);
        m_host->setStretchFactor(0, 3);
        m_host->setStretchFactor(1, 3);
        m_host->setStretchFactor(2, 2);
        m_host->setSizes(QList<int>() << 560 << 480 << 340);
    }
}

AiSidebar::~AiSidebar() = default;

void AiSidebar::shutdown()
{
    if (m_requestInFlight && m_watcher) {
        m_stopRequested = true;
        m_session->ai().cancel();
        m_watcher->waitForFinished();
    }
}

void AiSidebar::setTrace(const TTrace &trace)
{
    m_trace = trace;
    m_firstAnalysisDone = false;
}

void AiSidebar::on_aiModeButton_clicked()
{
    if (m_mode == AnalysisMode::MANUAL) {
        if (m_session->tools().apiKey.empty()) {
            QMessageBox::information(this,
                QString::fromUtf8("提示"),
                QString::fromUtf8("请先在\"设置 → 工具链与 AI 设置\"中配置 API Key，"
                   "再切换到 AI 分析模式。"));
            m_aiModeButton->setChecked(false);
            return;
        }
        m_mode = AnalysisMode::AI_TEACHING;
        m_aiModeButton->setChecked(true);
        m_aiModeButton->setText(QString::fromUtf8("AI 分析"));
        m_aiModeLabel->setText(QString::fromUtf8(
            "AI 深度分析 · 运行后自动分析，可追问"));
        m_aiInputEdit->setPlaceholderText(QString::fromUtf8("向 AI 提问，分析这段代码…"));
    } else {
        m_mode = AnalysisMode::MANUAL;
        m_aiModeButton->setChecked(false);
        m_aiModeButton->setText(QString::fromUtf8("标准"));
        m_aiModeLabel->setText(QString::fromUtf8("标准模式 · 切换到 AI 模式以提问"));
        m_aiInputEdit->setPlaceholderText(QString::fromUtf8("切换到 AI 模式以向 AI 提问…"));
    }
    updateRequestState();
    emit modeChanged(m_mode);
}

void AiSidebar::updateRequestState()
{
    const bool aiMode = m_mode == AnalysisMode::AI_TEACHING;
    m_aiLoadingLabel->setVisible(m_requestInFlight);
    m_aiLoadingLabel->setText(m_stopRequested ? QString::fromUtf8("正在停止…")
                                              : QString::fromUtf8("AI 正在思考…"));
    m_aiSendButton->setVisible(!m_requestInFlight);
    m_aiSendButton->setEnabled(!m_requestInFlight && aiMode);
    m_aiStopButton->setVisible(m_requestInFlight);
    m_aiStopButton->setEnabled(m_requestInFlight && !m_stopRequested);
    m_aiInputEdit->setEnabled(!m_requestInFlight && aiMode);
    m_aiModeButton->setEnabled(!m_requestInFlight);
}

// ---- AI 请求的公共外壳：spinner / 停止按钮 / watcher 生命周期只写一遍 ----
void AiSidebar::beginAIRequest(const std::function<AIAnalysisResult()> &work)
{
    if (m_requestInFlight) return;

    m_aiChatDisplay->setVisible(true);
    if (m_aiWelcomeLabel) m_aiWelcomeLabel->setVisible(false);
    m_requestInFlight = true;
    m_stopRequested = false;
    updateRequestState();

    m_watcher = new QFutureWatcher<AIAnalysisResult>(this);
    connect(m_watcher, &QFutureWatcher<AIAnalysisResult>::finished, this, [this]() {
        if (!m_watcher) return;
        const AIAnalysisResult result = m_watcher->future().result();
        if (!m_stopRequested) {
            if (result.success || !result.rawResponse.empty()) {
                m_firstAnalysisDone = true;
            }
            appendChatMessage("ai", renderAIResponse(result));
        }
        m_stopRequested = false;
        m_requestInFlight = false;
        updateRequestState();
        m_watcher->deleteLater();
        m_watcher = nullptr;
    });
    m_watcher->setFuture(QtConcurrent::run(work));
}

QString AiSidebar::retrievalQuery(const QString &question) const
{
    QString query = question;
    for (const auto &d : m_trace.diagnostics)
        query += QLatin1Char('\n') + QString::fromStdString(d.message);
    if (!m_trace.steps.empty()) {
        for (const auto &obj : m_trace.steps.back().objects) {
            if (obj.kind == ck::Object) continue;
            query += QLatin1Char(' ') + dsKindLabel(obj.kind);
        }
    }
    return query;
}

std::string AiSidebar::buildGroundedContext(const QString &question, int step) const
{
    ai_context::Input in;
    in.source = m_source;
    in.language = m_trace.language;
    in.trace = m_trace.steps.empty() ? nullptr : &m_trace;
    in.currentStep = step;

    if (m_notebook && m_notebook->notebookIndex()) {
        NotebookIndex *idx = m_notebook->notebookIndex();
        std::vector<ai_retrieval::Doc> docs;
        for (const auto &e : idx->knowledge())
            docs.push_back({e.title.toStdString(), e.body.toStdString()});
        for (const auto &e : idx->errors())
            docs.push_back({e.title.toStdString(), e.body.toStdString()});
        const auto hits = ai_retrieval::rank(docs, retrievalQuery(question).toStdString(), 2);
        for (const auto &h : hits)
            in.entries.emplace_back(docs[h.index].title, docs[h.index].body);
    }
    return ai_context::build(in);
}

// ---- 代码执行后的首次分析 ----
void AiSidebar::analyzeCurrent()
{
    if (m_requestInFlight || m_source.empty() || !m_session->ai().isConfigured()) return;

    AIAnalyzer *ai = &m_session->ai();
    const std::string source = m_source;
    const std::string context = buildGroundedContext(QString(), -1);
    beginAIRequest([ai, source, context]() -> AIAnalysisResult {
        return ai->analyze(source, context);
    });
}

// ---- 提问的公共路径：追加用户气泡 + 选择首轮分析或追问 ----
void AiSidebar::askAI(const QString &question)
{
    if (m_requestInFlight) return;

    if (m_mode != AnalysisMode::AI_TEACHING) {
        QMessageBox::information(this, QString::fromUtf8("提示"),
            QString::fromUtf8("请先点击侧边栏顶部的模式按钮切换到 AI 分析模式。"));
        return;
    }
    if (!m_session->ai().isConfigured()) {
        QMessageBox::warning(this, QString::fromUtf8("提示"),
            QString::fromUtf8("请先在\"设置 → 工具链与 AI 设置\"中配置 API Key。"));
        return;
    }

    appendChatMessage("user", question.toHtmlEscaped().replace("\n", "<br>"));

    AIAnalyzer *ai = &m_session->ai();
    const std::string q = question.toStdString();
    const std::string source = m_source;
    const std::string context = buildGroundedContext(question, m_currentStep);
    const bool firstDone = m_firstAnalysisDone;
    beginAIRequest([ai, q, source, context, firstDone]() -> AIAnalysisResult {
        if (firstDone) return ai->askFollowUp(q);
        return ai->analyze(source + "\n\n用户的问题：" + q, context);
    });
}

// ---- 「解释这一步」：有 Key 走接地式 AI，无 Key 走离线规则讲解 ----
void AiSidebar::explainCurrentStep()
{
    if (m_trace.steps.empty() || m_currentStep < 0 ||
        m_currentStep >= static_cast<int>(m_trace.steps.size())) {
        QMessageBox::information(this, QString::fromUtf8("提示"),
            QString::fromUtf8("请先点击\"开始\"运行代码。"));
        return;
    }

    if (!m_session->ai().isConfigured()) {
        const std::string text = ai_context::offlineExplain(m_trace, m_currentStep);
        appendChatMessage("ai", plainBubble(QString::fromStdString(text), Theme::warning()));
        if (m_notebook && m_notebook->notebookIndex()) {
            NotebookIndex *idx = m_notebook->notebookIndex();
            std::vector<ai_retrieval::Doc> docs;
            for (const auto &e : idx->knowledge())
                docs.push_back({e.title.toStdString(), e.body.toStdString()});
            for (const auto &e : idx->errors())
                docs.push_back({e.title.toStdString(), e.body.toStdString()});
            const auto hits = ai_retrieval::rank(docs, retrievalQuery(QString()).toStdString(), 2);
            for (const auto &h : hits) {
                const QString body = QString::fromStdString(docs[h.index].body).left(600);
                appendChatMessage("ai", mdToBubbleHtml(
                    QString::fromUtf8("### 相关条目：%1\n\n%2")
                        .arg(QString::fromStdString(docs[h.index].title), body)));
            }
        }
        return;
    }

    const TStep &s = m_trace.steps[static_cast<size_t>(m_currentStep)];
    QStringList vars;
    if (!s.frames.empty()) {
        for (const auto &v : s.frames.front().locals) {
            vars << QString::fromUtf8("%1 (%2) = %3")
                        .arg(QString::fromStdString(v.name),
                             QString::fromStdString(v.type),
                             QString::fromStdString(v.value.display));
        }
    }
    const QString question = QString::fromUtf8(
        "请只解释第 %1 步：源文件第 %2 行，函数 %3，事件 %4。"
        "该步执行前最内层栈帧的局部变量为：%5。请说明这一行做了什么、变量为何是这些值。")
        .arg(m_currentStep)
        .arg(s.line)
        .arg(QString::fromStdString(s.function))
        .arg(QString::fromStdString(s.event))
        .arg(vars.isEmpty() ? QString::fromUtf8("（无）") : vars.join(QStringLiteral(", ")));

    askAI(question);
}

void AiSidebar::on_aiSendButton_clicked()
{
    if (m_requestInFlight) return;

    if (m_trace.steps.empty()) {
        QMessageBox::information(this, QString::fromUtf8("提示"),
            QString::fromUtf8("请先点击\"开始\"运行代码后再提问。"));
        return;
    }

    const QString userQuestion = m_aiInputEdit->toPlainText().trimmed();
    if (userQuestion.isEmpty()) return;
    m_aiInputEdit->clear();
    askAI(userQuestion);
}

// ---- 停止按钮：真正取消 HTTP 请求，而不只是丢弃结果 ----
void AiSidebar::on_aiStopButton_clicked()
{
    if (!m_requestInFlight) return;

    m_stopRequested = true;
    m_session->ai().cancel();
    updateRequestState();

    appendChatMessage("ai", plainBubble(QString::fromUtf8("已停止生成"), Theme::warning()));
}

void AiSidebar::on_aiToggleButton_clicked()
{
    if (m_expanded) collapseSidebar();
    else expandSidebar();
}

void AiSidebar::collapseSidebar()
{
    if (!m_host) return;
    m_savedSplitterSizes = m_host->sizes();
    m_expanded = false;
    m_aiToggleButton->setText(QString::fromUtf8("▶"));
    m_aiToggleButton->setAccessibleName(QString::fromUtf8("展开 AI 分析侧栏"));
    if (QWidget *focused = QApplication::focusWidget()) {
        if (m_aiContentArea->isAncestorOf(focused)) m_aiToggleButton->setFocus();
    }
    m_fadeAnimation->stop();
    if (Theme::reducedMotion()) {
        m_contentOpacity->setOpacity(0.0);
        m_aiContentArea->setVisible(false);
        m_aiTitleLabel->setVisible(false);
        m_aiModeButton->setVisible(false);
        setFixedWidth(44);
        return;
    }
    m_fadeAnimation->setStartValue(m_contentOpacity->opacity());
    m_fadeAnimation->setEndValue(0.0);
    m_fadeAnimation->start();
}

void AiSidebar::expandSidebar()
{
    if (!m_host) return;
    m_expanded = true;
    m_fadeAnimation->stop();
    setMinimumWidth(200);
    setMaximumWidth(10000);
    m_aiTitleLabel->setVisible(true);
    m_aiModeButton->setVisible(true);
    m_aiContentArea->setVisible(true);
    m_aiToggleButton->setText(QString::fromUtf8("◀"));
    m_aiToggleButton->setAccessibleName(QString::fromUtf8("收起 AI 分析侧栏"));
    if (!m_savedSplitterSizes.isEmpty()) {
        m_host->setSizes(m_savedSplitterSizes);
    } else {
        m_host->setSizes(QList<int>() << 600 << 380 << 350);
    }
    if (Theme::reducedMotion()) {
        m_contentOpacity->setOpacity(1.0);
        return;
    }
    m_fadeAnimation->setStartValue(m_contentOpacity->opacity());
    m_fadeAnimation->setEndValue(1.0);
    m_fadeAnimation->start();
}

bool AiSidebar::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_aiInputEdit && event->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
            if (keyEvent->modifiers() & Qt::ShiftModifier) {
                return false;
            }
            on_aiSendButton_clicked();
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

// ---- 聊天气泡渲染 ----
// 使用 HTML 表格布局（Qt QTextBrowser 不支持 CSS Flexbox）
void AiSidebar::appendChatMessage(const QString &sender, const QString &htmlContent)
{
    m_aiChatDisplay->setVisible(true);
    if (m_aiWelcomeLabel) m_aiWelcomeLabel->setVisible(false);

    QString bubble;
    if (sender == "user") {
        bubble = QString(
            "<table width='100%' cellspacing='0' cellpadding='0' style='margin:8px 0;'>"
            "<tr>"
            "<td align='right'>"
            "<table cellspacing='0' cellpadding='0'><tr>"
            "<td style='background-color:#2563EB; color:#FFFFFF; "
            "padding:10px 14px; font-size:14px; "
            "border-radius:12px 12px 4px 12px; "
            "max-width:80%;'>%1</td>"
            "</tr></table>"
            "</td></tr></table>"
        ).arg(htmlContent);
    } else {
        bubble = QString(
            "<table width='100%' cellspacing='0' cellpadding='0' style='margin:8px 0;'>"
            "<tr>"
            "<td>"
            "<table cellspacing='0' cellpadding='0'><tr>"
            "<td style='background-color:%1; color:%2; "
            "padding:10px 14px; font-size:14px; "
            "border:1px solid %3; "
            "border-radius:12px 12px 12px 4px; "
            "max-width:90%;'>%4</td>"
            "</tr></table>"
            "</td></tr></table>"
        ).arg(Theme::surfaceAlt().name(), Theme::text().name(),
              Theme::border().name(), htmlContent);
    }

    m_chatHtml += bubble;
    m_aiChatDisplay->setHtml(
        QString("<div style='padding:4px;'>%1</div>").arg(m_chatHtml));

    QScrollBar *sb = m_aiChatDisplay->verticalScrollBar();
    if (sb) sb->setValue(sb->maximum());
}

// ---- AI 回复格式化 ----
QString AiSidebar::formatAIResponse(const AIAnalysisResult &result)
{
    QString html = QStringLiteral("<div style='font-size:14px;'>");
    if (!result.explanation.empty())
        html += responseSection(QString::fromUtf8("代码解释"), result.explanation,
                                Theme::success(), Theme::successSurface());
    if (!result.stepByStep.empty())
        html += responseSection(QString::fromUtf8("逐步分析"), result.stepByStep,
                                Theme::info(), Theme::primarySurface());
    if (!result.suggestions.empty())
        html += responseSection(QString::fromUtf8("改进建议"), result.suggestions,
                                Theme::warning(), Theme::warningSurface());
    if (!result.potentialBugs.empty())
        html += responseSection(QString::fromUtf8("潜在问题"), result.potentialBugs,
                                Theme::danger(), Theme::dangerSurface());
    if (!result.concepts.empty())
        html += responseSection(QString::fromUtf8("涉及概念"), result.concepts,
                                Theme::accent(), Theme::surfaceAlt());
    html += QStringLiteral("</div>");
    return html;
}

// ---- 统一的 AI 响应渲染（结构化 JSON 优先 → Markdown → 纯文本）----
QString AiSidebar::renderAIResponse(const AIAnalysisResult &result)
{
    if (result.success) {
        bool onlyExplanation = !result.explanation.empty() &&
                                result.stepByStep.empty() &&
                                result.suggestions.empty() &&
                                result.potentialBugs.empty() &&
                                result.concepts.empty();
        if (onlyExplanation) {
            QString expl = QString::fromStdString(result.explanation);
            if (looksLikeMarkdown(expl)) {
                return mdToBubbleHtml(expl);
            }
        }

        bool hasStructured = !result.explanation.empty() ||
                              !result.stepByStep.empty() ||
                              !result.suggestions.empty() ||
                              !result.potentialBugs.empty() ||
                              !result.concepts.empty();
        if (hasStructured) {
            return formatAIResponse(result);
        }
    }

    QString text = QString::fromStdString(result.rawResponse).trimmed();
    if (text.isEmpty()) {
        QString errMsg = QString::fromStdString(result.errorMessage);
        return QString::fromUtf8(
            "<div style='background:%1; border-left:4px solid %2; "
            "border-radius:6px; padding:10px 12px; margin:4px 0;'>"
            "<b style='color:%2;'>AI 分析失败</b><br>"
            "<span style='color:%3;'>%4</span></div>"
        ).arg(Theme::dangerSurface().name(), Theme::danger().name(), Theme::text().name(),
              errMsg.toHtmlEscaped().replace("\n", "<br>"));
    }

    if (looksLikeMarkdown(text)) {
        return mdToBubbleHtml(text);
    }

    return QString(
        "<div style='font-size:14px; line-height:1.6; color:%1;'>%2</div>"
    ).arg(Theme::text().name(), text.toHtmlEscaped().replace("\n", "<br>"));
}