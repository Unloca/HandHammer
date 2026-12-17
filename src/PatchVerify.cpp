// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "PatchVerify.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

namespace PatchVerify {

namespace {

constexpr int kMaxDiagnosticsLines = 5;
constexpr int kMaxDiagnosticsChars = 1500;

QString firstLines(const QString &text)
{
    QStringList lines;
    const QStringList all = text.split(QLatin1Char('\n'));
    for (const QString &line : all) {
        if (line.trimmed().isEmpty())
            continue;
        lines.append(line);
        if (lines.size() >= kMaxDiagnosticsLines)
            break;
    }
    QString excerpt = lines.join(QLatin1Char('\n'));
    if (excerpt.size() > kMaxDiagnosticsChars)
        excerpt = excerpt.left(kMaxDiagnosticsChars);
    return excerpt;
}

} // namespace

bool isCppSource(const QString &path)
{
    static const QStringList suffixes{
        QStringLiteral("c"),   QStringLiteral("cc"),  QStringLiteral("cpp"),
        QStringLiteral("cxx"), QStringLiteral("h"),   QStringLiteral("hh"),
        QStringLiteral("hpp"), QStringLiteral("hxx")};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

bool isPythonSource(const QString &path)
{
    return QFileInfo(path).suffix().toLower() == QLatin1String("py");
}

QJsonArray parseErrors(const QString &diagnostics, int maxErrors)
{
    // gcc:   path:line:col: error: message [-Wxxx]
    // clang: path:line:col: error: message [-Wxxx]
    static const QRegularExpression pattern(QStringLiteral(
        "^(.+?):(\\d+)(?::(\\d+))?:\\s*(fatal error|error|warning|note):\\s*(.*)$"));
    static const QRegularExpression codePattern(QStringLiteral("\\[([^\\]]+)\\]\\s*$"));

    QJsonArray errors;
    const QStringList lines = diagnostics.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (errors.size() >= maxErrors)
            break;
        const QRegularExpressionMatch match = pattern.match(line.trimmed());
        if (!match.hasMatch())
            continue;

        // Only error / fatal error are blockers; warning/note stay out of the structured error
        // list, so compiler advice is not reported as a failed patch.
        const QString severity = match.captured(4);
        if (severity != QLatin1String("error") && severity != QLatin1String("fatal error"))
            continue;

        QString message = match.captured(5).trimmed();
        QString code;
        const QRegularExpressionMatch codeMatch = codePattern.match(message);
        if (codeMatch.hasMatch()) {
            code = codeMatch.captured(1);
            message = message.left(codeMatch.capturedStart()).trimmed();
        }

        QJsonObject item{{QStringLiteral("file"), match.captured(1)},
                         {QStringLiteral("line"), match.captured(2).toInt()},
                         {QStringLiteral("column"), match.captured(3).toInt()},
                         {QStringLiteral("severity"), severity},
                         {QStringLiteral("message"), message}};
        if (!code.isEmpty())
            item.insert(QStringLiteral("code"), code);
        errors.append(item);
    }
    return errors;
}

QJsonObject mergeResult(const QString &path, const QJsonObject &checkResult,
                        QJsonObject patchResult)
{
    if (checkResult.value(QStringLiteral("ok")).toBool())
        return patchResult;

    if (checkResult.contains(QStringLiteral("error"))) {
        // Infrastructure problem (no compiler, process timeout): mark it skipped, do not call the patch failed.
        patchResult.insert(QStringLiteral("verify_skipped"), true);
        patchResult.insert(QStringLiteral("verify_skip_reason"),
                           checkResult.value(QStringLiteral("error")));
        return patchResult;
    }

    const QString diagnostics = checkResult.value(QStringLiteral("diagnostics")).toString();
    patchResult.insert(QStringLiteral("verify_ok"), false);
    patchResult.insert(QStringLiteral("verify_path"), path);
    patchResult.insert(QStringLiteral("verify_errors"), parseErrors(diagnostics));
    patchResult.insert(QStringLiteral("verify_diagnostics"), firstLines(diagnostics));
    patchResult.insert(
        QStringLiteral("note"),
        QStringLiteral("The change is staged but failed a syntax check. Fix these errors in "
                       "this answer and re-apply the patch; do not run a full build to discover "
                       "them again."));
    return patchResult;
}

} // namespace PatchVerify
