// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef OPENAICOMPATPROVIDER_H
#define OPENAICOMPATPROVIDER_H

#include "AiProvider.h"
#include "CodeIndexSnapshot.h"
#include "CommandAllowList.h"
#include "IndexBuilder.h"
#include "ProjectTools.h"
#include "PromptBuilder.h"
#include "RunStore.h"
#include "TaskStore.h"

#include <QByteArray>
#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QPair>
#include <QSslCertificate>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class AgentLoop;
class CommandRunner;
class HttpStreamTransport;
class PatchApplier;
class RunStore;

// AI backend that talks HTTP directly: it targets the OpenAI-style /chat/completions API,
// so any service speaking that protocol (OpenAI, DeepSeek, Qwen, local vLLM/Ollama, ...) works.
// It only orchestrates: tool registration goes to PatchApplier / CommandRunner, networking to HttpStreamTransport.
class OpenAiCompatProvider : public AiProvider
{
    Q_OBJECT

public:
    struct Config
    {
        QString baseUrl = QStringLiteral("https://api.openai.com/v1"); // Root URL; /chat/completions is appended
        QString apiKey;                                                // Bearer token
        QString model = QStringLiteral("gpt-4o-mini");
        QString systemPrompt;                                          // Optional; empty means no system message
        int timeoutSec = 120;
        int maxRetries = 2;      // Max retries for retryable errors (network failure / 408 / 429 / 5xx)
        bool stream = true;      // Streaming: show text as it is generated
        bool allowEdits = false; // Let the model propose whole-file rewrites via ```edit path=... blocks
        // C4-1: after stashing C/C++ edits, auto-verify with -fsyntax-only and feed failures back in the same turn.
        // On by default; when off, apply_patch never launches the compiler.
        bool patchVerify = true;
        // Model context window in tokens. AgentLoop uses it to estimate and trim context before each turn.
        int contextTokens = 128000;
        // P2-4: tokenizer name used for budget estimation. Empty or "heuristic" uses the built-in
        // weighted estimate; other values are a schema reserved for exact tokenizers and unknown
        // values fall back to heuristic.
        QString tokenizer;
        // Let the model call read-only file tools (read file / list files) via Function Calling.
        // Once enabled, each answer may contain several rounds of "request tool -> run locally -> request again",
        // driven by AgentLoop.
        bool enableTools = false;
        int maxToolRounds = 128; // Hard cap on tool rounds, so the model cannot call the same tool over and over;
                                // in practice hy4 needs 7~8 rounds to pin down one piece of C++ logic
                                // (multiple calls can run in parallel per round), and 8 rounds cut it off
                                // right after reading the source, before any patch.
                                // At about 5/8 it is asked to converge; at the hard cap tools are disabled to force a wrap-up.
        // Cumulative input token budget for a single answer. Every round resends the full context, so
        // rounds alone cannot bound the cost; 0 means unlimited, and hitting the limit also goes to a
        // wrap-up answer instead of failing.
        // Measured: one read-only evaluation reaches 1.6M input tokens without a budget, so the default is a
        // tighter 400K: normal coding tasks stay well below it, and going over requires user confirmation.
        int maxPromptTokens = 400000;
        // Let the model request local command execution (whitelisted programs only, each run confirmed in a dialog)
        bool allowCommands = false;
        // TOFU certificate pinning: active only when tlsPinHost matches the host in baseUrl;
        // tlsPins is the fingerprint set for that host, and any match passes.
        // On first connect the actual fingerprint comes back via tlsPinLearned, for the upper layer to persist.
        QString tlsPinHost;
        QStringList tlsPins;
    };

    explicit OpenAiCompatProvider(QObject *parent = nullptr);
    ~OpenAiCompatProvider() override;

    void setConfig(const Config &config) { m_config = config; }
    Config config() const { return m_config; }

    // Explicit capability probe: whether "stash and write file edits" really works right now.
    // Unlike reading the allowEdits switch in isolation, it also requires a resolvable project
    // root, otherwise edit tools cannot map relative paths onto disk and would only answer
    // no project open.
    // This is the single test for registering edit tools, composing edit prompts, and parsing
    // whole-file rewrites (since v14 nothing reads the switch directly).
    bool canEdit() const;

    // Injects the current project's index snapshot; empty means no usable index and index tools are not registered
    void setIndexSnapshot(const CodeIndexSnapshotPtr &snapshot) { m_index = snapshot; }

    // Injects the command allow list; empty means nothing is auto-approved and every command still needs confirmation
    void setCommandAllowList(CommandAllowList *list);

