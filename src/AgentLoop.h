// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AGENTLOOP_H
#define AGENTLOOP_H

#include <QByteArray>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QSslCertificate>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include "RunStore.h"
#include "TokenBudget.h"
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

// Async closed loop for structured tool calls (function calling).
//
// One round = one /chat/completions request. When the model returns tool_calls, the matching
// tools run locally and synchronously, the assistant message plus role=tool results are appended
// to messages, and the next round starts, until the model produces a plain answer. The whole flow
// is chained by QNetworkReply::finished callbacks: no blocking loop and no nested event loop, so
// the UI never freezes.
//
// So that large-context requests are not killed by a whole-round absolute timeout, requests use
// SSE streaming: text and tool_calls arguments accumulate per chunk and tools run once a round is
// complete; an idle timeout guards the gaps between chunks.
class AgentLoop : public QObject
{
    Q_OBJECT

public:
    // Cancel token: async tools attach "what to do on cancel" themselves, instead of the backend
    // hard-coding per-tool cleanup in cancel(). Use it only on the thread that created it (the UI thread).
    class CancelToken
    {
    public:
        CancelToken() = default;
        bool isCancelled() const;
        // Register a cancel callback; invoked synchronously right away if the token is already cancelled
        void onCancel(std::function<void()> fn) const;

    private:
        struct State
        {
            bool cancelled = false;
            QVector<std::function<void()>> callbacks;
        };
        std::shared_ptr<State> m_state;
        friend class AgentLoop;
    };

    // Local tool: receives the arguments from the model (a JSON object) and returns any JSON result
    using ToolFn = std::function<QJsonObject(const QJsonObject &args)>;
    // Async tool: returns immediately and reports the result through done. token is used for
    // cancellation cleanup (e.g. ending a running child process); while it waits, later tool calls
    // and the next request are paused.
    using AsyncToolFn = std::function<void(const QJsonObject &args, CancelToken token,
                                           std::function<void(const QJsonObject &)> done)>;
    // Concurrency grouping key for async tools, derived from the arguments. A non-empty key means
    // this call may run in parallel with other async tools in the same batch that have distinct
    // keys (B3); an empty key means this call runs alone and is left out of batching (e.g. commits).
    using AsyncGroupFn = std::function<QString(const QJsonObject &args)>;
    // Line-count probe before a whole-file rewrite: returns the current line count of the target
    // file, or -1 if it is missing or unreadable. Injected by the provider (needs the project root)
    // to block in-turn whole-file rewrites of large files.
    using FileLineResolver = std::function<int(const QString &path)>;

    explicit AgentLoop(QObject *parent = nullptr);
    ~AgentLoop() override;

