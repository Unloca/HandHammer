// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef INDEXTOOLS_H
#define INDEXTOOLS_H

#include "CodeIndexSnapshot.h"
#include "ToolRegistry.h"

#include <QHash>
#include <QString>

#include <functional>

// Read-only tool group backed by the code index: no QtNetwork / QProcess dependency, only the
// index snapshot, the staged overlay and an "index is stale" callback.
class IndexTools
{
public:
    struct Context
    {
        CodeIndexSnapshotPtr index;
        std::function<bool()> indexStale;
        const QHash<QString, QString> *stagedOverlay = nullptr;
    };

    explicit IndexTools(Context context);

    void registerTools(ToolRegistry &registry) const;

private:
    Context m_context;
};

#endif // INDEXTOOLS_H
