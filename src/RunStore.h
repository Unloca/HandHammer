// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QString>
#include <QVector>

// Minimal resumable snapshot of one response. T1 saves it first; T3 then adds
// plan/todo/approval queue and other fields.
struct RunRecord
{
    int schemaVersion = 3;
    QString runId;
    QString taskId;
    QString parentRunId;
    QString projectRoot;
    QString sessionId;
    // Backend id that produced this run ("openai" / "external"). When an old snapshot
    // lacks it, fall back to "openai" (previously only the built-in loop wrote snapshots).
    QString providerId;
    QString status; // running / suspended / finished / failed
    QString reason;
    QDateTime startedAt;
    QDateTime updatedAt;
    int round = 0;
    int messageCount = 0;
    qint64 activeMs = 0;
    qint64 wallMs = 0;
    qint64 promptTokens = 0;
    qint64 completionTokens = 0;
    // Tokens served from the server-side prefix cache; cache_hit_pct is derived from
    // promptTokens when written to disk.
    qint64 cachedTokens = 0;
    qint64 toolCalls = 0;
    // Read metrics: body bytes sent during this run, the part of them re-read, and the
    // number of forced re-reads.
    qint64 readBytes = 0;
    qint64 rereadBytes = 0;
    int forcedReads = 0;
    // Bytes and rounds read back after aging moved the body out of context; separates
    // genuine duplication from the cost of aging.
    qint64 refetchBytes = 0;
    int refetchRounds = 0;
    // Repeated-research metrics: tool calls resubmitted within the same response with
    // semantically identical arguments, and their result bytes. Suppressible read-only
    // calls are not executed but still counted, which exposes repeated lookups of one spot.
    qint64 duplicateCalls = 0;
    qint64 duplicateBytes = 0;
    // Semantic duplicates: repeated research of the same target (git_diff same path/staged,
    // search_text same query, read_file overlapping ranges), count and result bytes; slightly
    // tweaked arguments (max_bytes/context_lines/limit etc.) still count.
    qint64 repeatedTargetCalls = 0;
    qint64 repeatedTargetBytes = 0;
    // Result bytes from read_file calls with overlapping line ranges.
    qint64 overlapReadBytes = 0;
    // Total result bytes returned by command tools (run_command), for estimating shell probe cost.
    qint64 commandBytes = 0;
    // Files detected as modified externally this round (written by commands/editors
    // bypassing apply_patch).
    int externalWrites = 0;
    // C4-1 verification metrics: syntax checks, failures, and files fixed in the same
    // round after a failure.
    int patchVerifyCalls = 0;
    int patchVerifyFailures = 0;
    int patchVerifyFixes = 0;
    // Tool calls that needed user confirmation (command/commit) to proceed, for
    // estimating the cost of manual interruptions.
    int privilegedCalls = 0;
    // Per-round token detail: [{round, prompt_tokens, completion_tokens, cached_tokens,
    // cache_hit_pct}]. prompt_tokens is the full context size of that round's request,
    // used to find where growth starts; cache_hit_pct is that round's prefix-cache hit
    // rate, and cached_tokens tells whether the previous round's prefix was still fully
    // hit (distinguishing dilution by new content from real context rewrites).
    QJsonArray roundUsage;
    QJsonArray history;
    QJsonArray plan;           // structured plan: ordered step strings, kept by update_task_state
    QJsonArray todo;           // structured todos: [{text, status}], status in pending/doing/done/blocked
    // Structured state of C1 rolling compaction: enters the system state block on
    // compaction and is not dropped along with the old conversation.
    QString goal;              // task goal summary (first user request, <=200 chars)
    QJsonArray changedFiles;   // [{path, op, round, added, removed}]
    QJsonArray verified;       // [{kind, target, status, exit_code, round, digest}]
    QJsonArray failures;       // [{kind, target, reason, round}]
    QJsonArray compactions;    // [{round, dropped_rounds, messages_before, messages_after,
                               //   tokens_before, tokens_after, method}]
    QJsonArray evidence;       // [{path, tool, total_lines, ranges, file_time, verified_at}]
    QJsonArray readRanges;     // [{path, ranges}], derived from evidence
    QJsonArray pendingPatches; // [{path, kind, content, fingerprint}]
    QJsonArray approvals;      // pending approval summaries (re-issued on demand when resuming)
};

// Run records on disk: <projectRoot>/.handhammer/runs/<run_id>.json.
// Written with QSaveFile (temp file + rename) so an interrupted process leaves no partial JSON.
class RunStore
{
public:
    // Snapshot format version. Missing fields in old files get defaults; files newer
    // than this version are refused, so fields written by a newer build are not lost silently.
    static constexpr int kSchemaVersion = 3;

    explicit RunStore(QString projectRoot);

    QString directory() const;
    QString filePath(const QString &runId) const;
    QString projectRoot() const { return m_projectRoot; }
    bool save(const RunRecord &record, QString *error = nullptr) const;
    bool load(const QString &runId, RunRecord *record, QString *error = nullptr) const;
    // List run records (newest updated_at first). With resumableOnly, return only
    // resumable suspended / running ones (a leftover running from a killed process also
    // counts as resumable).
    bool list(QVector<RunRecord> *records, bool resumableOnly = true,
              QString *error = nullptr) const;
    bool remove(const QString &runId, QString *error = nullptr) const;
    // Prune finished runs: delete terminal records older than maxAgeDays first, then keep
    // the newest up to the count limit. Suspended/running records are always kept.
    // Returns the number deleted.
    int prune(int keepTerminalRecords = 100, int maxAgeDays = 30,
              QString *error = nullptr) const;

    static bool isResumableStatus(const QString &status);

private:
    bool saveUnlocked(const RunRecord &record, QString *error) const;
    bool removeUnlocked(const QString &runId, QString *error) const;

    QString m_projectRoot;
};
