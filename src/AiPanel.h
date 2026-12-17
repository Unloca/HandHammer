// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIPANEL_H
#define AIPANEL_H

#include "AiHistory.h"
#include "AiSessionStore.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSplitter;
class QTextBrowser;
class QTimer;
class AiBusySpinner;

// AI assistant panel: owns only the UI and local session history, no backend; MainWindow
// assembles requests and hands them to AiProvider
class AiPanel : public QWidget
{
    Q_OBJECT

public:
    explicit AiPanel(QWidget *parent = nullptr);
    ~AiPanel() override; // flush session changes still inside the debounce window on exit

    QString prompt() const;
    void setPrompt(const QString &text);
    bool includeSelection() const;
    void setIncludeSelection(bool on);
    bool includeCurrentFile() const;
    void setIncludeCurrentFile(bool on);
    // Sandbox level (bottom of the panel): visibility depends on the backend and request
    // mode; mode is read-only / workspace-write / danger-full-access
    void setSandboxOption(const QString &mode, bool visible);
    // The 「后端设置」 button dispatches by backend: TRAE CLI settings or API model management
    void setBackendSettingsTarget(bool api);
    // 「修改历史」: greyed out when there is no project directory and no in-memory record
    void setHistoryEnabled(bool on);
    // 「附带选中代码」: greyed out when the current editor has no selection
    void setSelectionAttachEnabled(bool on);
    // 「附带当前文件」: greyed out when no text/code file is open
    void setFileAttachEnabled(bool on);

    // Backend combo: row 0 is always TRAE CLI, followed by the API profile names;
    // currentRow is the combo row (0 means TRAE CLI)
    void setModels(const QStringList &backendNames, int currentRow);
    // Second-level combo for an API profile: models probed for that profile, current is
    // the active model name
    void setHttpModels(const QStringList &models, const QString &current);
    // TRAE CLI built-in models: shown only when the TRAE CLI source is selected; the
    // candidates come from `traecli models`
    void setTraecliModels(const QStringList &models, const QString &current);
    void setTraecliModelVisible(bool visible);

