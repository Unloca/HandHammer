// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef EXTERNALCOMMANDPROVIDER_H
#define EXTERNALCOMMANDPROVIDER_H

#include "AiProvider.h"

#include <QByteArray>
#include <QHash>
#include <QProcess>
#include <QStringList>
#include <QVector>

class QJsonObject;
class QTimer;

// traecli descendant process tree to clean up: the CLI's shell tools/background tasks often leave
// the original process group, so on cancel end the whole descendant set by pid / their own groups
// in addition to the original process group.
struct ExternalKillTree
{
    QVector<qint64> pids;
    QVector<qint64> groups;
};

// Mode 1: use a configurable external command as the AI backend.
// Request mode (requestMode):
//   jsonl (default): write one request as a single JSON line to the child's stdin, then
//       read stdout line by line:
//       {"type":"chunk","text":...} / {"type":"done"} / {"type":"error","message":...};
//       non-JSON lines are shown as plain text, so ordinary commands like cat or echo can
//       be used for self-checks.
//   plain: write the prompt as plain text to stdin (then close it); suited to plain-text-only
//       CLIs such as traecli exec.
//   traecli: same input as plain, but the command must pass --json; parsed from the traecli
//       event stream, showing only agent_message content and hiding noise such as
//       reasoning/tool calls.
class ExternalCommandProvider : public AiProvider
{
    Q_OBJECT

public:
    struct Config
    {
        QString command;                              // command line, e.g. traecli exec --color never -
        QString workingDir;                           // empty = use the current project root
        QStringList env;                              // extra env vars, each as KEY=VALUE
        QString encoding = QStringLiteral("utf-8");   // "utf-8" / "local8bit"
        // No output for this long means stuck. First token/prefill for large (million-token)
        // contexts can exceed 5 minutes, so default to 10 minutes; tool execution pauses
        // idle timing separately, so long commands are not killed by mistake.
        int idleTimeoutSec = 600;
        int timeoutSec = 1800;     // absolute cap per request, so constant output cannot run forever
        // Interval (ms) for periodic incremental usage reports while running; 0 disables it and
        // only reports once at the end. Affects traecli mode only: periodically re-reads new
        // token_usage_record entries from the rollout.
        int usageProgressIntervalMs = 3000;
        QString requestMode = QStringLiteral("jsonl"); // "jsonl" / "plain" / "traecli"
        // traecli only: pin a built-in model (maps to `traecli exec --model <name>`).
        // Empty appends no argument, leaving TRAE CLI on its own default model.
        QString model;
        // traecli only: matches the CLI's -s/--sandbox values one-to-one. The default is a
        // writable workspace, which is the CLI's own default permission, so the AI can read
        // and write the project without attaching files.
        enum class SandboxMode { ReadOnly, WorkspaceWrite, DangerFullAccess };
        SandboxMode sandboxMode = SandboxMode::WorkspaceWrite;

        static QString sandboxModeName(SandboxMode mode);
        static SandboxMode sandboxModeFromName(const QString &name);
    };

    explicit ExternalCommandProvider(QObject *parent = nullptr);
    ~ExternalCommandProvider() override;

    void setConfig(const Config &config) { m_config = config; }
    Config config() const { return m_config; }