    void setEndpoint(const QUrl &url, const QString &apiKey, const QString &model,
                     const QString &tlsPinHost = QString(),
                     const QStringList &tlsPins = QStringList());
    void setMessages(const QJsonArray &messages); // Complete conversation including the system message
    // Inject the line-count probe for whole-file rewrites; without it there is no in-turn blocking.
    void setFileLineResolver(FileLineResolver resolver) { m_fileLineResolver = resolver; }
    // Model context window (tokens). Before each round the total is estimated against it and
    // trimmed in stages; on overflow an aggressive trim is tried once before retrying.
    void setContextTokens(int tokens) { m_contextTokens = qMax(4096, tokens); }
    // Tokenizer used for budget estimation. A built-in weighted heuristic is the default; an
    // unknown name falls back to heuristic instead of disabling the budget. dataPath is a reserved
    // field for an exact tokenizer.
    void setTokenizerSpec(const TokenizerSpec &spec) { m_tokenEstimator.setSpec(spec); }
    TokenizerSpec tokenizerSpec() const { return m_tokenEstimator.spec(); }
    // Soft/hard caps on tool-call rounds. The soft cap is 5/8 of the hard cap (128 rounds -> 80
    // rounds); when reached, a "please converge and give a conclusion" hint is injected. Only the
    // hard cap ends the tool phase and forces a wrap-up, so the run does not fail halfway.
    void setMaxRounds(int rounds)
    {
        m_maxRounds = qMax(1, rounds);
        m_softRounds = qMax(1, m_maxRounds * 5 / 8);
    }
    // Cumulative input token budget for one answer. The full context is resent every round, so a
    // round cap alone cannot bound cost; 0 means unlimited. Once reached, a wrap-up answer is
    // produced rather than failing outright.
    void setMaxPromptTokens(qint64 tokens) { m_maxPromptTokens = qMax<qint64>(0, tokens); }
    // Task-level budget: used* is the accumulation from earlier runs today, max* is today's total
    // allowance (0 means unlimited). The per-answer gate stays; this adds a cross-run total check,
    // and hitting the task allowance follows the same confirm/wrap-up flow as the per-answer budget.
    struct TaskBudget
    {
        qint64 usedPromptTokens = 0;
        qint64 usedCompletionTokens = 0;
        qint64 usedActiveMs = 0;
        int usedRounds = 0;
        qint64 maxPromptTokens = 0;
        int maxRounds = 0;
        qint64 maxActiveMs = 0;
    };
    void setTaskBudget(const TaskBudget &budget) { m_taskBudget = budget; }
    // Adds to today's task allowance when the user chooses to continue.
    void extendTaskBudget(qint64 promptTokens, int rounds, qint64 activeMs);
    // The task identity is generated by the provider and reused across the session; update_task_state
    // also registers one on first use.
    void setTaskId(const QString &taskId) { m_taskId = taskId; }
    QString taskId() const { return m_taskId; }
    void setRequestTimeout(int sec) { m_timeoutSec = qMax(1, sec); }
    // Active-time cap for one whole answer (ms). 30 minutes by default; probes may inject a smaller value.
    void setTotalTimeoutMs(int ms) { m_totalTimeoutMs = qMax(50, ms); }
    // Run record persistence (optional): injected by the provider before each answer.
    void setRunStore(RunStore *store) { m_runStore = store; }
    // Provider-side data added before the snapshot is written (evidence, staged patches, pending approvals).
    void setRunStateAugment(std::function<void(RunRecord &)> augment)
    {
        m_runStateAugment = std::move(augment);
    }
    void setSessionId(const QString &sessionId) { m_sessionId = sessionId; }
    // Backend that owns the run snapshot: the resume entry checks it to decide whether the current
    // backend can continue the run.
    void setProviderId(const QString &providerId) { m_providerId = providerId; }
    QString runId() const { return m_runId; }
    // Cache-hit tokens accumulated in this answer (current run): the run snapshot is not yet
    // written when usage arrives, so the backend needs this live value to show the cache hit rate
    // in 「本轮用量」.
    int usageCachedTokens() const { return m_usageCachedTokens; }
    // Current question round. Tools run inside a round, so per-round metrics like refetch can use it.
    int currentRound() const { return m_round; }
    // Suspend at a run boundary and persist; does not end the answer, the caller decides how to wrap up.
    void suspend(const QString &reason);
    // Resume from a suspended snapshot: history, round and usage continue, then a resume
    // instruction is appended and sent.
    bool resumeFrom(const RunRecord &record, const QString &instruction = QString());
    // Re-registering a tool with the same name overrides the old implementation, so the tool table
    // does not keep growing across sends.
    // Not cacheable by default: only pure read-only tools declared with cacheable=true reuse results.
    // Tools with side effects (file writes, commands) must neither reuse old results nor keep a cache
    // after they run.
    void registerTool(const QString &name, const QString &description,
                      const QJsonObject &parameters, ToolFn fn, bool cacheable = false);
    // Plan / todo tool: only updates the structured state of this run and persists the snapshot, it
    // never writes the workspace. On resume, resumeFrom() injects the unfinished items into the
    // resume prompt.
    void registerTaskStateTool();
    // When groupFn is non-null, this async call carries a concurrency grouping key: AgentLoop runs
    // the immediately following async calls with distinct keys in one batch in parallel; a repeated
    // key or no key (empty string) runs alone.
    void registerAsyncTool(const QString &name, const QString &description,
                           const QJsonObject &parameters, AsyncToolFn fn,
                           AsyncGroupFn groupFn = {});
    // Clear the tool table: tools are re-registered per request, so a tool disabled by turning off its
    // switch cannot stay available from the previous turn
    void clearTools();

    // Some compatible implementations (measured on Tencent Cloud TokenHub's hy4) occasionally write
    // tool calls into the prose: structured tool_calls is empty, yet the text still holds markers like
    // `to=functions.xxx (commentary)` or `</tool_call:...>`. Such fragments are detected so they are
    // not mistaken for a normal answer that silently ends the conversation.
    static bool looksLikeToolCallLeak(const QString &text);

