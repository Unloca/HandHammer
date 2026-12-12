// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef FILEEDITHISTORY_H
#define FILEEDITHISTORY_H

#include <QString>
#include <QVector>

// One file edit record: the full content snapshot before and after a single change,
// so the user can view the diff and roll the file back to its pre-edit state.
struct FileEditRecord
{
    QString id;             // Unique id, also used as the snapshot file name prefix
    QString path;           // Absolute path of the edited file
    QString time;           // Edit time (ISO 8601, local time zone, for display)
    QString source;         // Origin: "ai" (applied AI edit) / "rollback" (user rollback) / "manual" (manual save)
    int addedLines = 0;     // Lines added relative to before
    int removedLines = 0;   // Lines removed relative to before
    bool hasSnapshot = false; // Whether snapshots are available (no snapshot is kept when content is too large)
    bool created = false;     // Whether this record came from the AI creating the file (allows deleting the whole file)
    QString groupId;          // Shared by all files changed in one answer, for whole-group rollback
};

// File edit history: stored per project directory, with the index at <root>/.handhammer/edit_history/index.json
// and each snapshot kept as a separate file in the same directory, so the index stays small.
// With no directory open, records stay in memory only.
class FileEditHistory
{
public:
    FileEditHistory();

    // Switches the project directory the history belongs to and reloads its records;
    // an empty root means no directory is open, so records stay in memory only.
    void setProjectRoot(const QString &root);

    void load();
    bool save() const;

    // Newest record first
    const QVector<FileEditRecord> &records() const { return m_records; }
    bool isEmpty() const { return m_records.isEmpty(); }
    FileEditRecord recordById(const QString &id) const;

    // Appends a record: snapshots the content before and after the change. Oldest records are dropped past the limit.
    // A true created flag means this change created the file itself (lets the history offer "delete file").
    // A non-empty groupId means the change is part of a multi-file commit; the group should roll back together.
    bool add(const QString &path, const QString &source, const QString &beforeText,
             const QString &afterText, int addedLines, int removedLines, bool created = false,
             const QString &groupId = QString());

    // Removes one record and its snapshot file, then writes to disk immediately
    bool remove(const QString &id);

    // Removes all records and snapshot files for one file, then writes to disk immediately
    bool removeForPath(const QString &path);

    // Clears all records and snapshot files, then writes to disk immediately
    bool clear();

    QString textBefore(const FileEditRecord &record) const;
    QString textAfter(const FileEditRecord &record) const;

    QString directory() const { return m_dir; }

private:
    QString indexFile() const;
    QString blobFile(const FileEditRecord &record, bool before) const;
    void prune();

    QString m_dir;
    QVector<FileEditRecord> m_records;
    int m_seq = 0;
};

#endif // FILEEDITHISTORY_H