    QString id() const override { return QStringLiteral("external"); }
    AiCapabilities capabilities() const override;
    bool isRunning() const override
    {
        return m_proc != nullptr || m_retryPending || m_autoResumePending;
    }
    void send(const AiRequest &request) override;
    void cancel() override;
    // For app exit: SIGTERM then synchronously SIGKILL the whole process group (the event
    // loop has stopped, so fallback timers will not fire)
    void shutdown() override;
    // Cache-hit tokens reported by traecli this round (rollout snapshot); 0 for backends
    // that do not support it
    int lastCachedTokens() const { return m_usageCachedTokens; }
    // Current task id: traecli usage also goes into TaskStore, so the UI can continue the
    // task accumulation across answers
    QString currentTaskId() const { return m_taskId; }

signals:
    // traecli reports the session id in the first-round thread.started: the UI persists it
    // so the next round can exec resume
    void externalSessionStarted(const QString &sessionId);
    // Resume failed (rollout corrupted/cleaned up): the UI should drop the id and resend the
    // history as a new session next round
    void externalSessionExpired(const QString &sessionId);

private:
    // killGroup=false stops only traecli itself, keeping the background tasks it spawned
    // (detached build/log processes)
    void stopProcess(bool immediate, bool killGroup = true);
    // newTurn=true means the user started a new request: reset whole-turn totals (across the
    // segments of auto-retry/auto-resume)
    void startRequest(const AiRequest &request, bool newTurn = false);
    // One automatic retry for transient network/sign-in errors. Only takes effect in traecli
    // mode, when this round has not run any tool and delivered no answer text, so requests
    // with side effects are not replayed.
    bool maybeRetry(const QString &message, bool transient);
    // Auto-resume after a timeout: when a traecli session exists, use exec resume to continue
    // without replaying completed tool calls; at most once per round.
    bool maybeAutoResume(const QString &reason);
    void handleStdout();   // only handles complete lines ending in a newline; the remainder stays buffered
    void handleStderr();
    void parseLine(const QByteArray &line);
    void parseTraecliEvent(const QByteArray &line); // traecli --json event stream
    // Turn traecli item events into toolEvents: command output, file changes, background
    // task notifications. Fields match the traces emitted by AgentLoop, so the UI and
    // history replay need not distinguish backends.
    void emitTraecliCommandTrace(const QJsonObject &item);
    void emitTraecliFileChangeTrace(const QJsonObject &item);
    void emitTraecliTaskNotificationTrace(const QJsonObject &item);
    // The same command may be reported multiple times by the event stream (after backgrounding,
    // TaskStop changes the status to failed/-1); remember the last status by item id to avoid
    // duplicate traces and false failures.
    bool shouldRecordTraecliCommandCompletion(const QJsonObject &item);
    // traecli usage: prefer usage/token_usage_record from the event stream; when absent,
    // read the session's rollout file to fill it in (--json does not guarantee forwarding
    // token_usage_record).
    void recordTraecliUsage(const QJsonObject &usage, bool countModelCall = true);
    bool loadTraecliRolloutUsage(const QString &threadId);
    // Accumulate this round's traecli usage into TaskStore: shares the task/daily budget
    // with the in-house loop, so switching backends does not interrupt it.
    // countRun is true only on the first successful record of each segment; periodic incremental
    // reports do not add runs again.
    void recordTaskUsage(int promptTokens, int completionTokens, int toolCalls, int rounds,
                         qint64 activeMs, bool countRun);
    // Periodically re-read new rollout records while running and push token increments to the
    // UI/task store
    void flushUsageProgress();
    // Check whether the traecli session still exists (rollout file present): if not, do not
    // resume, start a fresh round and fall back to textual history, so a "session cleaned up"
    // does not turn into a request failure.
    bool traecliSessionExists(const QString &threadId) const;
    // Locate the rollout file by thread id; empty when not found
    QString traecliRolloutPath(const QString &threadId) const;
    // An explicit -s/--sandbox/-y on the command line overrides the config; otherwise the
    // configured level is used
    Config::SandboxMode effectiveSandboxMode() const;
    void emitUsage();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onTimeout();      // absolute duration cap
    void onIdleTimeout();  // no output for a long time
    void onToolTimeout();  // no completion event long after a tool started (guards lost events)
    void startFinishGrace(); // wrap-up grace period left to the process after turn.completed
    // Readable event name for timeout messages (translated from m_lastTraecliEvent)
    QString lastEventLabel() const;
    // Whole-turn accumulated usage/elapsed summary: sums across auto-resumed segments so timeout
    // messages show the real cost
    QString turnStatsSummary() const;
    // Per-shell-tool timeout cap in seconds: explicit command-line option first, else timeoutSec
    int effectiveShellToolTimeoutSec() const;
    // Tool call completion counter: file changes reset the no-progress counter; a warning fires
    // after consecutive read-only investigation reaches the threshold
    void noteToolCompleted(bool wroteFiles);
    // Pause the idle timer while traecli tools run: a silent long build is not stuck, and
    // real shell timeouts are covered by --shell-tool-timeout. A counter handles parallel
    // tool batches.
    void noteTraecliToolActivity(bool started);
    void teardown();
    // Synchronously reap processes that are "cancelled but still exiting". Only used on exit
    // paths without an event loop (destructor / shutdown), keeping QProcess from being
    // destroyed by its parent while Running.
    void reapDying();
    QString decode(const QByteArray &data) const;
    QByteArray encode(const QString &text) const;
    // Pick the last few error-looking lines from stderr, to locate failures
    QStringList stderrErrorLines(int maxCount) const;