    void focusInput();
    // Switch the session file (called when a project directory opens/closes): flush the old
    // file first, then load the new one
    void setSessionFile(const QString &path);
    // Existing conversation of the current session as (role, body), for request context;
    // notices are not conversation and are skipped
    QVector<AiHistoryEntry> historyForRequest() const;
    // Current session id: saved with the run snapshot and used to switch back on resume
    QString currentSessionId() const;
    // External command backend session id for this session (traecli thread id); empty if none
    QString currentExternalSessionId() const;
    void setCurrentExternalSessionId(const QString &id);
    // The external session is gone (resume failed): clear only if the id still matches, so
    // a new session is not wiped by mistake
    void clearExternalSessionIfCurrent(const QString &id);
    // Model source of the session's latest request: recorded on send, silently restored by
    // the main window when switching sessions
    void setCurrentAiSource(const QString &backend, const QString &profileId,
                            const QString &model);
    QString currentAiBackend() const;
    QString currentAiProfileId() const;
    QString currentAiModel() const;
    // Switch to the session with the given id; false if it does not exist. Used to align
    // sessions before resuming a suspended run.
    bool switchSessionById(const QString &id);
    // Tool state of the current session (evidence + read ranges): handed to the Provider
    // before sending and written back afterwards.
    QString currentToolState() const;
    void setCurrentToolState(const QString &state);
    // Whether this session already has a user question: hints such as 「来源变更」 are not
    // recorded in sessions where no conversation has started yet
    bool sessionHasUserMessage() const;
    void beginExchange(const QString &prompt); // record the user question (also the session title source)
    // Attach this round's auto-created workspace checkpoint to the question just recorded;
    // the conversation then shows 「回滚到此请求前」
    void setLastUserCheckpoint(const QString &id);
    // After a successful rollback, truncate the conversation: keep the question for that
    // checkpoint and drop the answers and notices after it
    bool truncateConversationToCheckpoint(const QString &id);
    void appendChunk(const QString &text);     // incremental output (streaming)
    void discardTrailing(int chars);           // roll back the draft already shown for this round
    void appendNotice(const QString &text);    // a standalone notice line
    // Notice with a stable tag: still identifiable after a language switch and removable in
    // bulk (e.g. "source-switch")
    void appendNotice(const QString &text, const QString &tag);
    // One tool execution trace (tool name/argument summary/duration/result size), shown
    // according to the 「显示执行轨迹」 switch
    void appendToolEvent(const QJsonObject &event);
    void setRunning(bool running);             // running: disable send, enable stop
    // Update the transient status on the waiting indicator (e.g. 「正在执行命令：…」);
    // ignored once the request has ended
    void setBusyStatus(const QString &text);
    // Record the usage of one request and return the 「本会话累计」 text.
    // A negative cost means no pricing was configured for this request, so the accumulated
    // cost is marked 「部分未知」.
    // backend splits the bill per backend (openai / external); empty falls into unknown.
    QString recordUsage(int promptTokens, int completionTokens, double cost,
                        int cachedTokens = 0, const QString &backend = QString());
    // Task id of the current session: sent with the request, written back by the Provider
    // when the run ends, and reused across responses.
    QString currentTaskId() const;
    void setCurrentTaskId(const QString &taskId);
    // Active time of the previous request as text (e.g. 「8.4 秒」); recorded by setRunning(false)
    QString lastRunDurationText() const;
    // Session-level task budget: when the previous round was forced to wrap up because the
    // input token budget ran out, the final budget is recorded and reused on the next send;
    // cleared on normal completion or session switch.
    void noteBudgetExhausted(qint64 promptBudget);
    qint64 takeTaskPromptBudget();
    void clearOutput();                        // clear the content of the current session
    void retranslate();                        // refresh all visible text after a language switch
    // New session: called by the main window's 「新建会话并切换」 after confirmation
    void newSession();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

signals:
    void sendRequested();
    void cancelRequested();
    void runningChanged(bool running); // request started/ended: freeze all controls except Stop
    void settingsRequested();
    void historyRequested();
    void allowListRequested(); // open the 「命令白名单」 dialog (including the 「放行所有命令」 switch)
    void modelChanged(int row); // 0 is TRAE CLI, 1.. is the API profile index + 1
    void httpModelChanged(const QString &model); // user switched the API model in the second combo
    void httpModelEdited(const QString &model);  // manually typed a model name and pressed Enter
    void modelSettingsRequested();
    void sandboxModeChanged(const QString &mode); // user switched the sandbox level in the panel
    void traecliModelChanged(const QString &model); // user picked a TRAE CLI built-in model (empty = default)
    void traecliModelEdited(const QString &model);  // manually typed a model name and pressed Enter
    void checkpointRestoreRequested(const QString &id); // clicked 「回滚到此请求前」 below a question
    void currentSessionChanged(const QString &id); // the current session changed after switch/new/delete

private:
    // Freeze input controls while running, keeping only Stop; on release restore the real
    // availability from the session state
    void setLocked(bool locked);
    void updateBackendSettingsButton(); // refresh button text and tooltip for the current backend
    void rebuildOutput();      // timed refresh entry: replace only the tail if structure is unchanged, else rebuild
    void renderOutput();       // rebuild the whole document (render only, no save)
    void showOlderMessages();  // output paging: load one more page of earlier messages
    void updateTail();         // replace only the document tail of the last message (fast streaming path)
    void scheduleRerender();   // coalesce consecutive chunks so streaming does not rebuild the document repeatedly
    void scheduleSave();       // coalesce consecutive changes so streaming does not save per frame
    void flushPendingSave();   // save immediately (session switch / request end / destruction)
    void syncDraftToStore();   // write the current input text back to the session draft
    void loadDraftFromStore(); // restore that session's draft after switching
    // Change/command summary of this response: saved with the answer and replayed to the
    // model by historyForRequest after a restart
    void recordToolAction(const QJsonObject &event);
    void flushExchangeTrace();
    // Expand/collapse one execution trace; key is the hash of the trace message body, so the
    // same trace is found again after a re-render
    void toggleTrace(quint32 key);
    // Session cumulative usage (stored per session id, so switching sessions keeps separate bills)
    struct UsageTotals
    {
        qint64 promptTokens = 0;
        qint64 completionTokens = 0;
        qint64 cachedTokens = 0;
        double cost = 0.0;
        bool costKnown = true; // false if any request had no pricing configured
    };
    UsageTotals &currentUsageTotals();
    // Toggle only the spinner and text of the waiting indicator; the row itself keeps its
    // space (showing/hiding the whole row would make the input area jump)
    void setBusyIndicator(bool on);
    // Refresh the waiting text from elapsed time plus the current transient status; called
    // once a second while running
    void updateBusyLabel();
    // Refresh the 「会话总时长」 label: accumulated value plus the round in progress
    void updateSessionDurationLabel();
    void scrollToBottom();
    void refreshSessionCombo(); // rebuild the session combo (after new/delete/switch/search)
    int sessionRowForIndex(int index) const; // combo row -> session index (-1 if filtered out by search)
    void updateCurrentTitle();  // refresh the combo title once the first user message arrives
    void updateActionState();   // refresh Delete/Clear/Export availability from the session state
    void switchSession(int row);
    void deleteSession();
    void renameSession();
    void exportSession();
    void removeSourceSwitchNotices(); // delete all AI switch notices in the current session
    QString sessionDisplayTitle(int index) const;

