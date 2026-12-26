// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AICONTROLLER_H
#define AICONTROLLER_H

#include <QFutureWatcher>
#include <QObject>
#include <QPair>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

#include "AiHistory.h"
#include "EditProposal.h"

class AiProvider;
class ExternalCommandProvider;
class FileEditHistory;
class OpenAiCompatProvider;
struct AiRequest;

// UI capabilities needed to land AI edits: the Controller validates, confirms, commits, rolls back
// and archives, while MainWindow provides opening editors, dialogs and tree refreshes via callbacks.
struct AiEditHost
{
    std::function<QString(const QString &absolute)> readFile;
    std::function<bool(const QString &absolute)> fileExists;
    std::function<bool(const QString &absolute)> isTextFile;
    // True when the file has unsaved edits: writes/deletes must be blocked to avoid overwriting user input
    std::function<bool(const QString &absolute)> isFileDirty;
    std::function<bool(const QString &absolute, const QString &content, bool saveImmediately,
                       QString *error)> applyContent;
    // Roll back a newly created file: close the tab, delete it from disk and remove it from the index
    std::function<void(const QString &absolute)> removeCreatedFile;
    // Open and switch to a file (show a newly created file once it is on disk)
    std::function<void(const QString &absolute)> showFile;
    // Single-file change confirmation (with diff preview); true means the user accepted
    std::function<bool(const QString &absolute, const QString &oldText, const QString &newText)>
        confirmSingleEdit;
    // One-shot confirmation for multi-file changes
    std::function<bool(const QString &title, const QString &text)> confirm;
    std::function<void(const QString &message)> notify;
    // Wait message for the pre-request phase (checkpoint); empty restores the default 「正在思考…」
    std::function<void(const QString &message)> busyStatus;
    std::function<void(const QString &message, int timeoutMs)> statusMessage;
    std::function<void()> refreshActions;
    std::function<QString(const QString &absolute)> displayPath;
    // Id of the workspace checkpoint created before a request: the UI attaches the rollback entry to that prompt
    std::function<void(const QString &id)> checkpointCreated;
};

// Raw input from the UI side: the Controller applies the context policy and assembles the AiRequest.
struct AiRequestInput
{
    QString prompt;
    QVector<AiHistoryEntry> history;
    // Session-level task budget: 0 means the default budget from the model config
    qint64 promptTokenBudget = 0;
    // Current task id of the session: follow-up turns of one task accumulate together; empty creates a new task
    QString taskId;
    // Current AI panel session id: written into task records to trace back to the conversation
    QString sessionId;
    // Existing session id of the external backend; when non-empty it resumes, see AiRequest::externalSessionId
    QString externalSessionId;
    QString activeFile;              // path relative to the project root, empty means no file open
    int selectionStartLine = -1;
    int selectionEndLine = -1;
    QString selectionText;
    bool hasSelection = false;
    qint64 selectionChars = 0;
    bool includeSelection = false;   // 「包含选中代码」 on the panel
    bool includeCurrentFile = false; // 「包含当前文件」 on the panel
    std::function<QString()> activeFileText;
};

// Session entry point for AI orchestration: backend lifecycle, request assembly, applying/rolling back proposals.
class AiController : public QObject
{
    Q_OBJECT

public:
    explicit AiController(QObject *parent = nullptr);

    ExternalCommandProvider *externalProvider() const { return m_external; }
    OpenAiCompatProvider *httpProvider() const { return m_http; }

    // Active backend id: "external" (external command) / "openai" (OpenAI-compatible API)
    QString backendId() const { return m_backendId; }
    void setBackend(const QString &id);

    AiProvider *provider() const { return m_current; }
    bool isRunning() const;

    // Project root and edit-landing context are injected by MainWindow
    void setProjectRoot(const QString &root) { m_projectRoot = root; }
    void setEditHistory(FileEditHistory *history) { m_history = history; }
    void setEditHost(const AiEditHost &host) { m_host = host; }

    // Request assembly + async preparation (checkpoint): false means a request is already running.
    // true only means accepted: the request is sent after the checkpoint is built on a worker thread.
    bool sendInput(const AiRequestInput &input);

    void cancel();
    // Invalidate the current backend's tool result cache after files were rewritten
    void invalidateToolCache();
    // Program exit: stop the external command backend and cancel in-flight requests
    void shutdown();

    // Land AI proposals: one file follows the normal flow, several confirm once and roll back on failure
    void applyEdits(const QVector<EditProposal> &edits);
    // Commit within the same turn: no confirmation dialog (the caller already confirmed); on failure
    // the reason is written into error.
    // addedLines / removedLines report the line deltas actually written, for commit_edits results.
    bool applyEditsSync(const QVector<EditProposal> &edits, QString *error = nullptr,
                        int *addedLines = nullptr, int *removedLines = nullptr);
    // Revert a set of change records to their pre-change state; returns whether files actually changed
    bool rollbackRecords(const QStringList &ids);

private:
    bool applyEditsPlanned(const QVector<EditProposal> &edits, bool askConfirmation,
                           QString *error, int *addedLines = nullptr,
                           int *removedLines = nullptr);
    bool applyEditInternal(const QString &path, const QString &content,
                           bool rejectLargeFullRewrite, QString *error);
    bool applyDeletionInternal(const QString &path, QString *error);
    void appendContextFile(AiRequest &request, const QString &label, const QString &content) const;

    // Checkpoint preparation before a request: a worker thread creates it, then the request is sent
    // back on the UI thread.
    // Meanwhile cancel() only drops the pending request; it is not sent.
    struct CheckpointResult
    {
        QString id;
        QString error;
    };
    void beginCheckpointAndSend(const AiRequest &request);
    void onCheckpointFinished();
    void reportCheckpointResult(const CheckpointResult &result);
    // SelfManaged backends build their own checkpoint and report back: reuse the same UI hooks.
    void onProviderCheckpointCreated(const QString &id);

    ExternalCommandProvider *m_external = nullptr;
    OpenAiCompatProvider *m_http = nullptr;
    AiProvider *m_current = nullptr;
    QString m_backendId = QStringLiteral("external");

    QString m_projectRoot;
    FileEditHistory *m_history = nullptr;
    AiEditHost m_host;

    QFutureWatcher<CheckpointResult> *m_checkpointWatcher = nullptr;
    std::shared_ptr<AiRequest> m_pendingRequest;
    bool m_preparing = false;
    bool m_cancelPreparing = false;
};

#endif // AICONTROLLER_H
