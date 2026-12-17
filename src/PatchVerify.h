// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef PATCHVERIFY_H
#define PATCHVERIFY_H

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

// Assembles the lightweight validation result for the apply_patch staging phase (C4-1/C4-2).
// Pure data handling only, no compiler launch, so it is easy to test alone; the actual
// compilation is done by Diagnostics::check.
namespace PatchVerify {

// File suffixes that need syntax checking: C/C++ sources and headers, Python scripts.
bool isCppSource(const QString &path);
bool isPythonSource(const QString &path);

// Extract up to maxErrors structured errors from compiler diagnostic text:
// [{file, line, column, severity, code, message}].
// Recognizes the gcc/clang "path:line:col: error: message" form; the error code is the
// trailing [-W...] of the message.
QJsonArray parseErrors(const QString &diagnostics, int maxErrors = 5);

// Fold one syntax check result into the apply_patch success result.
// - check.ok == true: return as is, append nothing (adds no round).
// - check carries error (compiler unavailable/timeout and other infrastructure issues):
//   mark verify_skipped, do not block.
// - Syntax errors: append verify_ok=false, verify_errors and the first diagnostic lines,
//   and note that a full build is unnecessary.
QJsonObject mergeResult(const QString &path, const QJsonObject &checkResult,
                        QJsonObject patchResult);

} // namespace PatchVerify

#endif // PATCHVERIFY_H
