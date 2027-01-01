#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include "code_highlighter.h"
#include "codeeditor.h"
#include "graphics/ds_scene_widget.h"
#include "graphics/scene_builder.h"
#include "knowledgebookwidget.h"
#include "panels/ai_sidebar.h"
#include "panels/memory_tables_panel.h"
#include "theme.h"
#include "toolchain_dialog.h"

namespace {

QString diagKindLabel(TDiagnostic::Kind kind)
{
    switch (kind) {
        case TDiagnostic::CompileError:     return QString::fromUtf8("编译/语法错误");
        case TDiagnostic::RuntimeError:     return QString::fromUtf8("运行时错误");
        case TDiagnostic::Timeout:          return QString::fromUtf8("执行超时");
        case TDiagnostic::StepLimit:        return QString::fromUtf8("步数上限");
        case TDiagnostic::BackendUnavailable: return QString::fromUtf8("后端不可用");
    }
    return QString::fromUtf8("诊断");
}

}  // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    const std::string root =
        ToolchainConfig::findRepoRoot(QCoreApplication::applicationDirPath().toStdString());
    m_session = std::make_unique<TraceSession>(ToolchainConfig::load(root));

    ui->toolButton->setDefaultAction(ui->actionfirst);
    ui->toolButton_2->setDefaultAction(ui->actionprev);
    ui->toolButton_3->setDefaultAction(ui->actionnext);
    ui->toolButton_4->setDefaultAction(ui->actionlast);

    const QList<QToolButton*> stepButtons = {ui->toolButton, ui->toolButton_2,
                                             ui->toolButton_3, ui->toolButton_4};
    for (auto *btn : stepButtons) {
        btn->setFixedSize(44, 36);
        btn->setIconSize(QSize(20, 20));
        btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    ui->actionfirst->setToolTip(QString::fromUtf8("转到第一步 (Ctrl+F)"));
    ui->actionprev->setToolTip(QString::fromUtf8("上一步 (Ctrl+P)"));
    ui->actionnext->setToolTip(QString::fromUtf8("下一步 (Ctrl+N)"));
    ui->actionlast->setToolTip(QString::fromUtf8("转到最后一步 (Ctrl+L)"));

    m_playButton = new QPushButton(QString::fromUtf8("播放"), ui->widget_3);
    m_playButton->setFixedSize(68, 36);
    m_playButton->setCheckable(true);
    m_playButton->setAccessibleName(QString::fromUtf8("自动播放"));
    m_playButton->setToolTip(QString::fromUtf8("从当前步骤自动连续回放"));
    connect(m_playButton, &QPushButton::clicked, this, [this]() { togglePlayback(); });

    m_playSpeed = new QComboBox(ui->widget_3);
    for (const auto &speed : {std::pair<const char *, int>{"0.5×", 1800}, {"1×", 900},
                              {"1.5×", 600}, {"2×", 450}})
        m_playSpeed->addItem(QString::fromUtf8(speed.first), speed.second);
    m_playSpeed->setCurrentIndex(1);
    m_playSpeed->setFixedSize(68, 36);
    m_playSpeed->setAccessibleName(QString::fromUtf8("自动播放速度"));
    m_playSpeed->setToolTip(QString::fromUtf8("自动播放速度"));
    connect(m_playSpeed, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_playing) schedulePlayback();
    });
    if (auto *layout = qobject_cast<QHBoxLayout*>(ui->widget_3->layout())) {
        layout->insertWidget(2, m_playButton);
        layout->insertWidget(3, m_playSpeed);
    }
    m_playTimer.setSingleShot(true);
    connect(&m_playTimer, &QTimer::timeout, this, [this]() { onPlaybackTick(); });

    ui->start_button->setMinimumWidth(112);
    ui->start_button->setFixedHeight(44);
    ui->start_button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    ui->start_button->setProperty("variant", "primary");
    ui->start_button->setAccessibleName(QString::fromUtf8("开始跟踪执行"));
    ui->start_button->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    ui->start_button->setToolTip(QString::fromUtf8("开始跟踪执行 (Ctrl+R)"));

    // 用 CodeEditor 替换 UI 中的 plainTextEdit，保持与 .ui 文件兼容
    {
        QPlainTextEdit *oldEdit = ui->plainTextEdit;
        QSplitter *splitter = qobject_cast<QSplitter*>(oldEdit->parentWidget());
        const QFont oldFont = oldEdit->font();
        const QString oldText = oldEdit->toPlainText();

        if (splitter) {
            const int indexInSplitter = splitter->indexOf(oldEdit);
            const QList<int> sizes = splitter->sizes();
            m_codeEditor = new CodeEditor(splitter);
            splitter->insertWidget(indexInSplitter, m_codeEditor);
            delete oldEdit;
            splitter->setSizes(sizes);
        } else {
            m_codeEditor = new CodeEditor(oldEdit->parentWidget());
            delete oldEdit;
        }
        m_codeEditor->setFont(oldFont);
        m_codeEditor->setPlainText(oldText);
        m_codeEditor->setObjectName("plainTextEdit");
        m_codeEditor->setAccessibleName(QString::fromUtf8("源代码编辑器"));
        m_codeEditor->document()->setProperty("dsVizDarkTheme", true);
    }

    m_highlighter = new CodeHighlighter(m_codeEditor->document());
    m_highlighter->setLanguage(CodeHighlighter::Language::Cpp);

    ui->splitter_2->setSizes(QList<int>() << 600 << 200);
    ui->left_widget->setMinimumWidth(360);

    // 诊断横幅：编译错误 / 运行时错误 / 超时 / 步数上限
    m_diagBanner = new QLabel(ui->left_widget);
    m_diagBanner->setObjectName("diagnosticBanner");
    m_diagBanner->setWordWrap(true);
    m_diagBanner->setVisible(false);
    m_diagBanner->setAccessibleName(QString::fromUtf8("执行诊断"));
    ui->verticalLayout_2->insertWidget(0, m_diagBanner);

    // 横幅下方的动作条：一键收录 + 匹配到的错题条目
    m_diagActions = new QWidget(ui->left_widget);
    m_diagActionsLayout = new QHBoxLayout(m_diagActions);
    m_diagActionsLayout->setContentsMargins(0, 0, 0, 0);
    m_diagActionsLayout->setSpacing(6);
    m_diagActions->setVisible(false);
    ui->verticalLayout_2->insertWidget(1, m_diagActions);

    buildRightPanel();
    connect(m_dsScene, &DsSceneWidget::playbackInterruptRequested,
            this, [this]() { stopPlayback(); });

    QSplitter *mainSplitter = qobject_cast<QSplitter*>(ui->left_widget->parentWidget());
    m_aiSidebar = new AiSidebar(mainSplitter, m_session.get());
    m_aiSidebar->setNotebook(notebook());

    buildControlBar();

    ui->slider->setMaximum(0);
    ui->slider->setValue(0);
    connect(ui->slider, &QSlider::valueChanged, this, &MainWindow::onStepChanged);

    QMenu *knowledgeBookMenu = ui->menubar->addMenu(QString::fromUtf8("知识手册"));
    QAction *actionKnowledgeBook = new QAction(QString::fromUtf8("打开知识手册"), this);
    actionKnowledgeBook->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
    knowledgeBookMenu->addAction(actionKnowledgeBook);
    connect(actionKnowledgeBook, &QAction::triggered, this, &MainWindow::on_actionKnowledgeBook_triggered);

    QAction *actionAPISettings = new QAction(QString::fromUtf8("工具链与 AI 设置..."), this);
    actionAPISettings->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_J));
    ui->menuSettings->addAction(actionAPISettings);
    connect(actionAPISettings, &QAction::triggered, this, &MainWindow::on_actionAPISettings_triggered);

    m_backendStatus = new QLabel(this);
    m_backendStatus->setProperty("variant", "secondaryText");
    m_backendStatus->setAccessibleName(QString::fromUtf8("工具链状态"));
    statusBar()->addPermanentWidget(m_backendStatus);
    refreshBackendStatus();
    updateStepControls();
}

