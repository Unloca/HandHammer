// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef DIAGNOSTICS_H
#define DIAGNOSTICS_H

#include "ToolRegistry.h"

#include <QHash>
#include <QJsonObject>
#include <QString>

// Single-file syntax check: parse one file with clang -fsyntax-only and return the compiler diagnostics to the model directly.
// The goal is "self-check right after editing", without running run_build for the whole project over one compile error.
// Depends only on QtCore (QProcess) and compile_commands.json; no network or index needed.
class Diagnostics
{
public:
    struct Context
    {
        QString root;     // Project root (canonical path)
        QString buildDir; // Optional: explicit build directory (its compile_commands.json wins)
        // Patches staged for this turn (relative path -> new content). On a hit the staged content goes
        // into a temp file before compiling, so a self-check works before apply_patch hits the disk.
        const QHash<QString, QString> *stagedOverlay = nullptr;
    };

    explicit Diagnostics(Context context);

    // Runs a -fsyntax-only check on a project-relative path. Result matches the diagnostics tool:
    // {ok, path, source, compiler, command, compile_commands, exit_code, elapsed_ms,
    //  diagnostics, truncated}; {error} on an invalid path or no usable compiler.
    QJsonObject check(const QString &relativePath) const;

    void registerTools(ToolRegistry &registry) const;

private:
    Context m_context;
};

#endif // DIAGNOSTICS_H
