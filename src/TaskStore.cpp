// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TaskStore.h"

#include "LegacyPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

namespace {

constexpr qint64 kTaskActiveMsPerDay = 4LL * 60 * 60 * 1000;

bool isValidTaskId(const QString &taskId)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
    return pattern.match(taskId).hasMatch();
}

} // namespace

TaskLimits TaskLimits::forModel(int maxPromptTokens, int maxToolRounds)
{
    TaskLimits limits;
    if (maxPromptTokens > 0)
        limits.promptTokens = qMax<qint64>(1000000, qint64(maxPromptTokens) * 10);
    limits.rounds = maxToolRounds > 0 ? qMax(64, maxToolRounds * 4) : 0;
    limits.activeMs = kTaskActiveMsPerDay;
    return limits;
}

TaskLimits TaskLimits::forRecord(const TaskRecord &record, const TaskLimits &base)
{
    TaskLimits limits = base;
    if (limits.promptTokens > 0)
        limits.promptTokens += qMax<qint64>(0, record.extraPromptTokens);
    if (limits.rounds > 0)
        limits.rounds += qMax(0, record.extraRounds);
    if (limits.activeMs > 0)
        limits.activeMs += qMax<qint64>(0, record.extraActiveMs);
    return limits;
}

TaskStore::TaskStore(QString projectRoot)
    : m_projectRoot(std::move(projectRoot))
{
}

QString TaskStore::directory() const
{
    if (m_projectRoot.trimmed().isEmpty())
        return QString();
    return LegacyPaths::projectDataPath(m_projectRoot, QStringLiteral("tasks"));
}

QString TaskStore::filePath(const QString &taskId) const
{
    const QString dir = directory();
    if (dir.isEmpty() || !isValidTaskId(taskId))
        return QString();
    return QDir(dir).filePath(taskId + QStringLiteral(".json"));
}

bool TaskStore::save(const TaskRecord &record, QString *error) const
{
    const QString path = filePath(record.taskId);
    if (path.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: missing project root or invalid task_id");
        return false;
    }
    if (!QDir().mkpath(directory())) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: cannot create %1").arg(directory());
        return false;
    }

    QJsonObject root;
    root.insert(QStringLiteral("schema"), kSchemaVersion);
    root.insert(QStringLiteral("task_id"), record.taskId);
    root.insert(QStringLiteral("project_root"), record.projectRoot);
    root.insert(QStringLiteral("session_id"), record.sessionId);
    root.insert(QStringLiteral("title"), record.title);
    root.insert(QStringLiteral("window_date"), record.windowDate.toString(Qt::ISODate));
    root.insert(QStringLiteral("created_at"), record.createdAt.toUTC().toString(Qt::ISODate));
    root.insert(QStringLiteral("updated_at"), record.updatedAt.toUTC().toString(Qt::ISODate));
    root.insert(QStringLiteral("prompt_tokens"), static_cast<double>(record.promptTokens));
    root.insert(QStringLiteral("completion_tokens"),
                static_cast<double>(record.completionTokens));
    root.insert(QStringLiteral("active_ms"), static_cast<double>(record.activeMs));
    root.insert(QStringLiteral("tool_calls"), static_cast<double>(record.toolCalls));
    root.insert(QStringLiteral("rounds"), record.rounds);
    root.insert(QStringLiteral("runs"), record.runs);
    root.insert(QStringLiteral("extra_prompt_tokens"),
                static_cast<double>(record.extraPromptTokens));
    root.insert(QStringLiteral("extra_rounds"), record.extraRounds);
    root.insert(QStringLiteral("extra_active_ms"), static_cast<double>(record.extraActiveMs));

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: cannot write %1").arg(path);
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: commit failed %1").arg(path);
        return false;
    }
    return true;
}

bool TaskStore::load(const QString &taskId, TaskRecord *record, QString *error) const
{
    if (!record) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: the record is empty");
        return false;
    }
    const QString path = filePath(taskId);
    if (path.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: missing project root or invalid task_id");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: cannot read %1").arg(path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: JSON parse failed %1").arg(parseError.errorString());
        return false;
    }

    const QJsonObject root = document.object();
    record->schemaVersion = root.value(QStringLiteral("schema")).toInt(1);
    if (record->schemaVersion > kSchemaVersion) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: record schema %1 is newer than the supported %2")
                         .arg(record->schemaVersion)
                         .arg(kSchemaVersion);
        return false;
    }
    record->taskId = root.value(QStringLiteral("task_id")).toString(taskId);
    record->projectRoot = root.value(QStringLiteral("project_root")).toString();
    record->sessionId = root.value(QStringLiteral("session_id")).toString();
    record->title = root.value(QStringLiteral("title")).toString();
    record->windowDate =
        QDate::fromString(root.value(QStringLiteral("window_date")).toString(), Qt::ISODate);
    record->createdAt =
        QDateTime::fromString(root.value(QStringLiteral("created_at")).toString(), Qt::ISODate);
    record->updatedAt =
        QDateTime::fromString(root.value(QStringLiteral("updated_at")).toString(), Qt::ISODate);
    record->promptTokens = qint64(root.value(QStringLiteral("prompt_tokens")).toDouble());
    record->completionTokens =
        qint64(root.value(QStringLiteral("completion_tokens")).toDouble());
    record->activeMs = qint64(root.value(QStringLiteral("active_ms")).toDouble());
    record->toolCalls = qint64(root.value(QStringLiteral("tool_calls")).toDouble());
    record->rounds = root.value(QStringLiteral("rounds")).toInt();
    record->runs = root.value(QStringLiteral("runs")).toInt();
    record->extraPromptTokens =
        qint64(root.value(QStringLiteral("extra_prompt_tokens")).toDouble());
    record->extraRounds = root.value(QStringLiteral("extra_rounds")).toInt();
    record->extraActiveMs = qint64(root.value(QStringLiteral("extra_active_ms")).toDouble());
    return true;
}

bool TaskStore::loadOrStart(const QString &taskId, const QString &sessionId, TaskRecord *record,
                            QString *error) const
{
    if (!record) {
        if (error)
            *error = QCoreApplication::translate("TaskStore","task store: the record is empty");
        return false;
    }
    QString loadError;
    if (load(taskId, record, &loadError)) {
        rollWindow(record);
        return true;
    }
    if (!filePath(taskId).isEmpty() && QFile::exists(filePath(taskId))) {
        if (error)
            *error = loadError;
        return false;
    }

    *record = TaskRecord{};
    record->taskId = taskId;
    record->projectRoot = m_projectRoot;
    record->sessionId = sessionId;
    record->windowDate = QDate::currentDate();
    record->createdAt = record->updatedAt = QDateTime::currentDateTimeUtc();
    return true;
}

bool TaskStore::rollWindow(TaskRecord *record, const QDate &today)
{
    if (!record)
        return false;
    if (record->windowDate == today)
        return false;

    record->windowDate = today;
    record->promptTokens = 0;
    record->completionTokens = 0;
    record->activeMs = 0;
    record->toolCalls = 0;
    record->rounds = 0;
    record->runs = 0;
    record->extraPromptTokens = 0;
    record->extraRounds = 0;
    record->extraActiveMs = 0;
    return true;
}
