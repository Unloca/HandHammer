// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "RunStore.h"

#include "LegacyPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace {

// run_id is used directly in file names: allow only the safe characters produced by UUIDs and the
// probe, so "../" cannot escape the directory.
bool isValidRunId(const QString &runId)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
    return pattern.match(runId).hasMatch();
}

// Single-writer lock: only one process may write the run record directory at a time. The lock file
// lives under runs/ and is not part of the *.json listing; a lock left by a crash expires after 5 seconds.
class WriteLock
{
public:
    explicit WriteLock(const QString &directory, QString *error)
        : m_file(QDir(directory).filePath(QStringLiteral(".lock")))
    {
        m_file.setStaleLockTime(5000);
        m_locked = m_file.tryLock(2000);
        if (!m_locked && error)
            *error = QCoreApplication::translate("RunStore","run store: another process is writing the run record");
    }
    ~WriteLock()
    {
        if (m_locked)
            m_file.unlock();
    }
    bool locked() const { return m_locked; }

private:
    QLockFile m_file;
    bool m_locked = false;
};

} // namespace

RunStore::RunStore(QString projectRoot)
    : m_projectRoot(std::move(projectRoot))
{
}

QString RunStore::directory() const
{
    if (m_projectRoot.trimmed().isEmpty())
        return QString();
    return LegacyPaths::projectDataPath(m_projectRoot, QStringLiteral("runs"));
}

QString RunStore::filePath(const QString &runId) const
{
    const QString dir = directory();
    if (dir.isEmpty() || !isValidRunId(runId))
        return QString();
    return QDir(dir).filePath(runId + QStringLiteral(".json"));
}

bool RunStore::isResumableStatus(const QString &status)
{
    return status == QLatin1String("suspended") || status == QLatin1String("running");
}

bool RunStore::save(const RunRecord &record, QString *error) const
{
    if (!QDir().mkpath(directory())) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: cannot create %1").arg(directory());
        return false;
    }
    WriteLock lock(directory(), error);
    if (!lock.locked())
        return false;
    return saveUnlocked(record, error);
}

bool RunStore::saveUnlocked(const RunRecord &record, QString *error) const
{
    const QString path = filePath(record.runId);
    if (path.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: missing project root or invalid run_id");
        return false;
    }

    QJsonObject root;
    root.insert(QStringLiteral("schema"), kSchemaVersion);
    root.insert(QStringLiteral("run_id"), record.runId);
    root.insert(QStringLiteral("task_id"), record.taskId);
    root.insert(QStringLiteral("parent_run_id"), record.parentRunId);
    root.insert(QStringLiteral("project_root"), record.projectRoot);
    root.insert(QStringLiteral("session_id"), record.sessionId);
    root.insert(QStringLiteral("provider_id"), record.providerId);
    root.insert(QStringLiteral("status"), record.status);
    root.insert(QStringLiteral("reason"), record.reason);
    root.insert(QStringLiteral("started_at"), record.startedAt.toUTC().toString(Qt::ISODate));
    root.insert(QStringLiteral("updated_at"), record.updatedAt.toUTC().toString(Qt::ISODate));
    root.insert(QStringLiteral("round"), record.round);
    root.insert(QStringLiteral("message_count"), record.messageCount);
    root.insert(QStringLiteral("active_ms"), record.activeMs);
    root.insert(QStringLiteral("wall_ms"), record.wallMs);
    root.insert(QStringLiteral("prompt_tokens"), record.promptTokens);
    root.insert(QStringLiteral("completion_tokens"), record.completionTokens);
    root.insert(QStringLiteral("cached_tokens"), record.cachedTokens);
    root.insert(QStringLiteral("cache_hit_pct"),
                record.promptTokens > 0
                    ? 100.0 * double(record.cachedTokens) / double(record.promptTokens)
                    : 0.0);
    root.insert(QStringLiteral("tool_calls"), record.toolCalls);
    root.insert(QStringLiteral("read_bytes"), record.readBytes);
    root.insert(QStringLiteral("reread_bytes"), record.rereadBytes);
    root.insert(QStringLiteral("forced_reads"), record.forcedReads);
    root.insert(QStringLiteral("refetch_bytes"), record.refetchBytes);
    root.insert(QStringLiteral("refetch_rounds"), record.refetchRounds);
    root.insert(QStringLiteral("duplicate_calls"), record.duplicateCalls);
    root.insert(QStringLiteral("duplicate_bytes"), record.duplicateBytes);
    root.insert(QStringLiteral("repeated_target_calls"), record.repeatedTargetCalls);
    root.insert(QStringLiteral("repeated_target_bytes"), record.repeatedTargetBytes);
    root.insert(QStringLiteral("overlap_read_bytes"), record.overlapReadBytes);
    root.insert(QStringLiteral("command_bytes"), record.commandBytes);
    root.insert(QStringLiteral("external_writes"), record.externalWrites);
    root.insert(QStringLiteral("patch_verify_calls"), record.patchVerifyCalls);
    root.insert(QStringLiteral("patch_verify_failures"), record.patchVerifyFailures);
    root.insert(QStringLiteral("patch_verify_fixes"), record.patchVerifyFixes);
    root.insert(QStringLiteral("privileged_calls"), record.privilegedCalls);
    root.insert(QStringLiteral("round_usage"), record.roundUsage);
    root.insert(QStringLiteral("history"), record.history);
    root.insert(QStringLiteral("plan"), record.plan);
    root.insert(QStringLiteral("todo"), record.todo);
    root.insert(QStringLiteral("goal"), record.goal);
    root.insert(QStringLiteral("changed_files"), record.changedFiles);
    root.insert(QStringLiteral("verified"), record.verified);
    root.insert(QStringLiteral("failures"), record.failures);
    root.insert(QStringLiteral("compactions"), record.compactions);
    root.insert(QStringLiteral("evidence"), record.evidence);
    root.insert(QStringLiteral("read_ranges"), record.readRanges);
    root.insert(QStringLiteral("pending_patches"), record.pendingPatches);
    root.insert(QStringLiteral("approvals"), record.approvals);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: cannot write %1").arg(path);
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: commit failed %1").arg(path);
        return false;
    }
    return true;
}