    void start();
    void cancel();
    // Invalidate the tool result cache within this answer. When changedPath is non-empty, only
    // queries for that file/directory and project-level queries (full-text search, reference lookup)
    // are invalidated; reads of other files remain usable.
    void invalidateToolCache(const QString &changedPath = QString());
    // First-connection confirmation result: on accept, record the pin and resend the current round;
    // on reject, stop.
    void resolveTlsTrust(bool accepted);
    // Result when the saved pin does not match this handshake: on accept, append the new pin and
    // resend the current round; on reject, end this answer. Until this confirmation arrives,
    // AgentLoop stays in a waiting state.
    void resolveTlsPinUpdate(bool accepted);
    // Budget-exhausted confirmation result: with continueAnswer=true, add round/token budget and
    // continue; with false, wrap up under the original budget. Wraps up automatically when no UI
    // receives budgetLimitReached.
    void resolveBudget(bool continueAnswer);
    bool isRunning() const { return m_active; }
    // Pause the active timer and total duration while waiting for command/commit confirmation; may
    // nest, and the remaining allowance resumes once all confirmations are done.
    void pauseForApproval();
    void resumeAfterApproval();
    // True when wrapping up after a timeout: the caller must not commit staged changes, only keep them pending.
    bool stagedCommitSuppressed() const { return m_suppressStagedCommit; }

signals:
    void chunk(const QString &text);   // Incremental output (including the preamble of tool rounds)
    // The `chars` characters already shown in this round are discarded (retry / fragment); the UI
    // must roll back its draft
    void streamReset(int chars);
    void status(const QString &text);  // Transient status hint during tool execution
    // Usage for one answer: token fields are 0 when the gateway returns no usage, while tool counts
    // and timings are always valid. activeMs only accumulates time actually working (requesting the
    // model, running tools) and excludes time waiting for the user; wallMs is wall-clock time from
    // start to finish, and the difference is the waiting/suspended time.
    void usage(int promptTokens, int completionTokens, int totalTokens, int toolCalls,
               qint64 activeMs, qint64 wallMs, int rounds);
    void finished();
    void failed(const QString &message);
    // Server ended with finish_reason=length: this answer was truncated, so the caller should drop
    // unconfirmed staged changes
    void responseTruncated();
    // Server reported context overflow: estimatedTokens is the local estimate for this request and
    // configuredTokens is the configured window. The upper layer can suggest tuning the model's
    // window closer to its real value.
    void contextOverflow(int estimatedTokens, int configuredTokens);
    // Trace of one tool execution: name, argument summary, duration, cache hit, result size, etc., for the UI
    void toolEvent(const QJsonObject &event);
    // One successful file-level read-only tool call. The provider uses it to maintain the
    // cross-answer evidence summary: it records the path, the line ranges read and the on-disk mtime
    // at that moment, so the next answer can skip unchanged files.
    void evidenceObserved(const QJsonObject &evidence);
    // A read_file result was aged out of the context. The provider should drop read coverage for
    // those ranges as well: the content is no longer in context, and returning an "already read"
    // stub would only force the model to re-read with force=true.
    void readCoverageDropped(const QString &path, const QJsonArray &ranges);
    // Leaf certificate public-key fingerprint learned on first connection (or host change)
    void tlsPinLearned(const QString &host, const QString &pinSha256,
                       const QSslCertificate &certificate);
    // The saved pin does not match this handshake; the request was aborted before the body was sent
    void tlsPinMismatch(const QString &host, const QStringList &expectedPins,
                        const QString &actualPin, const QSslCertificate &certificate);
    // First connection (or host change): the UI must confirm recording this certificate's pin before sending
    void tlsTrustRequired(const QString &host, const QSslCertificate &certificate);
    // Tool rounds or token budget exhausted: the UI should let the user decide whether to continue
    // (adding budget) or wrap up. extensionsUsed/maxExtensions give the number already added and the
    // total cap, so the UI can announce the last extension. With no receiver connected, AgentLoop
    // wraps up automatically so a UI-less run cannot hang.
    void budgetLimitReached(const QString &reason, int round, qint64 promptTokens,
                            int extensionsUsed, int maxExtensions);
    // Extensions used up, so this answer must wrap up: promptBudget is the input token budget that
    // ended up in effect, letting the upper layer carry it into the next turn of the same task instead
    // of restarting from the initial budget.
    void budgetExhausted(qint64 promptBudget);

private:
    struct Tool
    {
        QString name;
        QString description;
        QJsonObject parameters;
        ToolFn fn;
        AsyncToolFn asyncFn;
        AsyncGroupFn asyncGroupFn; // Empty means this async tool runs alone (no concurrent batch)
        bool cacheable = true;
    };