MainWindow::~MainWindow()
{
    // 先取消并等待 AI 请求结束，再销毁会话，避免工作线程引用已释放的 AIAnalyzer
    if (m_aiSidebar) m_aiSidebar->shutdown();
    delete ui;
}

void MainWindow::buildRightPanel()
{
    QSplitter *mainSplitter = qobject_cast<QSplitter*>(ui->StackScrollArea->parentWidget());
    const int scrollIndex = mainSplitter ? mainSplitter->indexOf(ui->StackScrollArea) : -1;
    const QList<int> mainSizes = mainSplitter ? mainSplitter->sizes() : QList<int>();

    m_viewTabs = new QTabWidget();
    m_viewTabs->setMinimumWidth(240);
    m_memoryPanel = new MemoryTablesPanel();
    m_viewTabs->addTab(m_memoryPanel, QString::fromUtf8("执行视图"));
    m_dsScene = new DsSceneWidget();
    m_viewTabs->addTab(m_dsScene, QString::fromUtf8("数据结构"));

    if (mainSplitter && scrollIndex >= 0) {
        mainSplitter->insertWidget(scrollIndex, m_viewTabs);
        delete ui->StackScrollArea;
        ui->StackScrollArea = nullptr;
        mainSplitter->setSizes(mainSizes);
    }

    QSplitter *horizontalSplitter = qobject_cast<QSplitter*>(ui->left_widget->parentWidget());
    if (horizontalSplitter) {
        horizontalSplitter->setSizes(QList<int>() << 768 << 512);
    }
}

