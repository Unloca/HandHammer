// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef WORKSPACECHECKPOINT_H
#define WORKSPACECHECKPOINT_H

#include <QDateTime>
#include <QString>
#include <QVector>

// Workspace-level checkpoint: snapshot the whole workspace before each AI turn so any
// turn can be rolled back in one click. Both backends share the same id/list/restore
// semantics:
//   - git workspace: stash into a temporary index, commit-tree, write hidden ref
//     refs/handhammer/checkpoints/<id>;
//   - non-git directory: content-addressed store under <project>/.handhammer/checkpoints
//     (objects/<first two sha chars>/<sha> + snapshots/<id>/manifest.json).
// Depends only on QtCore; exclusion rules reuse IndexBuilder::isSkippedDir. create() never
// touches the user's real index or working-tree files.
class WorkspaceCheckpoint
{
public:
    struct Entry
    {
        QString id;        // e.g. 20261126-153012-123-ab12
        QString commit;    // 40-char commit sha on the git backend; empty on the directory backend
        QString label;     // Label passed in at creation time
        QDateTime created; // Snapshot creation time
    };

    explicit WorkspaceCheckpoint(const QString &projectRoot);

    // True when the project directory exists (works for both git and non-git)
    bool isAvailable() const;
    static bool isSupported(const QString &projectRoot);
    static bool isGitRepository(const QString &projectRoot);

    // Create a snapshot. The git backend writes a hidden ref; a non-git project writes
    // .handhammer/checkpoints. Untracked files are included unless ignored by .gitignore
    // (or skipped by the exclusion rules in non-git mode).
    // Returns an empty string on failure and writes the reason into *error (truncated to 2 KB).
    QString create(const QString &label, QString *error);

    // Roll back to a snapshot: restore every file in it (including files that were untracked
    // then) and delete files that appeared afterwards; .gitignore / excluded directories /
    // unbacked special files stay as they are.
    bool restore(const QString &id, QString *error);

    // List all checkpoints (ascending by created, git and directory backends merged)
    QVector<Entry> list(QString *error = nullptr) const;

private:
    QString m_root;
};

#endif // WORKSPACECHECKPOINT_H
