#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QLabel>
#include <QColor>
#include <QSplitter>
#include <QPushButton>
#include <QFutureWatcher>
#include <QTimer>
#include <memory>
#include <string>
#include <vector>

#include "codeeditor.h"
#include "trace_model.h"
#include "trace_session.h"
#include "visualization_data.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class QComboBox;
class QTabWidget;
class QHBoxLayout;
class CodeHighlighter;
class MemoryTablesPanel;
class DsSceneWidget;
class KnowledgeBookWidget;
class AiSidebar;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    // Loads a source file into the editor and picks the language from its suffix.
    void openSourceFile(const QString &path);

private slots:
    void on_start_button_clicked();
    void onStepChanged(int step);
    void on_actionnext_triggered();
    void on_actionprev_triggered();
    void on_actionfirst_triggered();
    void on_actionlast_triggered();
    void on_actionFontSize_triggered();
    void on_actionFontColor_triggered();
    void on_actionUserGuide_triggered();
    void on_actionKnowledgeBook_triggered();
    void on_actionAPISettings_triggered();
    void onLanguageChanged(int index);
    void onBackendChanged(int index);
    void onRunFinished();

private:
    Ui::MainWindow *ui = nullptr;

    // ---- 执行会话与视图 ----
    std::unique_ptr<TraceSession> m_session;
    MemoryTablesPanel *m_memoryPanel = nullptr;
    DsSceneWidget *m_dsScene = nullptr;
    QTabWidget *m_viewTabs = nullptr;
    CodeEditor *m_codeEditor = nullptr;
    CodeHighlighter *m_highlighter = nullptr;

    TTrace m_traceV2;
    std::vector<Stepsnapshot> m_trace;
    std::vector<ClassView> m_classViews;
    int m_currentStep = -1;
    std::string m_lastSource;
    std::string m_language = "cpp";
    std::string m_goldenPath;

    QLabel *m_stepLabel = nullptr;
    QLabel *m_diagBanner = nullptr;
    QWidget *m_diagActions = nullptr;
    QHBoxLayout *m_diagActionsLayout = nullptr;
    KnowledgeBookWidget *m_notebook = nullptr;
    QLabel *m_backendStatus = nullptr;
    QComboBox *m_languageCombo = nullptr;
    QComboBox *m_backendCombo = nullptr;
    QPushButton *m_explainButton = nullptr;
    QPushButton *m_playButton = nullptr;
    QComboBox *m_playSpeed = nullptr;
    QTimer m_playTimer;
    bool m_playing = false;
    QFutureWatcher<TTrace> *m_runWatcher = nullptr;
    bool m_runInFlight = false;

    void buildControlBar();
    void buildRightPanel();
    void refreshBackendStatus();
    void showDiagnostics();
    KnowledgeBookWidget *notebook();
    void captureCurrentError();
    QStringList currentDsKinds() const;
    BackendChoice selectedBackend() const;
    void updateStepControls();
    void applyStep(int step, bool fromPlayback);
    void togglePlayback();
    void stopPlayback();
    void schedulePlayback();
    void onPlaybackTick();
    void updateExecutionArrows();
    const ToolchainConfig &tools() const { return m_session->tools(); }

    AiSidebar *m_aiSidebar = nullptr;
};

#endif // MAINWINDOW_H