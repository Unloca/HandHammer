// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TEXTSEARCHINDEX_H
#define TEXTSEARCHINDEX_H

#include "IndexBuilder.h"

// Full-text search acceleration layer built on SQLite FTS5 (trigram).
// The index lives at handhammer.fts.db in the project root and can be deleted and rebuilt anytime.
// When unusable (regex, literal shorter than 3 chars, missing QSQLITE driver, write failure),
// search() returns false and callers fall back to scanning files, with identical behavior and results.
namespace TextSearchIndex {

bool search(const QString &rootDir, const QStringList &relativeFiles, const QString &text,
            const SearchOptions &options, IndexBuilder::CancelFlag *cancel = nullptr,
            const QHash<QString, QString> *overlay = nullptr,
            QVector<SearchHit> *hits = nullptr);

} // namespace TextSearchIndex

#endif // TEXTSEARCHINDEX_H
