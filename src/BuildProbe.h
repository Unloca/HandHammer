// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef BUILDPROBE_H
#define BUILDPROBE_H

#include <QString>
#include <QStringList>

// Build directory probe result. Read-only checks only; no command is executed.
struct BuildProbeResult
{
    QString buildDir;         // Absolute path; empty when no usable build directory exists
    QString cmakeCache;       // Absolute path of CMakeCache.txt
    QString compileCommands;  // Absolute path of compile_commands.json (may be empty)
    QString generator;        // CMake generator (Ninja / Unix Makefiles...), empty when unknown
    bool hasCMakeLists = false; // Whether the project root has a CMakeLists.txt
};

// Probe the build directory: build first, then *-build/build-*/out, then an in-source build at the root.
// With several candidates, take the one whose CMakeCache.txt was modified last (usually the latest configure/build).
BuildProbeResult probeBuildDirectory(const QString &projectRoot);

// Build command in argv form (no shell). An empty target builds the default target.
// Always uses `cmake --build`, which works for both Ninja and Make generators.
QStringList buildArguments(const BuildProbeResult &probe, const QString &target);

// CTest command in argv form. An empty regex runs all tests.
QStringList testArguments(const QString &regex);

// Join argv back into a displayable, allowlist-matchable command line: arguments containing whitespace, quotes, backslashes or shell operators are double-quoted and escaped.
QString joinCommandLine(const QStringList &arguments);

#endif // BUILDPROBE_H