void MainWindow::buildControlBar()
{
    QWidget *bar = new QWidget(ui->bottom_widget);
    QHBoxLayout *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    layout->addWidget(new QLabel(QString::fromUtf8("语言"), bar));
    m_languageCombo = new QComboBox(bar);
    m_languageCombo->addItem(QStringLiteral("C++"));
    m_languageCombo->addItem(QStringLiteral("Python"));
    m_languageCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_languageCombo->setMinimumContentsLength(6);
    layout->addWidget(m_languageCombo);
    connect(m_languageCombo, &QComboBox::currentIndexChanged, this, &MainWindow::onLanguageChanged);

    layout->addWidget(new QLabel(QString::fromUtf8("后端"), bar));
    m_backendCombo = new QComboBox(bar);
    m_backendCombo->addItem(QString::fromUtf8("自动"));
    m_backendCombo->addItem(QString::fromUtf8("GDB (真实 g++)"));
    m_backendCombo->addItem(QString::fromUtf8("Python settrace"));
    m_backendCombo->addItem(QString::fromUtf8("内置解释器"));
    m_backendCombo->addItem(QString::fromUtf8("黄金回放"));
    m_backendCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_backendCombo->setMinimumContentsLength(8);
    layout->addWidget(m_backendCombo);
    connect(m_backendCombo, &QComboBox::currentIndexChanged, this, &MainWindow::onBackendChanged);

    m_stepLabel = new QLabel(QStringLiteral("Step: 0/0"), bar);
    m_stepLabel->setAlignment(Qt::AlignCenter);
    m_stepLabel->setMinimumWidth(m_stepLabel->fontMetrics().horizontalAdvance(
                                     QStringLiteral("Step: 0000/0000")) + 16);
    m_stepLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    m_stepLabel->setAccessibleName(QString::fromUtf8("执行步骤"));
    layout->addWidget(m_stepLabel);

    layout->addStretch();

    m_explainButton = new QPushButton(QString::fromUtf8("解释这一步"), bar);
    m_explainButton->setEnabled(false);
    m_explainButton->setMinimumSize(104, 36);
    m_explainButton->setProperty("variant", "primary");
    m_explainButton->setAccessibleName(QString::fromUtf8("解释当前执行步骤"));
    connect(m_explainButton, &QPushButton::clicked, m_aiSidebar, &AiSidebar::explainCurrentStep);
    layout->addWidget(m_explainButton);

    if (QGridLayout *grid = qobject_cast<QGridLayout*>(ui->bottom_widget->layout())) {
        grid->addWidget(bar, 2, 0, 1, 2);
    }
}