    QSplitter *m_splitter = nullptr; // output/input vertical splitter: drag it to resize the input box
    QTextBrowser *m_output = nullptr;
    QPlainTextEdit *m_input = nullptr;
    QComboBox *m_sessionBox = nullptr;
    QLineEdit *m_sessionFilter = nullptr; // filter the session combo by title/message content
    QLabel *m_sessionDurationLabel = nullptr; // left of 「新建会话」: accumulated active time of this session
    QPushButton *m_newSessionButton = nullptr;
    QPushButton *m_renameButton = nullptr;
    QPushButton *m_deleteSessionButton = nullptr;
    QPushButton *m_sendButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_clearButton = nullptr;
    QPushButton *m_exportButton = nullptr;
    QPushButton *m_historyButton = nullptr;
    QPushButton *m_allowListButton = nullptr;
    QCheckBox *m_selectionCheck = nullptr;
    QCheckBox *m_fileCheck = nullptr;
    QCheckBox *m_traceCheck = nullptr; // show tool execution traces
    QComboBox *m_sandboxBox = nullptr; // traecli sandbox level: read-only / workspace-write / full access
    QString m_sandboxModeCommitted = QStringLiteral("workspace-write"); // fallback when a risky switch is canceled
    QLabel *m_modelLabel = nullptr;
    QComboBox *m_modelBox = nullptr;    // 「AI 后端」: TRAE CLI plus each API profile
    QLabel *m_httpModelLabel = nullptr; // 「模型」: second-level combo under the current API profile
    QComboBox *m_httpModelBox = nullptr;
    QString m_httpModelCommitted;        // model name in effect: distinguishes uncommitted manual input
    QLabel *m_cliModelLabel = nullptr;  // the 「TRAE CLI 模型」 label
    QComboBox *m_cliModelBox = nullptr; // TRAE CLI built-in model combo (manual input allowed)
    QString m_cliModelCommitted;        // TRAE CLI model name in effect (empty = default)
    QPushButton *m_backendSettingsButton = nullptr; // dispatches to one of the two settings dialogs by backend
    bool m_apiBackend = false;
    QWidget *m_busyRow = nullptr;      // 「转圈 + 正在思考…」 while waiting (fixed height, always reserved)
    QLabel *m_busyLabel = nullptr;
    AiBusySpinner *m_spinner = nullptr;
    QTimer *m_elapsedTimer = nullptr;  // refresh 「已运行时长」 once a second while running
    QElapsedTimer m_runClock;          // start of timing for this round's request
    QString m_runSessionId;            // session this round belongs to: switching mid-run must not bill another
    qint64 m_lastRunMs = 0;            // active time of the most recent round
    QString m_busyText;                // current transient status (e.g. 「正在执行命令：…」), no duration
    QTimer *m_rerenderTimer = nullptr;
    QTimer *m_saveTimer = nullptr;     // session save debounce, decoupled from re-rendering
    bool m_running = false; // request in progress: decides whether a status may light up the waiting indicator
    // Streaming render state: after a full rebuild, remember where the growable tail starts and
    // how many messages were written; later chunks replace only that tail instead of calling
    // setHtml on the whole document (the root cause of full-screen flicker).
    static constexpr int kMessagePageSize = 200; // messages rendered/loaded per page in the output
    int m_visibleMessageCount = kMessagePageSize; // how many recent messages are currently rendered
    int m_tailStart = 0;              // start offset of the last message in the document
    int m_renderedMessageCount = -1;  // number of messages written by the last rebuild
    quint32 m_renderedPrefixHash = 0; // fingerprint of finalized messages: catches a prefix change at equal count
    QString m_renderedTailMarkdown;   // Markdown last rendered for the tail; skip refresh if unchanged
    int m_renderedViewportWidth = -1; // output viewport width at last render (bubbles cap at half of it)
    QStringList m_exchangeActions;                   // summary lines of files written/commands run this round
    QSet<quint32> m_expandedTraces;                  // expanded execution traces (by message body hash)
    QHash<QString, UsageTotals> m_usageBySession;    // tokens and cost accumulated per session id
    qint64 m_taskPromptBudget = 0;                   // task budget carried into the next round; 0 = from model settings
    AiSessionStore m_store;
};

#endif // AIPANEL_H