    // Files with unsaved editor changes: both the stash baseline and the commit must skip them,
    // otherwise the user's in-progress edits get overwritten as "old disk content".
    using DirtyChecker = std::function<bool(const QString &absolute)>;
    void setDirtyChecker(DirtyChecker checker);

    // After discarding the stash, reload open editors that have no unsaved changes from disk;
    // otherwise read_file still prefers the stale buffer and the discard looks like a no-op.
    using EditorReloader = std::function<bool(const QString &absolute)>;
    void setEditorReloader(EditorReloader reloader);

    QString id() const override { return QStringLiteral("openai"); }
    AiCapabilities capabilities() const override;
    bool isRunning() const override { return m_active; }
    // Workspace checkpoint ownership: when enabled, this backend creates one at run start and at resume.
    // Headless direct calls (eval / probes) leave it off so they do not scan the whole workspace per request.
    void setWorkspaceCheckpointEnabled(bool enabled) { m_checkpointEnabled = enabled; }
    void send(const AiRequest &request) override;
    // Resumes a suspended run from `<projectRoot>/.handhammer/runs/<runId>.json`:
    // history, evidence, and stashed patches are restored, then a continue instruction is appended.
    bool resumeRun(const AiRequest &request, const QString &runId, QString *error = nullptr);
    // Current panel session id: stored as session_id in the run snapshot, and used to switch back on resume.
    void setSessionId(const QString &id) { m_sessionId = id; }
    // Session-level tool state (evidence ledger + read ranges) persisted with ai_sessions.json:
    // injected before sending, and the UI writes toolStateJson() back to the session when the request ends.
    void setSessionContext(const QString &sessionId, const QString &toolState);
    // Serializes the current evidence and read coverage to compact JSON; empty without tools or reusable state.
    QString toolStateJson() const;
    // reread_ratio and raw counters of the last answer, for logs and probe assertions.
    qreal lastRereadRatio() const;
    ReadStats lastReadStats() const { return m_readStats; }
    // Result of the last run: the UI uses it to offer "继续" after a timeout suspension.
    QString lastRunId() const { return m_lastRunId; }
    bool lastRunSuspended() const { return m_lastRunSuspended; }
    // Full snapshot of the last run (defaults when reading fails), used to show a cost summary afterwards.
    RunRecord lastRunRecord() const;
    // Cached-hit tokens accumulated by this answer (current run); when usage arrives the run is not on
    // disk yet, so lastRunRecord cannot be used (there is no run id at that point).
    int lastCachedTokens() const;
    // Run id currently executing (available right after start); headless entries print it before the
    // process is killed so --resume can continue. Empty when not started.
    QString currentRunId() const;
    // Today's totals and quota for the current task: the UI shows accumulated cost and remaining quota.
    QString currentTaskId() const { return m_taskId; }
    TaskRecord currentTask() const { return m_taskRecord; }
    TaskLimits currentTaskLimits() const { return m_taskLimits; }
    void cancel() override;
    void shutdown() override; // Exit path: reap command processes synchronously instead of after 3 s
    // Drops cached tool results after a file is rewritten (the base class does nothing)
    void invalidateToolCache() override;
    // First-connect confirmation: accepting records the fingerprint and resends (body not sent yet); rejecting aborts
    void resolveTlsTrust(bool accepted);
    // Outcome for a stored-pin mismatch: accepting appends the new pin and resends; rejecting aborts.
    // In tool mode this is handed over to AgentLoop.
    void resolveTlsPinUpdate(bool accepted);
    // Command confirmation result: on rejection the reason goes back to the model as the tool result
    void resolveCommand(bool allowed);
    // Same as above with an allow scope: when scope is not Once, the command is recorded in the allow list
    void resolveCommand(bool allowed, CommandAllowScope scope);
    // Same-turn commit result: applied says whether the UI wrote the stashed edits to disk;
    // error is used only on failure. On success the stash is cleared and the model may run_build in the same answer.
    void resolveCommit(bool applied, const QString &error = QString(), int addedLines = 0,
                       int removedLines = 0);
    // Probe only: injects a cap on the active duration of one answer (milliseconds).
    void setTotalTimeoutForTesting(int ms);
    // Whether a same-turn commit is awaiting confirmation (the request may already be canceled while the dialog queues)
    bool hasPendingCommit() const;
    // Call-budget result: continueAnswer=true adds rounds/tokens and continues; false wraps up
    void resolveBudget(bool continueAnswer);