void MainWindow::refreshBackendStatus()
{
    const BackendAvailability a = m_session->availability();
    const QString cpp = a.gdbCpp ? QString::fromUtf8("C++ 工具链可用")
                                 : QString::fromUtf8("C++ 工具链不可用");
    const QString py = a.pythonTracer ? QString::fromUtf8("Python 可用")
                                      : QString::fromUtf8("Python 不可用");
    QString text = QString::fromUtf8("%1 | %2 | 解释器/黄金回放可用").arg(cpp, py);
    if (!m_session->lastBackendName().empty()) {
        text += QString::fromUtf8(" | 上次后端: %1")
                    .arg(QString::fromStdString(m_session->lastBackendName()));
    }
    m_backendStatus->setText(text);

    // 不可用的后端保留在列表里但禁用，并给出原因，避免用户点了才发现跑不了。
    const bool isCpp = m_language == "cpp";
    auto *model = qobject_cast<QStandardItemModel*>(m_backendCombo->model());
    if (!model) return;
    model->item(1)->setEnabled(a.gdbCpp && isCpp);
    model->item(2)->setEnabled(a.pythonTracer && !isCpp);
    model->item(3)->setEnabled(isCpp);
    model->item(4)->setEnabled(true);
    model->item(1)->setToolTip(a.gdbCpp ? QString() : QString::fromStdString(a.gdbWhy));
    model->item(2)->setToolTip(a.pythonTracer ? QString() : QString::fromStdString(a.pythonWhy));
    model->item(3)->setToolTip(isCpp ? QString() : QString::fromUtf8("内置解释器只支持 C++ 子集"));
}

BackendChoice MainWindow::selectedBackend() const
{
    switch (m_backendCombo->currentIndex()) {
        case 1: return BackendChoice::GdbCpp;
        case 2: return BackendChoice::PythonTracer;
        case 3: return BackendChoice::Interpreter;
        case 4: return BackendChoice::Golden;
        default: return BackendChoice::Auto;
    }
}

void MainWindow::onLanguageChanged(int index)
{
    m_language = index == 1 ? "python" : "cpp";
    m_highlighter->setLanguage(index == 1 ? CodeHighlighter::Language::Python
                                         : CodeHighlighter::Language::Cpp);
    m_backendCombo->setCurrentIndex(0);
    refreshBackendStatus();
}

void MainWindow::onBackendChanged(int)
{
    refreshBackendStatus();
}

void MainWindow::openSourceFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QString::fromUtf8("打开失败"),
                             QString::fromUtf8("无法读取文件：") + path);
        return;
    }
    m_codeEditor->setPlainText(QString::fromUtf8(file.readAll()));
    m_languageCombo->setCurrentIndex(path.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive) ? 1 : 0);
    setWindowTitle(QFileInfo(path).fileName() + QStringLiteral(" - 代码可视化教学平台"));
}