bool RunStore::load(const QString &runId, RunRecord *record, QString *error) const
{
    if (!record) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: the record is empty");
        return false;
    }
    const QString path = filePath(runId);
    if (path.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: missing project root or invalid run_id");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: cannot read %1").arg(path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: JSON parse failed %1").arg(parseError.errorString());
        return false;
    }

    const QJsonObject root = document.object();
    // Old files have no schema field: read them as 1, missing fields are filled with the defaults below.
    record->schemaVersion = root.value(QStringLiteral("schema")).toInt(1);
    if (record->schemaVersion > kSchemaVersion) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: snapshot schema %1 is newer than the supported %2")
                         .arg(record->schemaVersion)
                         .arg(kSchemaVersion);
        return false;
    }
    record->runId = root.value(QStringLiteral("run_id")).toString(runId);
    record->taskId = root.value(QStringLiteral("task_id")).toString();
    record->parentRunId = root.value(QStringLiteral("parent_run_id")).toString();
    record->projectRoot = root.value(QStringLiteral("project_root")).toString();
    record->sessionId = root.value(QStringLiteral("session_id")).toString();
    // Snapshots of schema 2 and earlier have no provider_id: back then only the built-in loop persisted runs.
    record->providerId =
        root.value(QStringLiteral("provider_id")).toString(QStringLiteral("openai"));
    record->status = root.value(QStringLiteral("status")).toString();
    record->reason = root.value(QStringLiteral("reason")).toString();
    record->startedAt =
        QDateTime::fromString(root.value(QStringLiteral("started_at")).toString(), Qt::ISODate);
    record->updatedAt =
        QDateTime::fromString(root.value(QStringLiteral("updated_at")).toString(), Qt::ISODate);
    record->round = root.value(QStringLiteral("round")).toInt();
    record->messageCount = root.value(QStringLiteral("message_count")).toInt();
    record->activeMs = qint64(root.value(QStringLiteral("active_ms")).toDouble());
    record->wallMs = qint64(root.value(QStringLiteral("wall_ms")).toDouble());
    record->promptTokens = qint64(root.value(QStringLiteral("prompt_tokens")).toDouble());
    record->completionTokens =
        qint64(root.value(QStringLiteral("completion_tokens")).toDouble());
    record->cachedTokens = qint64(root.value(QStringLiteral("cached_tokens")).toDouble());
    record->toolCalls = qint64(root.value(QStringLiteral("tool_calls")).toDouble());
    record->readBytes = qint64(root.value(QStringLiteral("read_bytes")).toDouble());
    record->rereadBytes = qint64(root.value(QStringLiteral("reread_bytes")).toDouble());
    record->forcedReads = root.value(QStringLiteral("forced_reads")).toInt();
    record->refetchBytes = qint64(root.value(QStringLiteral("refetch_bytes")).toDouble());
    record->refetchRounds = root.value(QStringLiteral("refetch_rounds")).toInt();
    record->duplicateCalls = qint64(root.value(QStringLiteral("duplicate_calls")).toDouble());
    record->duplicateBytes = qint64(root.value(QStringLiteral("duplicate_bytes")).toDouble());
    record->repeatedTargetCalls =
        qint64(root.value(QStringLiteral("repeated_target_calls")).toDouble());
    record->repeatedTargetBytes =
        qint64(root.value(QStringLiteral("repeated_target_bytes")).toDouble());
    record->overlapReadBytes =
        qint64(root.value(QStringLiteral("overlap_read_bytes")).toDouble());
    record->commandBytes = qint64(root.value(QStringLiteral("command_bytes")).toDouble());
    record->externalWrites = root.value(QStringLiteral("external_writes")).toInt();
    record->patchVerifyCalls = root.value(QStringLiteral("patch_verify_calls")).toInt();
    record->patchVerifyFailures = root.value(QStringLiteral("patch_verify_failures")).toInt();
    record->patchVerifyFixes = root.value(QStringLiteral("patch_verify_fixes")).toInt();
    record->privilegedCalls = root.value(QStringLiteral("privileged_calls")).toInt();
    record->roundUsage = root.value(QStringLiteral("round_usage")).toArray();
    record->history = root.value(QStringLiteral("history")).toArray();
    record->plan = root.value(QStringLiteral("plan")).toArray();
    record->todo = root.value(QStringLiteral("todo")).toArray();
    record->goal = root.value(QStringLiteral("goal")).toString();
    record->changedFiles = root.value(QStringLiteral("changed_files")).toArray();
    record->verified = root.value(QStringLiteral("verified")).toArray();
    record->failures = root.value(QStringLiteral("failures")).toArray();
    record->compactions = root.value(QStringLiteral("compactions")).toArray();
    record->evidence = root.value(QStringLiteral("evidence")).toArray();
    record->readRanges = root.value(QStringLiteral("read_ranges")).toArray();
    record->pendingPatches = root.value(QStringLiteral("pending_patches")).toArray();
    record->approvals = root.value(QStringLiteral("approvals")).toArray();
    return true;
}

