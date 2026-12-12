// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef PROJECTTOOLS_H
#define PROJECTTOOLS_H

#include "CodeIndexSnapshot.h"
#include "ToolRegistry.h"

#include <QHash>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <utility>

// Line ranges of one file that have already been returned in full. Reusable only while
// size/mtime are unchanged; the Provider keeps it across responses and persists it with
// the session, while within one round the tools maintain it themselves.
struct ReadCoverage
{
    qint64 size = -1;
    qint64 lastModified = 0;
    int totalLines = 0;
    QVector<QPair<int, int>> ranges;
};

// Ranges dropped by aging but read back later. File identity is included, so the whole
// entry is invalidated if the file changed between the two reads, preventing new content
// from being miscounted as a re-fetch after aging.
struct DroppedCoverage
{
    qint64 size = -1;
    qint64 lastModified = 0;
    int totalLines = 0;
    QVector<QPair<int, int>> ranges;
};

// Read metrics for one response: the denominator is the body bytes actually sent into
// context, the numerator is the part of it that falls on already covered, unchanged
// ranges (only produced by force=true).
struct ReadStats
{
    qint64 totalBytes = 0;
    qint64 rereadBytes = 0;
    QStringList forceReasons;
    // Bytes and rounds the model read back after aging moved the body out of context
    // (repeated reads within one round count once).
    qint64 refetchBytes = 0;
    int refetchRounds = 0;
    int lastRefetchRound = -1; // internal: last round already counted
};

// Project file tool group: read_file / list_files / search_text.
// Depends only on the project root, the staged overlay and the index snapshot; no
// QtNetwork / QProcess needed.
class ProjectTools
{
public:
    struct Context
    {
        QString root;                  // project root (normalized path)
        QString activeFile;            // currently open editor file (relative path)
        std::function<QString()> activeFileText;
        std::function<bool(const QString &)> dirtyChecker;
        const QHash<QString, QString> *stagedEdits = nullptr;
        const QSet<QString> *stagedDeletes = nullptr;
        const QSet<QString> *committedFiles = nullptr;
        CodeIndexSnapshotPtr index;
        // Reused across responses: when null the tools build their own (scoped to one
        // round), and probes can drive it directly.
        QHash<QString, ReadCoverage> *readCoverage = nullptr;
        ReadStats *readStats = nullptr;
        // Read coverage dropped in this response due to round aging; reading those lines
        // back counts as refetch rather than reread.
        QHash<QString, DroppedCoverage> *droppedCoverage = nullptr;
        std::function<int()> currentRound;
    };

    explicit ProjectTools(Context context);

    void registerTools(ToolRegistry &registry) const;

private:
    Context m_context;
};

#endif // PROJECTTOOLS_H