void MainWindow::on_start_button_clicked()
{
    if (m_runInFlight) return;

    const QString qcodeText = m_codeEditor->toPlainText();
    if (qcodeText.trimmed().isEmpty()) {
        QMessageBox::warning(this, QString::fromUtf8("警告"), QString::fromUtf8("代码不能为空"));
        return;
    }
    m_lastSource = qcodeText.toStdString();

    RunRequest req;
    req.source = m_lastSource;
    req.language = m_language;
    req.tools = m_session->tools();

    const BackendChoice choice = selectedBackend();
    if (choice == BackendChoice::Golden) {
        const QString path = QFileDialog::getOpenFileName(
            this, QString::fromUtf8("选择录制的 trace JSON"),
            QString::fromStdString(m_session->tools().repoRoot),
            QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        m_goldenPath = path.toStdString();
        req.goldenPath = m_goldenPath;
    }

    m_runInFlight = true;
    stopPlayback();
    ui->start_button->setEnabled(false);
    ui->start_button->setText(QString::fromUtf8("运行中…"));
    ui->start_button->setAccessibleName(QString::fromUtf8("正在跟踪执行"));
    m_languageCombo->setEnabled(false);
    m_backendCombo->setEnabled(false);
    m_codeEditor->setReadOnly(true);
    updateStepControls();
    m_diagBanner->setVisible(false);
    m_diagActions->setVisible(false);
    m_codeEditor->setErrorLine(0);
    statusBar()->showMessage(QString::fromUtf8("正在跟踪执行…"));

    TraceSession *session = m_session.get();
    m_runWatcher = new QFutureWatcher<TTrace>(this);
    connect(m_runWatcher, &QFutureWatcher<TTrace>::finished, this, &MainWindow::onRunFinished);
    m_runWatcher->setFuture(QtConcurrent::run([session, req, choice]() {
        return session->run(req, choice);
    }));
}

void MainWindow::onRunFinished()
{
    stopPlayback();
    m_runInFlight = false;
    ui->start_button->setEnabled(true);
    ui->start_button->setText(QString::fromUtf8("开始"));
    ui->start_button->setAccessibleName(QString::fromUtf8("开始跟踪执行"));
    m_languageCombo->setEnabled(true);
    m_backendCombo->setEnabled(true);
    m_codeEditor->setReadOnly(false);
    statusBar()->clearMessage();

    if (m_runWatcher) {
        m_traceV2 = m_runWatcher->future().result();
        m_runWatcher->deleteLater();
        m_runWatcher = nullptr;
    }
    m_trace = m_session->legacyTrace();
    m_classViews = m_session->classViews();

    refreshBackendStatus();

    m_memoryPanel->reset();
    m_dsScene->reset();
    m_codeEditor->clearExecutionLines();
    m_currentStep = -1;

    // 必须在 clearExecutionLines 之后：诊断行标记会被那次清除一起抹掉
    showDiagnostics();

    const int total = static_cast<int>(m_trace.size());
    ui->slider->setMaximum(total > 0 ? total - 1 : 0);
    m_stepLabel->setText(QString("Step: 0/%1").arg(total > 0 ? total - 1 : 0));
    m_explainButton->setEnabled(total > 0);
    updateStepControls();

    if (total > 0) {
        onStepChanged(0);
    }

    m_aiSidebar->setSource(m_lastSource);
    m_aiSidebar->setTrace(m_traceV2);
    if (m_aiSidebar->mode() == AnalysisMode::AI_TEACHING && !tools().apiKey.empty() &&
        (total > 0 || !m_traceV2.diagnostics.empty())) {
        m_aiSidebar->analyzeCurrent();
    }
}

void MainWindow::showDiagnostics()
{
    // 动作条每次运行重建，否则上一次的匹配结果会残留
    while (QLayoutItem *item = m_diagActionsLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    if (m_traceV2.diagnostics.empty()) {
        m_diagBanner->setVisible(false);
        m_diagActions->setVisible(false);
        m_codeEditor->setErrorLine(0);
        return;
    }
    QStringList lines;
    QString allMessages;
    int errorLine = 0;
    for (const auto &d : m_traceV2.diagnostics) {
        const QString message = QString::fromStdString(d.message);
        QString line = QString::fromUtf8("%1：%2").arg(diagKindLabel(d.kind), message);
        if (d.line > 0) {
            line += QString::fromUtf8("（第 %1 行）").arg(d.line);
            if (errorLine == 0) errorLine = d.line;
        }
        lines << line;
        allMessages += message + QLatin1Char('\n');
    }
    if (!m_traceV2.steps.empty()) {
        lines << QString::fromUtf8("已保留 %1 步部分轨迹，仍可逐步查看。")
                     .arg(m_traceV2.steps.size());
    }
    m_diagBanner->setText(lines.join(QStringLiteral("\n")));
    m_diagBanner->setVisible(true);
    m_codeEditor->setErrorLine(errorLine);

    auto *capture = new QPushButton(QString::fromUtf8("收录本次错误"), m_diagActions);
    connect(capture, &QPushButton::clicked, this, &MainWindow::captureCurrentError);
    m_diagActionsLayout->addWidget(capture);

    const QStringList kinds = currentDsKinds();
    const auto matches = notebook()->matchErrorEntries(allMessages, kinds);
    for (const auto &m : matches) {
        auto *btn = new QPushButton(QString::fromUtf8("查看：%1").arg(m.first), m_diagActions);
        const QString path = m.second;
        connect(btn, &QPushButton::clicked, this, [this, path]() {
            notebook()->openErrorEntry(path);
            notebook()->exec();
        });
        m_diagActionsLayout->addWidget(btn);
    }
    m_diagActionsLayout->addStretch();
    m_diagActions->setVisible(true);
}

KnowledgeBookWidget *MainWindow::notebook()
{
    // 复用同一个实例，索引与树不必每次打开都重建
    if (!m_notebook) m_notebook = new KnowledgeBookWidget(this);
    return m_notebook;
}

QStringList MainWindow::currentDsKinds() const
{
    QStringList out;
    if (m_traceV2.steps.empty()) return out;
    for (const auto &obj : m_traceV2.steps.back().objects) {
        if (obj.kind == ck::Object) continue;
        const QString label = dsKindLabel(obj.kind);
        if (!label.isEmpty() && !out.contains(label)) out << label;
    }
    return out;
}

void MainWindow::captureCurrentError()
{
    NotebookCapture cap;
    cap.language = QString::fromStdString(m_language);
    cap.snippet = m_codeEditor->toPlainText();
    cap.dsKinds = currentDsKinds();

    QStringList messages;
    for (const auto &d : m_traceV2.diagnostics) {
        messages << diagKindLabel(d.kind) + QStringLiteral("：") + QString::fromStdString(d.message);
        if (cap.line <= 0 && d.line > 0) cap.line = d.line;
    }
    cap.diagnostic = messages.join(QStringLiteral("\n"));

    const int n = static_cast<int>(m_traceV2.steps.size());
    QStringList summary;
    for (int i = qMax(0, n - 5); i < n; ++i) {
        const TStep &s = m_traceV2.steps[static_cast<size_t>(i)];
        summary << QString::fromUtf8("第 %1 步 · 第 %2 行 · %3")
                       .arg(s.stepIndex).arg(s.line)
                       .arg(QString::fromStdString(s.event));
    }
    cap.stepSummary = summary.join(QStringLiteral("\n"));

    for (const auto &m : notebook()->matchErrorEntries(cap.diagnostic, cap.dsKinds))
        cap.relatedTitles << m.first;

    notebook()->show();
    notebook()->raise();
    notebook()->captureError(cap);
}

void MainWindow::onStepChanged(int step)
{
    stopPlayback();
    applyStep(step, false);
}

void MainWindow::applyStep(int step, bool fromPlayback)
{
    Q_UNUSED(fromPlayback);
    if (m_trace.empty() || step < 0 || step >= static_cast<int>(m_trace.size())) return;

    m_currentStep = step;
    ui->slider->blockSignals(true);
    ui->slider->setValue(step);
    ui->slider->blockSignals(false);
    m_stepLabel->setText(QString("Step: %1/%2").arg(step).arg(m_trace.size() - 1));

    m_memoryPanel->renderStep(m_trace[step], m_classViews);
    if (step < static_cast<int>(m_traceV2.steps.size())) m_dsScene->applyStep(m_traceV2.steps[step]);
    m_aiSidebar->setCurrentStep(step);
    updateExecutionArrows();
    updateStepControls();
}

void MainWindow::togglePlayback()
{
    const int count = static_cast<int>(m_trace.size());
    if (m_runInFlight || count < 2) return;
    if (m_playing) {
        stopPlayback();
        return;
    }
    if (m_currentStep >= count - 1) applyStep(0, true);
    m_playing = true;
    updateStepControls();
    schedulePlayback();
}

void MainWindow::stopPlayback()
{
    m_playTimer.stop();
    const bool wasPlaying = m_playing;
    m_playing = false;
    if (wasPlaying) updateStepControls();
}

void MainWindow::schedulePlayback()
{
    if (!m_playing) return;
    m_playTimer.start(m_playSpeed->currentData().toInt());
}

void MainWindow::onPlaybackTick()
{
    const int count = static_cast<int>(m_trace.size());
    if (!m_playing || m_runInFlight || count < 2) return;
    if (m_currentStep + 1 >= count) {
        stopPlayback();
        return;
    }
    applyStep(m_currentStep + 1, true);
    if (m_currentStep + 1 >= count) stopPlayback();
    else schedulePlayback();
}

void MainWindow::on_actionfirst_triggered()
{
    onStepChanged(0);
}

void MainWindow::on_actionprev_triggered()
{
    if (m_currentStep > 0) onStepChanged(m_currentStep - 1);
}

void MainWindow::on_actionnext_triggered()
{
    if (m_currentStep >= 0 && m_currentStep + 1 < static_cast<int>(m_trace.size()))
        onStepChanged(m_currentStep + 1);
}

void MainWindow::on_actionlast_triggered()
{
    if (!m_trace.empty()) onStepChanged(static_cast<int>(m_trace.size()) - 1);
}

void MainWindow::updateStepControls()
{
    const int count = static_cast<int>(m_trace.size());
    const bool canStep = !m_runInFlight && count > 0 && m_currentStep >= 0;
    const bool atEnd = canStep && m_currentStep + 1 >= count;
    ui->actionfirst->setEnabled(canStep && m_currentStep > 0);
    ui->actionprev->setEnabled(canStep && m_currentStep > 0);
    ui->actionnext->setEnabled(canStep && m_currentStep + 1 < count);
    ui->actionlast->setEnabled(canStep && m_currentStep + 1 < count);
    ui->slider->setEnabled(!m_runInFlight && count > 1);
    ui->slider->setAccessibleName(QString::fromUtf8("执行步骤进度"));
    m_explainButton->setEnabled(canStep);

    const bool canPlay = !m_runInFlight && count > 1;
    m_playButton->setEnabled(canPlay);
    m_playSpeed->setEnabled(canPlay);
    m_playButton->setChecked(m_playing);
    const QString label = m_playing ? QString::fromUtf8("暂停")
                                    : atEnd ? QString::fromUtf8("重播")
                                            : QString::fromUtf8("播放");
    const QString accessibleName = m_playing ? QString::fromUtf8("暂停自动播放")
                                             : atEnd ? QString::fromUtf8("从首步重新播放")
                                                     : QString::fromUtf8("自动播放");
    m_playButton->setText(label);
    m_playButton->setAccessibleName(accessibleName);
    m_playButton->setToolTip(m_playing ? QString::fromUtf8("暂停并保留当前步骤")
                                       : atEnd ? QString::fromUtf8("回到首步并重新播放")
                                               : QString::fromUtf8("从当前步骤自动连续回放"));
}

void MainWindow::updateExecutionArrows()
{
    if (!m_codeEditor) return;
    if (m_trace.empty() || m_currentStep < 0 || m_currentStep >= static_cast<int>(m_trace.size())) {
        m_codeEditor->clearExecutionLines();
        return;
    }
    const int currentLine = m_trace[m_currentStep].state.currentLine;
    int nextLine = -1;
    if (m_currentStep + 1 < static_cast<int>(m_trace.size())) {
        nextLine = m_trace[m_currentStep + 1].state.currentLine;
    }
    m_codeEditor->setCurrentLine(currentLine);
    m_codeEditor->setNextLine(nextLine);
}

void MainWindow::on_actionFontSize_triggered()
{
    if (!m_codeEditor) return;

    bool ok = false;
    QFont currentFont = m_codeEditor->font();
    const int currentSize = currentFont.pointSize();
    const int newSize = QInputDialog::getInt(
        this, QString::fromUtf8("设置字体大小"), QString::fromUtf8("请输入字体大小 (pt):"),
        currentSize, 6, 48, 1, &ok);

    if (ok && newSize != currentSize) {
        currentFont.setPointSize(newSize);
        m_codeEditor->setFont(currentFont);
        m_codeEditor->updateLineNumberAreaWidth(0);
    }
}

void MainWindow::on_actionFontColor_triggered()
{
    if (!m_codeEditor) return;

    QColor currentColor = m_codeEditor->palette().color(QPalette::Text);
    if (!currentColor.isValid()) currentColor = Theme::text();

    const QColor newColor = QColorDialog::getColor(currentColor, this, QString::fromUtf8("设置字体颜色"));
    if (!newColor.isValid()) return;

    QTextCharFormat fmt;
    fmt.setForeground(newColor);
    m_codeEditor->mergeCurrentCharFormat(fmt);
    QTextCharFormat defaultFmt = m_codeEditor->currentCharFormat();
    defaultFmt.setForeground(newColor);
    m_codeEditor->setCurrentCharFormat(defaultFmt);
}

void MainWindow::on_actionUserGuide_triggered()
{
    QDialog *guideDialog = new QDialog(this);
    guideDialog->setWindowTitle(QString::fromUtf8("用户必读"));
    guideDialog->setMinimumSize(500, 400);

    QVBoxLayout *layout = new QVBoxLayout(guideDialog);
    QTextBrowser *contentBrowser = new QTextBrowser(guideDialog);
    contentBrowser->setOpenExternalLinks(true);
    contentBrowser->setHtml(QString::fromUtf8(
        "<h2>欢迎使用 码上搞定pro</h2><hr/>"
        "<p>1. 本产品由码上搞定队开发。</p>"
        "<p>2. 支持 C++ 与 Python 两种语言。C++ 走真实 g++ + GDB，Python 走 sys.settrace；"
        "没有工具链时可用内置解释器或黄金回放。「执行视图」显示栈帧/堆对象/类定义的表格。</p>"
        "<p>3. 红色箭头代表当前正在执行的语句，绿色箭头代表接下来要执行的语句。"
        "可以用步进按键，也可以直接拖动进度条。</p>"
        "<p>4. 注意语义：停在第 N 行时，快照反映的是<b>第 N 行执行前</b>的状态。</p>"
        "<p>5. 错题本支持自定义错题类型和知识库查询，可通过右键新建、重命名和删除。</p>"
        "<p>6. 快捷键：Ctrl+F 首步 / Ctrl+P 上一步 / Ctrl+N 下一步 / Ctrl+L 末步 / "
        "Ctrl+K 知识手册 / Ctrl+J 工具链与 AI 设置。</p>"
        "<p>7. 安全提示：你的代码以你自己的权限在本机运行，<b>没有沙箱</b>，请不要运行不可信代码。</p>"
        "<p><a href='https://github.com/rainzyx1114/ProgrammingDesign-FinalWork'>GitHub 仓库</a></p>"));
    layout->addWidget(contentBrowser);

    QPushButton *closeBtn = new QPushButton(QString::fromUtf8("关闭"), guideDialog);
    connect(closeBtn, &QPushButton::clicked, guideDialog, &QDialog::accept);
    layout->addWidget(closeBtn);

    guideDialog->setAttribute(Qt::WA_DeleteOnClose);
    guideDialog->exec();
}

void MainWindow::on_actionKnowledgeBook_triggered()
{
    notebook()->exec();
}

// ---- 工具链与 AI 设置 ----
void MainWindow::on_actionAPISettings_triggered()
{
    ToolchainDialog dialog(m_session->tools(), this);
    if (dialog.exec() != QDialog::Accepted) return;
    m_session->setTools(dialog.config());
    refreshBackendStatus();
    statusBar()->showMessage(QString::fromUtf8("工具链与 AI 设置已保存"), 3000);
}
