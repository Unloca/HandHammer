// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef CODEINDEXSNAPSHOT_H
#define CODEINDEXSNAPSHOT_H

#include "IndexBuilder.h"

#include <QHash>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QVector>

// Read-only index snapshot for AI tool queries.
// The main window builds it from the current project's in-memory index;
// QVector/QHash are implicitly shared, so building the snapshot only bumps
// reference counts instead of copying hundreds of thousands of keywords.
struct CodeIndexSnapshot
{
    QString root;                                   // Project root (absolute path)
    QVector<KeywordRecord> records;                 // Keywords (name, type, file, line)
    QStringList files;                              // Files in the index (relative paths)
    QHash<QString, QVector<int>> rowsByName;        // Name -> records index
    QHash<QString, QVector<int>> rowsByFile;        // File -> records index
};
using CodeIndexSnapshotPtr = QSharedPointer<const CodeIndexSnapshot>;

#endif // CODEINDEXSNAPSHOT_H
