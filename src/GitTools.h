// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef GITTOOLS_H
#define GITTOOLS_H

#include "ToolRegistry.h"

#include <QHash>
#include <QSet>
#include <QString>

// Read-only git tool group: git_status / git_diff.
// Depends only on QtCore (QProcess/QDir/QFile/QJson*), needs no network or QObject.
// "Reads overlay to cover staged changes": while patches from apply_patch / create_file
// are not yet on disk, status and unified diff are still generated from the overlay
// content, so the model sees exactly what will end up committed.
class GitTools
{
public:
    struct Context
    {
        QString root; // absolute project root path
        // Patches staged this round: project-root-relative path -> new content not yet on
        // disk (after apply_patch/create_file, before commit)
        const QHash<QString, QString> *stagedOverlay = nullptr;
        // Deletions staged this round: project-root-relative paths
        const QSet<QString> *stagedDeletes = nullptr;
    };

    explicit GitTools(Context context);

    void registerTools(ToolRegistry &registry) const;

private:
    Context m_context;
};

#endif // GITTOOLS_H