bool RunStore::list(QVector<RunRecord> *records, bool resumableOnly, QString *error) const
{
    if (!records) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: the records list is empty");
        return false;
    }
    records->clear();
    const QString dir = directory();
    if (dir.isEmpty() || !QDir(dir).exists())
        return true;

    const QFileInfoList files =
        QDir(dir).entryInfoList(QStringList() << QStringLiteral("*.json"), QDir::Files);
    for (const QFileInfo &info : files) {
        RunRecord record;
        if (!load(info.completeBaseName(), &record))
            continue; // A corrupt or too-new record does not affect the other runs
        if (resumableOnly && !isResumableStatus(record.status))
            continue;
        // The list is only used to pick which run to resume: history can be huge, so it is
        // dropped here to avoid reading dozens of full contexts into memory at once.
        record.history = QJsonArray();
        record.pendingPatches = QJsonArray();
        if (!record.updatedAt.isValid())
            record.updatedAt = info.lastModified();
        records->append(record);
    }
    std::sort(records->begin(), records->end(),
              [](const RunRecord &a, const RunRecord &b) { return a.updatedAt > b.updatedAt; });
    return true;
}

bool RunStore::remove(const QString &runId, QString *error) const
{
    const QString dir = directory();
    if (dir.isEmpty() || !QDir(dir).exists())
        return true;
    WriteLock lock(dir, error);
    if (!lock.locked())
        return false;
    return removeUnlocked(runId, error);
}

bool RunStore::removeUnlocked(const QString &runId, QString *error) const
{
    const QString path = filePath(runId);
    if (path.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: invalid run_id");
        return false;
    }
    if (!QFile::exists(path))
        return true;
    if (!QFile::remove(path)) {
        if (error)
            *error = QCoreApplication::translate("RunStore","run store: cannot remove %1").arg(path);
        return false;
    }
    return true;
}

int RunStore::prune(int keepTerminalRecords, int maxAgeDays, QString *error) const
{
    const QString dir = directory();
    if (dir.isEmpty() || !QDir(dir).exists())
        return 0;
    QVector<RunRecord> records;
    if (!list(&records, false, error))
        return 0;

    WriteLock lock(dir, error);
    if (!lock.locked())
        return 0;

    const QDateTime cutoff = maxAgeDays > 0
        ? QDateTime::currentDateTimeUtc().addDays(-maxAgeDays)
        : QDateTime();
    QVector<RunRecord> terminal;
    QVector<QString> doomed;
    for (const RunRecord &record : records) {
        if (isResumableStatus(record.status))
            continue;
        terminal.append(record);
        if (cutoff.isValid() && record.updatedAt.isValid() && record.updatedAt < cutoff)
            doomed.append(record.runId);
    }
    // Terminal records are kept newest first; the oldest beyond the limit are removed as well.
    std::sort(terminal.begin(), terminal.end(), [](const RunRecord &a, const RunRecord &b) {
        return a.updatedAt > b.updatedAt;
    });
    for (int i = qMax(0, keepTerminalRecords); i < terminal.size(); ++i) {
        if (!doomed.contains(terminal.at(i).runId))
            doomed.append(terminal.at(i).runId);
    }

    int removed = 0;
    for (const QString &runId : doomed) {
        QString removeError;
        if (removeUnlocked(runId, &removeError))
            ++removed;
    }
    return removed;
}