    void runNextToolCall();   // Run this round's tool_calls in order; continues here once async tools finish
    void finishToolRound();   // All tools of this round are done; move on to the next model request
    void recordToolResult(const QString &callId, const QString &requestedName,
                          const QString &executedName, bool argsValid, bool cacheHit,
                          qint64 elapsedMs, const QJsonObject &result,
                          const QJsonObject &args = QJsonObject());
    // Report usage once before the terminal state: tokens accumulate from the server's usage chunks,
    // tool counts and timings are measured locally
    void reportUsage();

    void sendNext();          // Start the next round (the only entry point)
    void postRound();         // Post one round with the current messages (reused by retries, consumes no round)
    void onTlsHandshake();    // Verify the certificate pin after the handshake, before the body is sent
    void scheduleRetry(const QString &reason); // Backoff retry for transient failures
    void onReplyFinished();
    void onReadyRead();       // SSE chunk arrived: accumulate text and tool_calls
    void onStreamIdle();      // No data for a long time between chunks
    void processSseBuffer(bool atEnd);
    void processSseLine(const QByteArray &line);
    void finishStreamRound(int httpStatus, qint64 elapsedMs);
    void resetStreamState();
    void retractStreamedText(); // Roll back only the UI draft, keeping m_streamText (tool rounds need it)
    void retractStreamedChars(int chars); // Roll back only the last chars characters (targeted, avoids a full flicker)
    void discardStreamedText(); // Drop what this round already streamed to the UI
    // While waiting for user confirmation (certificate/budget), pause the active timer and the total
    // duration countdown; resumeActiveTime(extendTotal=true) means the user explicitly extended the
    // budget, so the full total duration is granted again.
    void pauseActiveTime();
    void resumeActiveTime(bool extendTotal);
    qint64 activeElapsedMs() const;
    // True when the output degenerates into very low-entropy repetition such as "call. call. call."
    bool looksDegenerate(const QString &text) const;
    // This round's response body exceeded the cap: record its composition (text/tool arguments/stream
    // mode) and retry
    void retryOversizeResponse();
    qint64 pendingToolArgsBytes() const;
    void sniffStreamMode();   // Detect whether the response is SSE or plain JSON (tolerates gateways without streaming)
    // Final convergence of a round: run tool_calls, or emit text/finish. Shared by streaming and non-streaming.
    // textAlreadyEmitted=true means the text was already streamed to the UI and must not be resent in full.
    void finalizeRound(const QJsonObject &message, const QString &finishReason,
                       bool textAlreadyEmitted = false);
    void onTimeout();
    void onTotalTimeout();    // The whole answer exceeded the absolute limit
    void fail(const QString &message);
    // Budget exhausted (rounds/tokens): always ask the UI whether to continue or wrap up; only wraps
    // up automatically when nobody answers
    void requestBudgetDecision(const QString &reason);
    // Disable tools and send one wrap-up request that summarises the results so far
    void requestFinalAnswer(const QString &reason);
    // Normal terminal state when even the wrap-up request cannot complete: keep what was shown, append
    // a note, and do not fail
    void finishWithNote(const QString &note);
    const Tool *findTool(const QString &name) const;
    CancelToken cancelToken() const;
    // Fire every registered cancel callback (once on cancel/failure/destruction)
    void fireCancel();

