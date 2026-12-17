// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef PATCHAPPLIER_H
#define PATCHAPPLIER_H

#include "EditProposal.h"

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

class AgentLoop;
class QJsonObject;

// Staged-patch layer for the current answer: apply_patch / create_file / delete_file write to memory first,
// and at the end of the answer (or on commit_edits) the batch goes to the UI for one confirmation and write.
// The module does not depend on QtNetwork and holds no UI; the commit goes up via commitApprovalRequested.
class PatchApplier : public QObject
{
    Q_OBJECT

public:
    // Files with unsaved edits in an editor: both the staging baseline and the commit must skip them, or
    // the content the user is editing would be overwritten as "stale on-disk content".
    using DirtyChecker = std::function<bool(const QString &absolute)>;
    // After discarding staged edits, reload open editors without unsaved changes from disk, otherwise
    // read_file still returns the old buffer first and the discard looks like a no-op.
    using EditorReloader = std::function<bool(const QString &absolute)>;

    // Record the on-disk fingerprint of a file when staging. It is recomputed after commands run; a mismatch
    // means a command changed the disk behind the staging area, so the baseline is stale and staging is void.
    struct FileFingerprint
    {
        bool exists = false;
        qint64 size = -1;
        qint64 mtimeMs = -1;
        QByteArray digest;

        bool operator==(const FileFingerprint &other) const
        {
            if (exists != other.exists)
                return false;
            return !exists
                || (size == other.size && mtimeMs == other.mtimeMs && digest == other.digest);
        }
    };

    explicit PatchApplier(AgentLoop *agent, QObject *parent = nullptr);

    void setProjectRoot(const QString &root) { m_projectRoot = root; }
    void setDirtyChecker(DirtyChecker checker) { m_dirtyChecker = std::move(checker); }
    void setEditorReloader(EditorReloader reloader) { m_editorReloader = std::move(reloader); }
    // Invalidate the AgentLoop tool result cache when staging changes (so read_file returns no stale content).
    void setInvalidateCache(std::function<void()> fn) { m_invalidateCache = std::move(fn); }

    // C4-1: after staging C/C++ or Python files, run a syntax check automatically
    // (C/C++ via -fsyntax-only, Python via compile()). The checker is injected by the
    // caller (usually Diagnostics::check); the module does not use a compiler directly.
    using SyntaxChecker = std::function<QJsonObject(const QString &relativePath)>;
    void setSyntaxChecker(SyntaxChecker checker) { m_syntaxChecker = std::move(checker); }
    void setVerifyPatches(bool enabled) { m_verifyPatches = enabled; }
    int verifyCalls() const { return m_verifyCalls; }
    int verifyFailures() const { return m_verifyFailures; }
    // Number of files that failed verification in this answer and were later made to pass.
    int verifyFixes() const { return m_verifyFixes; }

    // Registers apply_patch / create_file / delete_file / commit_edits / discard_staged_edits.
    void registerTools();

    // Answer started / cancelled / failed: clear staged edits and any pending commit.
    void reset();
    // Answer cut off by the length cap: all unconfirmed staged edits are dropped.
    void onResponseTruncated();

    // Answer finished: hand the staged edits to the UI in one go (single confirmation, single snapshot).
    void commitStagedEdits();
    // Same-turn commit result: applied tells whether the UI wrote the staged edits to disk.
    void resolveCommit(bool applied, const QString &error, int addedLines, int removedLines);
    bool hasPendingCommit() const { return m_commitDone != nullptr; }

    // Collects staged edits into proposals; a non-empty summary also gets the file list for the confirmation dialog.
    QVector<EditProposal> stagedProposals(QString *summary) const;
    // Voids staged edits whose on-disk file a command changed; returns the voided relative paths.
    QStringList discardChangedStagedFiles();
    // Number of files detected this turn as changed on disk outside the AI (commands/editors bypassing apply_patch).
    int externalWriteCount() const { return m_externalWrites.size(); }

    bool hasStagedEdits() const
    {
        return !m_stagedEdits.isEmpty() || !m_stagedDeletes.isEmpty();
    }
    // Staged-patch snapshot: used when restoring a suspended run. fingerprint is the disk baseline at staging time.
    QJsonArray stagedSnapshot() const;
    bool restoreStaged(const QJsonArray &snapshot, QString *error = nullptr);
    // Whether the in-memory index lags the disk (staged edits not written, or committed this turn but snapshot not refreshed)
    bool indexStale() const { return hasStagedEdits() || !m_committedFiles.isEmpty(); }

    const QHash<QString, QString> *stagedEdits() const { return &m_stagedEdits; }
    const QSet<QString> *stagedDeletes() const { return &m_stagedDeletes; }
    const QSet<QString> *committedFiles() const { return &m_committedFiles; }

signals:
    void commitApprovalRequested(const QVector<EditProposal> &edits, const QString &summary,
                                 const QString &reason);
    // At the end of the answer the staged edits became proposals; the caller confirms and writes them.
    void editsProposed(const QVector<EditProposal> &edits);
    void notice(const QString &message);

private:
    QString stagedAbsolutePath(const QString &path) const;
    static FileFingerprint fingerprintFile(const QString &absolutePath);
    void recordStagedFingerprint(const QString &path);
    void invalidateToolCache();
    // Syntax-checks the just-staged C/C++ file and merges failure diagnostics into the tool result.
    QJsonObject verifyStagedResult(const QString &key, QJsonObject result);

    AgentLoop *m_agent = nullptr;
    QString m_projectRoot;
    DirtyChecker m_dirtyChecker;
    EditorReloader m_editorReloader;
    std::function<void()> m_invalidateCache;
    SyntaxChecker m_syntaxChecker;
    bool m_verifyPatches = true;
    int m_verifyCalls = 0;
    int m_verifyFailures = 0;
    int m_verifyFixes = 0;
    // Files that failed verification in this answer and have not passed yet: a later pass counts into verifyFixes.
    QSet<QString> m_verifyFailedPaths;

    // Staged patch results for this answer (relative path -> new content).
    QHash<QString, QString> m_stagedEdits;
    // Staged deletions for this answer (relative paths). Never set together with m_stagedEdits.
    QSet<QString> m_stagedDeletes;
    // Staged path -> on-disk fingerprint at staging time (mtime + size + SHA-1)
    QHash<QString, FileFingerprint> m_stagedFingerprints;
    // Relative paths already written to disk in this answer: index tools use them to flag index_stale.
    QSet<QString> m_committedFiles;
    // Relative paths whose on-disk content changed outside the AI this turn (deduplicated, reported as a count).
    QSet<QString> m_externalWrites;

    // Same-turn commit (commit_edits): keeps done and this proposal while the UI confirmation is pending.
    std::function<void(const QJsonObject &)> m_commitDone;
    QVector<EditProposal> m_pendingCommitEdits;
};

#endif // PATCHAPPLIER_H