    // Completes the base URL into a chat endpoint; returns it unchanged if it already ends with /chat/completions
    static QString chatCompletionsUrl(const QString &baseUrl);

signals:
    // Leaf public-key fingerprint learned on first connect (or host change), for the settings layer.
    void tlsPinLearned(const QString &host, const QString &pinSha256,
                       const QSslCertificate &certificate);
    // The stored fingerprint does not match this handshake: the request was aborted before the body was
    // sent, and the UI warns about it.
    void tlsPinMismatch(const QString &host, const QStringList &expectedPins,
                        const QString &actualPin, const QSslCertificate &certificate);
    // First connect (or host change): the UI must confirm whether to record this certificate fingerprint before sending
    void tlsTrustRequired(const QString &host, const QSslCertificate &certificate);
    // Model requests a command run: the UI shows the full command, risk level, and the model's
    // explanation, then calls resolveCommand once the user confirms. Low-risk read-only commands never
    // get here (local rules approve them directly).
    void commandApprovalRequested(const QString &command, const QString &workingDir,
                                  const QString &program, int riskLevel,
                                  const QString &riskReason, const QString &purpose);
    // Model asks to write this turn's stashed edits to disk now (commit_edits): after the UI confirms
    // and writes, it calls resolveCommit with the result. summary describes file and line changes;
    // reason is the model's explanation.
    void commitApprovalRequested(const QVector<EditProposal> &edits, const QString &summary,
                                 const QString &reason);
    // Tool rounds or token budget exhausted: the UI asks the user whether to continue (add budget) or
    // wrap up, then calls resolveBudget. extensionsUsed/maxExtensions let the UI warn about the
    // "最后一次追加" being the last one.
    // With no UI receiver it wraps up automatically.
    void budgetApprovalRequested(const QString &reason, int round, qint64 promptTokens,
                                 int extensionsUsed, int maxExtensions);
    // Extensions used up, wrap-up is mandatory: promptBudget is the input token budget finally in effect.
    void budgetExhausted(qint64 promptBudget);

private:
    QJsonArray buildMessages(const AiRequest &request) const;
    QByteArray buildRequestBody(const AiRequest &request) const;
    // Shared PromptBuilder options; buildMessages / buildRequestBody / prefix measurement all use one copy.
    // An empty projectRoot means use m_projectRoot: the headless CLI only sets the root inside the request,
    // so it must be passed explicitly.
    PromptBuilder::Options promptOptions(const QString &projectRoot = QString()) const;

    void startAgentRequest(const AiRequest &request);
    // Task identity and today's quota: prepares the TaskStore record and hands the totals to AgentLoop.
    // Returns false on failure (parent directory not writable, corrupt task file, etc.).
    // A non-null resumeRecord means a resumed run: this run's usage/rounds continue from the parent
    // snapshot, so the task gate first subtracts what the parent run already counted to avoid
    // double-charging the same usage.
    bool prepareTaskBudget(const AiRequest &request, QString *error = nullptr,
                           const RunRecord *resumeRecord = nullptr);
    // Adds this run's delta to the task record; on resume, subtract the parent baseline first.
    void recordTaskUsage(int promptTokens, int completionTokens, int toolCalls, int rounds,
                         qint64 activeMs);
    void setTaskUsageBase(const RunRecord &record);
    // SelfManaged checkpoint: the run starts only after the checkpoint finishes on the worker thread,
    // so the UI is never blocked.
    struct RunCheckpointResult
    {
        QString id;
        QString error;
    };
    void beginRunCheckpoint(const AiRequest &request, bool resume);
    void onRunCheckpointFinished();
    void configureAgent(const AiRequest &request);
    void registerFileTools(const AiRequest &request);
    void registerContextTools(const AiRequest &request); // Current file / selection (zero-argument tools)
    void registerSystemInfoTool(); // Registers the local hardware/toolchain query tool (read-only)
    void registerIndexTools(); // Registers read-only query tools backed by the code index
    void registerDiagnosticsTool(); // Registers the single-file syntax check tool (clang -fsyntax-only)
    void registerGitTools();        // Registers structured git_status / git_diff (including this turn's overlay)
    // With tool calling off, some models write tool calls as plain text: say so explicitly so the answer
    // does not look like it died silently
    void notifyToolCallLeak();
    void extractEditProposals();
    // Truncated output yields no whole-file rewrites: half a file must never reach disk.
    // Returns true when rewrite proposals were actually discarded (so the caller does not report truncation twice).
    bool extractEditProposalsIfComplete(bool truncated);

    // Builds the repo map (main symbols + approximate refs) from the index, cached by snapshot pointer.
    QString repoMapText() const;

