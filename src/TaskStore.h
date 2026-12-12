// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>

// Cumulative usage of one task across runs. Rolls over on the local date: when
// window_date changes the daily totals reset, so a long-running task cannot turn
// 「今天」's allowance into a whole month's.
// Task records are stored separately from run snapshots, so the totals never go back
// even after the retention policy prunes those runs.
struct TaskRecord
{
    int schemaVersion = 1;
    QString taskId;
    QString projectRoot;
    QString sessionId;
    QString title;
    QDate windowDate; // current accumulation window (local date)
    QDateTime createdAt;
    QDateTime updatedAt;
    qint64 promptTokens = 0;
    qint64 completionTokens = 0;
    qint64 activeMs = 0;
    qint64 toolCalls = 0;
    int rounds = 0;
    int runs = 0; // runs started today
    // Extra daily quota added when the user explicitly picks 「继续执行」; it resets with
    // the daily totals at the day boundary.
    qint64 extraPromptTokens = 0;
    int extraRounds = 0;
    qint64 extraActiveMs = 0;
};

// Daily quota for task-level budgets. 0 means that dimension is unlimited.
struct TaskLimits
{
    qint64 promptTokens = 0;
    int rounds = 0;
    qint64 activeMs = 0;

    // Derive the task-level quota from the model settings of a single response: input
    // tokens x10 (at least 1M), rounds x4, active time fixed at 4 hours/day. The fixed
    // per-response gates still apply as a run-level safeguard.
    static TaskLimits forModel(int maxPromptTokens, int maxToolRounds);
    // Add the quota the user appended for today.
    static TaskLimits forRecord(const TaskRecord &record, const TaskLimits &base);
};

// Task totals on disk: <projectRoot>/.handhammer/tasks/<task_id>.json.
// Written atomically with QSaveFile like RunStore; each task file is small and written
// once per run.
class TaskStore
{
public:
    static constexpr int kSchemaVersion = 1;

    explicit TaskStore(QString projectRoot);

    QString directory() const;
    QString filePath(const QString &taskId) const;
    QString projectRoot() const { return m_projectRoot; }
    bool save(const TaskRecord &record, QString *error = nullptr) const;
    bool load(const QString &taskId, TaskRecord *record, QString *error = nullptr) const;
    // Load the task record and roll it over by local date; if the file is missing,
    // initialize a fresh record. Returns false when the file is corrupt or written by a
    // newer schema, so user data is never silently overwritten.
    bool loadOrStart(const QString &taskId, const QString &sessionId, TaskRecord *record,
                     QString *error = nullptr) const;
    // Clear the daily totals and appended quota when the date changes. Returns whether
    // a reset happened.
    static bool rollWindow(TaskRecord *record, const QDate &today = QDate::currentDate());

private:
    QString m_projectRoot;
};
