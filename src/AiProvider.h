// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIPROVIDER_H
#define AIPROVIDER_H

#include <QJsonObject>
#include <QObject>
#include <QPair>
#include <QString>
#include <QVector>

#include <functional>

#include "AiHistory.h"
#include "EditProposal.h"

// One AI request: prompt + project root + attached files (relative path, content)
struct AiRequest
{
    QString prompt;
    QString projectRoot;
    QString model;
    // Session-level task budget: when the previous turn was force-finished after using up its
    // budget extensions, the next turn inherits that budget instead of restarting from the
    // initial one. 0 means use the default budget from the model config.
    qint64 promptTokenBudget = 0;
    // Id of the task the session is on: follow-ups and resumed runs of the same task share the
    // same daily accumulation; empty means a new task.
    QString taskId;
    // Current AI panel session id: links task records to session_id (matches task_id in the session)
    QString sessionId;
    QVector<QPair<QString, QString>> files;
    // Earlier conversation in this session, oldest first; excludes the current prompt.
    // Tool calls are kept structured (arguments/results): the HTTP backend replays them as
    // tool_calls/tool messages, the external command backend flattens them into context text.
    QVector<AiHistoryEntry> history;
    // Existing session id of the external command backend (traecli thread id): when non-empty
    // and the session still exists, `exec resume <id>` is preferred to keep the full tool
    // trace; on failure/expiry it falls back to the text history.
    QString externalSessionId;

    // Current editing state, sent with the request (very small); the model fetches content
    // through tools when needed
    QString activeFile;              // Path relative to the project root; empty if no file is open
    int selectionStartLine = -1;     // 1-based line number, -1 means no selection
    int selectionEndLine = -1;
    QString selectionText;           // Snapshot of the selection at send time (truncated to the cap)
    bool selectionTruncated = false;
    // Read the editor's current full text (including unsaved changes); empty if the editor is closed
    std::function<QString()> activeFileText;
};

// Backend capability declaration: the shared orchestration layer (AiController / MainWindow)
// branches on these instead of assuming "both backends do the same thing".
struct AiCapabilities
{
    // Who creates the workspace checkpoint and when.
    enum class Checkpoint
    {
        PerRequest,   // AiController creates one before each request (external command backend)
        PerRun,       // One per run, triggered by the shared layer
        SelfManaged   // Backend decides (built-in tool loop: once on first send / on resume)
    };

    bool inProcessTools = false;    // Tool calls and staged patches run in this process
    bool suspendResume = false;     // Supports run snapshot suspend / resume
    bool usageReport = false;       // Reports tokens / rounds / active time
    bool structuredHistory = false; // Replays history as structured messages
    bool writesWorkspace = false;   // May rewrite the workspace directly within a run
    Checkpoint checkpoint = Checkpoint::PerRequest;
};

// Unified AI backend interface: mode 1 (external command) implements it; the later HTTP model
// backends reuse the same signal set
class AiProvider : public QObject
{
    Q_OBJECT

public:
    explicit AiProvider(QObject *parent = nullptr) : QObject(parent) {}
    ~AiProvider() override = default;

    virtual QString id() const = 0;
    // Backend capabilities: the shared layer branches only on these, so one backend's
    // optimizations never silently apply to another.
    virtual AiCapabilities capabilities() const = 0;
    virtual bool isRunning() const = 0;
    virtual void send(const AiRequest &request) = 0;
    virtual void cancel() = 0;
    // Synchronous teardown at application exit: stop the process/request and wait for
    // resources to be released. The default is equivalent to cancel(); implementations
    // holding a child process must override it (no event loop during exit, so fallback
    // timers scheduled by a deferred cancel never fire).
    virtual void shutdown() { cancel(); }
    // Drop the backend's cached tool results after files were rewritten; implementations
    // without a cache can ignore this
    virtual void invalidateToolCache() {}

signals:
    void chunk(const QString &text);   // Incremental output
    // The last `chars` emitted characters are discarded (model retry / partial fragment);
    // the UI rolls back its draft
    void streamReset(int chars);
    void notice(const QString &message); // Non-fatal notice (e.g. answer cut by the length cap)
    // Transient progress hint (tool run, waiting for the model, ...); only drives the busy
    // indicator, never written to the session
    void status(const QString &text);
    // Trace of one tool execution (name / argument summary / duration / result size) for the
    // UI to show what the model is doing
    void toolEvent(const QJsonObject &event);
    // Server reported context overflow: the local estimate exceeds the real window, so the
    // UI can suggest fixing the model config
    void contextOverflow(int estimatedTokens, int configuredTokens);
    // Workspace checkpoint created by the backend itself (SelfManaged backends). The UI hangs
    // the rollback entry on the matching question.
    void checkpointCreated(const QString &id);
    // Incremental usage while running (currently traecli only): new prompt/completion/cached
    // tokens since the last report, used to refresh session totals and task records live; the
    // final settlement is still given by usage as the whole-segment total.
    void usageProgress(int promptTokens, int completionTokens, int cachedTokens);
    // Usage stats for one answer (tokens / tool calls / rounds / active time / wall time);
    // backends that do not measure it emit nothing. activeMs excludes time waiting for user
    // confirmation, wallMs includes it.
    void usage(int promptTokens, int completionTokens, int totalTokens, int toolCalls,
               qint64 activeMs, qint64 wallMs, int rounds);
    void finished();                   // Normal completion
    void failed(const QString &message); // Start failure / timeout / abnormal exit
    // This turn was force-finished after exhausting its budget extensions; promptBudget is the
    // input token budget that ended up in effect
    void budgetExhausted(qint64 promptBudget);
    // Changes suggested by the backend: single or multiple files both use this channel.
    // Single files are applied silently; multi-file edits are confirmed by AiController, which
    // also snapshots/rolls back.
    void editsProposed(const QVector<EditProposal> &edits);
};

#endif // AIPROVIDER_H