    Config m_config;
    QProcess *m_proc = nullptr;
    // After cancel() and before the process really exits, m_proc is already null; track
    // those processes separately so shutdown()/the destructor can still find them and wrap
    // up synchronously (otherwise they would be destroyed while Running).
    QVector<QProcess *> m_dying;
    // Descendant process trees collected on cancel: traecli exiting first does not affect the
    // SIGKILL fallback after the grace period
    QHash<QProcess *, ExternalKillTree> m_dyingTrees;
    // traecli command_execution item id -> recorded status
    QHash<QString, QString> m_traecliCommandStates;
    // live --json events carry no duration: use the local item.started time for command duration
    QHash<QString, qint64> m_traecliItemStartedMs;
    // Recorded backgrounded command text -> count; identifies failed/-1 duplicate reports with new
    // item ids caused by TaskStop in the live stream
    QHash<QString, int> m_traecliBackgroundedCommands;
    QTimer *m_timeout = nullptr;      // absolute duration cap / finish grace
    QTimer *m_idleTimeout = nullptr;  // idle timeout: restarted on every output
    QTimer *m_toolTimeout = nullptr;  // tool-phase watchdog: fallback when observation after item.started never completes
    QTimer *m_usageTimer = nullptr;   // periodically re-read rollout and report usage increments while running
    // Process group id of the child (started with setsid on Linux, so cancelling can end
    // its spawned children too)
    qint64 m_processGroupId = 0;
    QByteArray m_stdoutBuffer;
    QByteArray m_stderrBuffer;
    bool m_canceled = false; // user cancelled or timed out: no more finished/failed reporting
    bool m_failed = false;   // an error was already reported; avoid duplicates
    bool m_retryPending = false; // an automatic retry is scheduled, waiting for the delay timer
    bool m_retryUsed = false;    // whether this round has already used the automatic retry
    bool m_autoResumePending = false; // auto-resume scheduled after a timeout, waiting for the delay timer
    bool m_autoResumeUsed = false;    // whether this round has already used timeout auto-resume
    // Last traecli event (type; item events include the item type) and a short detail (command/path)
    QString m_lastTraecliEvent;
    QString m_lastTraecliDetail;
    // Automatic retry needs to replay the same request; only the latest send is kept
    AiRequest m_lastRequest;
    bool m_traecliAnswered = false; // whether agent_message was already received in traecli mode
    bool m_traecliTurnCompleted = false; // whether traecli received turn.completed (round ended normally)
    bool m_traecliThinking = false;      // whether the status was already shown, to avoid spam
    // Number of tools currently running: while > 0 the idle timer is paused so silent long
    // commands are not mistaken for a hang
    int m_traecliRunningTools = 0;
    // Pause the absolute cap while tools run; restore the remaining time afterwards so long
    // scripts are not killed by the total duration
    int m_traecliTimeoutRemainingMs = -1;
    // turn.completed already received, waiting for the process to exit: timeouts from here
    // on count as normal completion
    bool m_traecliFinishing = false;
    // This round's traecli session id and usage stats; thread id is used to re-read the
    // rollout and fill in tokens
    QString m_traecliThreadId;
    // Byte offset of the rollout before resume: only token_usage_records added this round
    // are counted, otherwise the whole session history would be charged to this round again
    qint64 m_rolloutStartOffset = 0;
    QString m_rolloutStartPath;
    // Whether this round used exec resume: on failure this drives the hint and lets the UI
    // drop the stale session
    bool m_resumeTraecli = false;
    QString m_resumeSessionId;
    qint64 m_startedAtMs = 0;
    int m_usagePromptTokens = 0;
    int m_usageCompletionTokens = 0;
    int m_usageCachedTokens = 0;
    int m_usageModelCalls = 0;
    int m_toolCallCount = 0;
    bool m_usageEmitted = false;
    // Cumulative values already reported incrementally while running (current segment); final
    // settlement only tops up the difference to avoid double-counting session/task totals
    int m_usageReportedPromptTokens = 0;
    int m_usageReportedCompletionTokens = 0;
    int m_usageReportedCachedTokens = 0;
    int m_usageReportedModelCalls = 0;
    int m_usageReportedToolCalls = 0;
    qint64 m_usageReportedWallMs = 0;
    bool m_taskRunCounted = false;
    // Rollout incremental read state: every 3 seconds only read new bytes, avoiding re-reading
    // the whole file in long sessions
    QString m_rolloutResolvedThreadId;
    QString m_rolloutResolvedPath;
    QString m_rolloutUsagePath;
    qint64 m_rolloutUsageOffset = 0;
    bool m_rolloutUsageStarted = false;
    bool m_rolloutUsageSeeded = false;
    // Whole-turn totals: reset only when the user starts a new turn, so the real turn cost is
    // still shown after auto-resume ends
    qint64 m_turnStartedAtMs = 0;
    int m_turnPromptTokens = 0;
    int m_turnCompletionTokens = 0;
    int m_turnModelCalls = 0;
    int m_turnToolCalls = 0;
    // Progress detection: tool count at the last file change; too many consecutive read-only
    // tools suppress auto-resume
    int m_toolCallsAtLastWrite = 0;
    bool m_noProgressWarned = false;
    // Task-level accumulation: shares TaskStore with the in-house loop, and traecli tokens
    // also count toward the daily task budget
    QString m_taskId;
    QString m_sessionId;
    QString m_projectRoot;
    QString m_taskTitle;
};

#endif // EXTERNALCOMMANDPROVIDER_H