    // ---- Cross-answer evidence summary ----
    void recordEvidence(const QJsonObject &evidence);
    QString evidenceLedgerText() const;
    QJsonArray evidenceJson() const;
    QJsonArray readCoverageJson() const;
    // When aging moves read results out of the context, drop the matching coverage ranges too; otherwise a
    // re-read only returns a short stub.
    void dropReadCoverage(const QString &path, const QJsonArray &ranges);
    // Records ranges dropped by aging so a later re-read counts them in refetch_bytes.
    void recordDroppedCoverage(const QString &relative, const ReadCoverage &coverage,
                               QVector<QPair<int, int>> ranges);
    // Drops the whole persisted tool_state when it belongs to a different project root (project switched).
    void loadToolState(const QString &json, const QString &root);
    void rebuildCoverageFromEvidence();

    // Evidence for one file: the disk mtime at the last read and the accumulated covered line ranges.
    // When the file mtime changes these ranges are invalidated, so stale content is never used as proof.
    struct EvidenceEntry
    {
        QString path;
        QString tool;
        QDateTime fileTime;
        QDateTime verifiedAt;
        int totalLines = 0;
        QVector<QPair<int, int>> ranges;
    };

    Config m_config;
    AgentLoop *m_agent = nullptr;
    std::unique_ptr<RunStore> m_runStore;
    PatchApplier *m_patches = nullptr;
    CommandRunner *m_commands = nullptr;
    HttpStreamTransport *m_transport = nullptr;
    CodeIndexSnapshotPtr m_index;   // Index snapshot of the current project, for index-backed tools
    DirtyChecker m_dirtyChecker;
    EditorReloader m_editorReloader;
    QString m_projectRoot;          // Project root in tool mode, used to bound the readable scope
    QString m_sessionId;            // Current panel session id, stored with the run snapshot
    QString m_lastRunId;            // Run id of the last answer (empty without tools)
    bool m_lastRunSuspended = false; // Whether the last answer ended suspended
    // Today's totals for the current task. The task record is stored apart from run snapshots and
    // survives run cleanup.
    QString m_taskId;
    TaskRecord m_taskRecord;
    TaskLimits m_taskLimits;
    // Baseline already counted into the task by the parent run on resume; this run's usage continues from
    // it, so only the delta is booked.
    qint64 m_taskUsageBasePromptTokens = 0;
    qint64 m_taskUsageBaseCompletionTokens = 0;
    int m_taskUsageBaseToolCalls = 0;
    int m_taskUsageBaseRounds = 0;
    qint64 m_taskUsageBaseActiveMs = 0;
    // Cross-answer evidence summary. Accumulated within one session; cleared on project switch or a new session.
    QHash<QString, EvidenceEntry> m_evidence;
    QString m_evidenceRoot;         // Project root that paths in m_evidence are relative to
    // Cross-answer read coverage. Stored with the session alongside the evidence ledger; invalidated when a
    // file's mtime/size changes.
    QHash<QString, ReadCoverage> m_readCoverage;
    // Read ranges dropped by turn-age aging within this answer and not yet fetched again (verified by file identity).
    QHash<QString, DroppedCoverage> m_droppedCoverage;
    ReadStats m_readStats;          // Read metrics for one answer, reset in send()
    int m_privilegedCalls = 0;      // Commands/commits needing confirmation, kept in the run snapshot
    QString m_sessionToolState;     // Tool state last persisted for the current session (JSON)
    QString m_toolStateSession;     // Session id that m_readCoverage / m_evidence are aligned with
    QJsonArray m_pendingApprovals;  // Summaries of pending command/commit approvals, stored with the run snapshot
    // Building the repo map reads several source files, so cache it by index snapshot pointer to avoid
    // recomputing within one request.
    mutable QString m_repoMapCache;
    mutable const CodeIndexSnapshot *m_repoMapKey = nullptr;
    bool m_active = false;          // Whole-request state from send() to the terminal state (incl. backoff)
    bool m_usingAgent = false;
    QString m_fullText;             // Assistant text accumulated so far, for parsing edit blocks
    // SelfManaged checkpoint: enabled on the UI path only; during checkpointing the run has not started yet.
    bool m_checkpointEnabled = false;
    bool m_checkpointPending = false;
    bool m_checkpointResume = false;
    AiRequest m_pendingRequest;     // Request to start once the checkpoint is done
    RunRecord m_pendingResumeRecord;
    QFutureWatcher<RunCheckpointResult> *m_checkpointWatcher = nullptr;
};

#endif // OPENAICOMPATPROVIDER_H
