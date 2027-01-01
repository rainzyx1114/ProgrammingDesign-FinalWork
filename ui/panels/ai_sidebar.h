#ifndef AI_SIDEBAR_H
#define AI_SIDEBAR_H

// The AI teaching assistant panel, extracted from MainWindow so the window
// only owns layout and step dispatch. Owns its widgets, its QFutureWatcher and
// its conversation state; talks to the single AIAnalyzer inside TraceSession.
//
// Grounding: every request carries a context built by ai_context_builder from
// the real trace, plus up to two notebook entries retrieved with TF-IDF. With
// no API key, "解释这一步" falls back to a rule-based offline explanation that
// is explicitly labelled 离线模式.

#include <QFutureWatcher>
#include <QWidget>
#include <functional>
#include <string>

#include "ai_analyzer.h"
#include "trace_model.h"

class QSplitter;
class QTextBrowser;
class QTextEdit;
class QPushButton;
class QLabel;
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class TraceSession;
class KnowledgeBookWidget;

class AiSidebar : public QWidget
{
    Q_OBJECT
public:
    AiSidebar(QSplitter *hostSplitter, TraceSession *session, QWidget *parent = nullptr);
    ~AiSidebar() override;

    void setNotebook(KnowledgeBookWidget *nb) { m_notebook = nb; }
    void setSource(const std::string &src) { m_source = src; }
    void setTrace(const TTrace &trace);
    void setCurrentStep(int step) { m_currentStep = step; }

    AnalysisMode mode() const { return m_mode; }
    bool isBusy() const { return m_requestInFlight; }

    // First analysis after a run; no-op without an API key.
    void analyzeCurrent();
    // 「解释这一步」: grounded AI question, or offline rule-based explanation.
    void explainCurrentStep();

    // Cancels any in-flight request and waits for the worker to finish. Call
    // from ~MainWindow before the TraceSession is destroyed.
    void shutdown();

public slots:
    void on_aiModeButton_clicked();
    void on_aiToggleButton_clicked();
    void on_aiSendButton_clicked();
    void on_aiStopButton_clicked();

signals:
    void modeChanged(AnalysisMode mode);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void appendChatMessage(const QString &sender, const QString &htmlContent);
    QString formatAIResponse(const AIAnalysisResult &result);
    QString renderAIResponse(const AIAnalysisResult &result);
    void beginAIRequest(const std::function<AIAnalysisResult()> &work);
    void updateRequestState();
    void askAI(const QString &question);
    void collapseSidebar();
    void expandSidebar();
    QString retrievalQuery(const QString &question) const;
    std::string buildGroundedContext(const QString &question, int step) const;

    TraceSession *m_session = nullptr;
    KnowledgeBookWidget *m_notebook = nullptr;
    QSplitter *m_host = nullptr;

    std::string m_source;
    TTrace m_trace;
    int m_currentStep = -1;

    QWidget *m_aiHeaderArea = nullptr;
    QWidget *m_aiContentArea = nullptr;
    QTextBrowser *m_aiChatDisplay = nullptr;
    QTextEdit *m_aiInputEdit = nullptr;
    QPushButton *m_aiSendButton = nullptr;
    QPushButton *m_aiStopButton = nullptr;
    QPushButton *m_aiToggleButton = nullptr;
    QPushButton *m_aiModeButton = nullptr;
    QLabel *m_aiLoadingLabel = nullptr;
    QLabel *m_aiModeLabel = nullptr;
    QLabel *m_aiWelcomeLabel = nullptr;
    QLabel *m_aiTitleLabel = nullptr;
    QGraphicsOpacityEffect *m_contentOpacity = nullptr;
    QPropertyAnimation *m_fadeAnimation = nullptr;
    QSplitter *m_aiInputSplitter = nullptr;

    bool m_expanded = true;
    QList<int> m_savedSplitterSizes;
    AnalysisMode m_mode = AnalysisMode::AI_TEACHING;
    bool m_requestInFlight = false;
    bool m_firstAnalysisDone = false;
    bool m_stopRequested = false;
    QString m_chatHtml;
    QFutureWatcher<AIAnalysisResult> *m_watcher = nullptr;
};

Q_DECLARE_METATYPE(AIAnalysisResult)

#endif // AI_SIDEBAR_H