    // ---- Context budget governance ----
    qint64 contextBudgetTokens(bool aggressive) const;
    qint64 estimateContextTokens(bool includeTools = true) const;
    // Staged trimming: stub old tool results -> drop the oldest tool rounds -> compress early history.
    // Returns whether the messages actually changed.
    bool trimContextForBudget(bool aggressive);
    bool stubOldToolResults(qint64 toolBudget, int keepNewest);
    bool dropOldToolRounds(int keepRounds);
    bool summarizeOldHistory(int keepMessages);
    // After the same path is read repeatedly within this answer, pin the newest result so freshly read
    // content is not aged out again.
    void noteReadForPinning(const QString &callId, const QJsonObject &result);
    void rememberReadEvidence(const QString &callId, const QJsonObject &result);
    void unpinRead(const QString &path, const QString &callId);
    // Pin one tool result: group is the key used for invalidation/eviction (path for read_file, a
    // semantic argument key for deduplicated identical calls). Over quota, the earliest results are
    // evicted per group and then globally.
    void pinToolResult(const QString &group, const QString &callId, qint64 bytes);
    // Whether a call's body is still in context (not stubbed by aging). Also returns the body byte count.
    bool toolResultLive(const QString &callId, qint64 *bytes = nullptr) const;
    // Recognize context_length_exceeded-style 4xx: trim and retry a limited number of times instead of
    // failing outright
    bool recoverFromContextOverflow(const QString &detail);
    // ---- C1 rolling compaction: structured state + periodic semantic summary ----
    // Triggered when the window is 60% full and at least 6 rounds passed since the last compaction, or
    // when at least 10 rounds passed and occupancy is at least 35%.
    bool rollingCompactionDue() const;
    // Compute the range to compact and a deterministic digest. With withSummary=true it also prepares a
    // semantic summary request; returning true means the code has switched to the summary request and the
    // caller must not send it as a normal tool round.
    bool prepareRollingSummary(bool withSummary);
    // Apply compaction: drop the range being compacted and write the semantic summary / structured state
    // into the system block.
    bool compactHistoryRolling(const QString &semanticSummary);
    QString buildTaskStateBlock(const QString &semanticSummary,
                                const QStringList &digestLines) const;
    void applyTaskStateBlock(const QString &block);
    void captureGoal();
    void recordChangedFile(const QString &path, const QString &op, int added, int removed);
    void recordVerification(const QString &kind, const QString &target, bool ok, int exitCode,
                            const QString &digest,
                            const QStringList &failedTests = QStringList());
    void recordFailure(const QString &kind, const QString &target, const QString &reason);
    void finishRollingSummary(const QString &text);

    struct StreamToolCall
    {
        QString id;
        QString name;
        QByteArray arguments;
    };

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeout = nullptr;      // Absolute cap for the first byte / first chunk
    QTimer *m_idleTimer = nullptr;    // Idle cap between SSE chunks
    QTimer *m_totalTimeout = nullptr; // Total duration cap for the whole answer, accumulated across rounds
    QTimer *m_retry = nullptr;        // Backoff retry after a transient failure
    QElapsedTimer m_roundTimer;       // Elapsed time of this round's request, for logging only
    QElapsedTimer m_runTimer;         // Wall-clock time of the whole answer (including waiting for confirmation)
    QElapsedTimer m_activeTimer;      // Current active stretch; invalidated while waiting for confirmation
    qint64 m_activeAccumMs = 0;       // Accumulated time of finished active stretches
    qint64 m_totalRemainingMs = 0;    // Remaining allowance of the total cap (counting resumes from here after a pause)
    int m_usagePromptTokens = 0;
    int m_usageCompletionTokens = 0;
    int m_usageTotalTokens = 0;
    // Per-round token details, persisted with the run snapshot; used to locate the round where the
    // context started to bloat.
    QJsonArray m_roundUsage;
    // Cache-hit token count reported by the server (OpenAI prompt_tokens_details.cached_tokens /
    // DeepSeek prompt_cache_hit_tokens); used to measure prefix-cache savings before promising them.
    int m_usageCachedTokens = 0;
    int m_toolCallCount = 0;
    std::shared_ptr<CancelToken::State> m_cancelState; // Cancel token state for this answer
    // Streaming accumulation state: nothing is written to m_messages until a round completes, so a retry
    // can drop the whole round
    QByteArray m_sseBuffer;
    QString m_streamText;
    QMap<int, StreamToolCall> m_streamCalls;
    QString m_streamFinishReason;
    bool m_streamMode = false;       // Response confirmed to be SSE
    bool m_streamModeKnown = false;  // Whether the response format has been determined
    bool m_streamSawDone = false;
    int m_streamChunks = 0;
    int m_streamEmittedChars = 0; // Characters this round already showed live through chunk()
    int m_degenerateCheckAt = 0;  // Character threshold for the next repetition check
    qint64 m_streamBytes = 0;
    QUrl m_url;
    QString m_apiKey;
    QString m_model;
    QString m_tlsPinHost;
    QStringList m_tlsPins;
    QString m_tlsError; // Pin failure reason, reported by onReplyFinished
    QJsonArray m_messages;
    QVector<Tool> m_tools;
    QJsonArray m_pendingCalls; // tool_calls to run in this round
    int m_nextCallIndex = 0;
    // Tool result cache within this answer: key is tool name + normalized arguments, reused across
    // rounds and cleared by start()
    struct CachedToolResult
    {
        QJsonObject result;
        // path from the arguments (file or directory); empty means a project-level result, which any
        // write invalidates
        QString path;
        qint64 bytes = 0;
        // git_diff coverage reuse: a narrower request for the same path/staged can reuse the full diff.
        QString diffTargetKey;
        int diffContextLines = 0;
        int diffPatchBytes = 0;
        bool diffTruncated = true;
    };
    QHash<QString, CachedToolResult> m_toolCache;
    qint64 m_toolCacheBytes = 0;
    // Repetition detection independent of cache hits: repeated whole-file reads, repeated failure of the
    // same call
    QHash<QString, int> m_repeatCounts;
    // Total lines read per file: detects repeated paging through one file even with shifting windows
    QHash<QString, qint64> m_readLineTotals;
    // Read pinning: within an answer, once a path is read a second time, keep the bodies of that path.
    QHash<QString, int> m_readCallCounts;
    QHash<QString, QStringList> m_pinnedReadIdsByPath;
    QHash<QString, qint64> m_pinnedReadBytesByPath;
    QHash<QString, qint64> m_pinnedReadBytesById;
    QSet<QString> m_pinnedReadCallIds;
    QStringList m_pinnedReadPathOrder;
    qint64 m_pinnedReadTotalBytes = 0;
    // Suppression of identical calls: semantic argument key -> call id of the first/latest result.
    // While the first result is still in context, a duplicate call is not executed; only a short pointer
    // is returned and the first result stays pinned.
    QHash<QString, QString> m_repeatOwner;
    QSet<QString> m_seenRepeatKeys;
    // Semantic signature of every tool call in this answer -> round of first occurrence. Unlike
    // m_seenRepeatKeys, this also covers commands that cannot be suppressed; it only measures the cost of
    // repeated investigation and does not change execution.
    QHash<QString, int> m_seenCallRounds;
    // Duplicate-call and command-output metrics: duplicate means the same semantic arguments were
    // submitted again within one answer.
    qint64 m_duplicateCalls = 0;
    qint64 m_duplicateBytes = 0;
    qint64 m_commandBytes = 0;
    // Semantic duplicates: repeated research of the same target (git_diff same path/staged,
    // search_text same query, read_file overlapping ranges); tweaked arguments still count,
    // without relying on an identical call signature.
    QHash<QString, int> m_seenTargetRounds;
    QHash<QString, QVector<QPair<int, int>>> m_seenReadRanges;
    qint64 m_repeatedTargetCalls = 0;
    qint64 m_repeatedTargetBytes = 0;
    qint64 m_overlapReadBytes = 0;
    bool m_repeatNoticePending = false;
    int m_round = 0;      // Rounds started
    int m_attempt = 0;    // Retries already made in the current round
    int m_maxRounds = 128;  // Defensive cap so the model cannot call tools forever (matches the provider default)
    int m_softRounds = 80;  // Soft cap: ask the model to converge when reached
    qint64 m_maxPromptTokens = 400000; // Cumulative input token budget for one answer; 0 means unlimited
    TaskBudget m_taskBudget;            // Task-level daily budget (accumulated across runs)
    bool m_taskConvergeRequested = false; // Whether the convergence hint was injected as the task budget nears its cap
    bool m_convergeRequested = false;   // Whether the "please converge" hint was already injected
    bool m_finalizing = false;          // Whether the tools-disabled wrap-up request has started
    bool m_budgetPending = false;       // Whether a decision on extending the budget is pending
    QString m_budgetReason;             // Why the budget confirmation was triggered (rounds/tokens)
    int m_budgetExtensions = 0;         // Budget extensions made in this answer (global gate against endless prompts)
    int m_redundantRounds = 0;          // Consecutive rounds where everything hit the cache (no progress)
    bool m_roundHadFreshResult = false; // Whether this round really produced a new result (not all cache hits)
    // Convergence hint ladder: remind once at 12/24/36/48 rounds and at 25/50/75/90% of the token budget.
    int m_roundNudgeStage = 0;
    int m_tokenNudgeStage = 0;
    void maybeNudgeConvergence(); // Inject the next convergence hint (without changing the hard budget)
    int m_timeoutSec = 120;
    int m_totalTimeoutMs = 30 * 60 * 1000; // Active-time cap, matching kTotalTimeoutMs by default
    int m_approvalPauseDepth = 0;          // Nesting depth of approval waits
    bool m_suppressStagedCommit = false;   // Timeout wrap-up: do not commit staged changes on finished
    bool m_finalizePending = false;        // Limit reached during a tool batch: wrap up after the batch ends
    QString m_finalizeReason;
    bool m_toolBatchActive = false;        // Whether a batch of tool calls is currently running
    void writeRunState(const QString &status, const QString &reason);
    RunStore *m_runStore = nullptr;
    std::function<void(RunRecord &)> m_runStateAugment;
    QString m_runId;
    QString m_taskId;
    QJsonArray m_plan; // Structured plan: ordered steps (array of strings)
    QJsonArray m_todo; // Structured todos: [{text, status}], status in pending/doing/done/blocked
    // Structured state carried across rounds by C1 rolling compaction; kept intact after compaction.
    QString m_goal;            // Summary of the first user request
    QJsonArray m_changedFiles; // [{path, op, round, added, removed}]
    QJsonArray m_verified;     // [{kind, target, status, exit_code, round, digest}]
    QJsonArray m_failures;     // [{kind, target, reason, round}]
    QJsonArray m_compactions;  // Observation record of each compaction
    int m_lastCompactRound = 0; // Round of the last compaction
    int m_lastSummaryRound = 0; // Round of the last semantic summary
    bool m_summaryMode = false; // The current request is a rolling summary and consumes no tool round
    QJsonArray m_summaryMessages; // Separate messages for the summary request (compaction input only)
    QVector<QPair<int, int>> m_compactRanges; // Complete message ranges to delete [begin, end]
    QStringList m_compactDigestLines;         // Deterministic fallback when no semantic summary is available
    QVector<QJsonObject> m_pinnedEvidence;    // Read bodies pinned during compaction, written into the state block evidence section
    // Latest body read per file. Saved at read time so compaction can still see old text after aging
    // replaced the message with a stub; capped at 16 KiB per file and 48 KiB overall.
    struct ReadEvidence
    {
        QString path;
        QString callId;
        int startLine = 0;
        int endLine = 0;
        QString content;
    };
    QHash<QString, ReadEvidence> m_readEvidence;
    QStringList m_readEvidenceOrder;
    qint64 m_readEvidenceBytes = 0;
    int m_compactTokensBefore = 0;
    int m_compactMessagesBefore = 0;
    int m_compactToolRounds = 0;
    QString m_parentRunId;
    QString m_sessionId;
    QString m_providerId; // Backend that produced this run (currently only "openai" writes run snapshots)
    QString m_suspendReason;
    // Wrap-up reason triggered by a budget/duration limit. When non-empty the snapshot is stored as
    // suspended: the wrap-up answer is only an interim summary, the task itself can continue, and
    // --resume must be able to pick it up.
    QString m_limitStopReason;
    QDateTime m_runStartedAt;
    int m_contextTokens = 128000; // Model context window used by the budgeter
    TokenEstimator m_tokenEstimator; // P2-4: weighted estimation, exact tokenizer reserved
    qint64 m_lastEstimatedPromptTokens = 0; // Estimate before this round's send, compared against usage
    bool m_estimateLogged = false;          // Whether the estimate error was already logged this round
    int m_overflowRecoveries = 0;     // Trimming retries caused by context overflow in this answer
    int m_truncationRetries = 0;      // Retries caused by dropping an incomplete rewrite after output truncation
    int m_largeRewriteRetries = 0;    // Retries caused by dropping a whole-file rewrite of a large file
    FileLineResolver m_fileLineResolver;
    bool m_active = false;
    bool m_cancelled = false;
    bool m_awaitingTrust = false;
    QString m_pendingTrustHost;
    QString m_pendingTrustPin;
    QSslCertificate m_pendingTrustCertificate;
    // Pin mismatch waiting for UI confirmation: on confirm, append the new pin and resend the current round
    bool m_awaitingPinUpdate = false;
    QString m_pendingPinHost;
    QString m_pendingPinActual;
    QSslCertificate m_pendingPinCertificate;
};

#endif // AGENTLOOP_H
