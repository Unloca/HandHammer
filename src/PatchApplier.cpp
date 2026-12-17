// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "PatchApplier.h"

#include "AgentLoop.h"
#include "PatchVerify.h"
#include "ToolArgs.h"
#include "ToolSupport.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

// ---- strict matching helpers for apply_patch ----

// Count non-overlapping occurrences of needle in haystack
int countOccurrences(const QString &haystack, const QString &needle)
{
    if (needle.isEmpty())
        return 0;
    int count = 0;
    int from = 0;
    while (true) {
        const int index = haystack.indexOf(needle, from);
        if (index < 0)
            break;
        ++count;
        from = index + needle.size();
    }
    return count;
}

int lineNumberAt(const QString &text, int offset)
{
    int line = 1;
    const int limit = qMin(offset, text.size());
    for (int i = 0; i < limit; ++i) {
        if (text.at(i) == QLatin1Char('\n'))
            ++line;
    }
    return line;
}

// Split into lines and drop the empty element a trailing newline produces; the newline is restored after applying
QStringList textLines(const QString &text)
{
    QStringList lines = text.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty() && text.endsWith(QLatin1Char('\n')))
        lines.removeLast();
    return lines;
}

// Old start line of the first hunk in the unified diff, used to locate the failure context
int firstHunkOldLine(const QString &diff)
{
    static const QRegularExpression re(QStringLiteral("^@@\\s*-(\\d+)"));
    const QStringList lines = diff.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch match = re.match(line);
        if (match.hasMatch())
            return match.captured(1).toInt();
    }
    return 0;
}

// Failure backfill: provide the target file's current real content (preferring the old_text anchor or
// around start_line), so the model can fix old_text in the same turn without another read_file; the
// content itself may already have aged into a summary.
QJsonObject failureExcerpt(const QString &content, const QString &oldText, int hintLine)
{
    const QStringList lines = textLines(content);
    const int total = lines.size();
    if (total == 0) {
        return QJsonObject{{QStringLiteral("current_excerpt"), QString()},
                           {QStringLiteral("excerpt_start_line"), 0},
                           {QStringLiteral("excerpt_end_line"), 0},
                           {QStringLiteral("total_lines"), 0},
                           {QStringLiteral("excerpt_anchor_found"), false}};
    }

    int center = hintLine;
    bool anchorFound = center >= 1 && center <= total;
    if (!anchorFound) {
        // Use the longest old_text line as the anchor: compare exactly, then whitespace-normalized.
        QString best;
        for (const QString &line : oldText.split(QLatin1Char('\n'))) {
            if (line.trimmed().size() > best.size())
                best = line.trimmed();
        }
        const auto findAnchor = [&](bool normalizeWhitespace) {
            for (int i = 0; i < total; ++i) {
                const QString candidate =
                    normalizeWhitespace ? lines.at(i).simplified() : lines.at(i).trimmed();
                if (candidate == best && !best.isEmpty()) {
                    center = i + 1;
                    return true;
                }
            }
            return false;
        };
        if (best.size() >= 4)
            anchorFound = findAnchor(false) || findAnchor(true);
    }
    if (!anchorFound)
        center = 1;

    // Small files get the full text; large ones +/-20 lines around the failure; output capped at 20KB.
    const bool wholeFile = total <= 300;
    const int begin = wholeFile ? 1 : qMax(1, center - 20);
    int end = wholeFile ? total : qMin(total, center + 20);
    QString excerpt;
    for (int i = begin; i <= end; ++i) {
        if (!excerpt.isEmpty())
            excerpt += QLatin1Char('\n');
        excerpt += lines.at(i - 1);
        if (excerpt.size() >= 20000) {
            end = i;
            break;
        }
    }
    return QJsonObject{{QStringLiteral("current_excerpt"), excerpt},
                       {QStringLiteral("excerpt_start_line"), begin},
                       {QStringLiteral("excerpt_end_line"), end},
                       {QStringLiteral("total_lines"), total},
                       {QStringLiteral("excerpt_anchor_found"), anchorFound}};
}

// old_text must match exactly once in the whole file; when start_line is given the match must sit at that line.
// No fuzzy matching: on failure the model re-reads the file, which avoids patching the wrong place.
bool applyTextReplacement(const QString &content, const QString &oldText, const QString &newText,
                          int startLine, QString *out, QString *error)
{
    if (oldText.isEmpty()) {
        *error = QStringLiteral("old_text is empty; include the exact text to replace");
        return false;
    }
    const int count = countOccurrences(content, oldText);
    if (count == 0) {
        *error = QStringLiteral(
            "old_text was not found. Re-read the file and copy the exact text (including "
            "indentation) before retrying.");
        return false;
    }
    if (count > 1) {
        *error = QStringLiteral("old_text matches %1 locations; include more surrounding lines "
                                "so that it is unique.")
                     .arg(count);
        return false;
    }
    const int index = content.indexOf(oldText);
    if (startLine > 0) {
        const int actualLine = lineNumberAt(content, index);
        if (actualLine != startLine) {
            *error = QStringLiteral("old_text is at line %1, not %2. Re-read the file before "
                                    "retrying.")
                         .arg(actualLine)
                         .arg(startLine);
            return false;
        }
    }
    *out = content;
    out->replace(index, oldText.size(), newText);
    return true;
}

// Apply a unified diff: each hunk's context block must match exactly once in the file; multiple
// matches are disambiguated by the old line numbers in the hunk header, and a still-ambiguous hunk is
// reported as an error.
bool applyUnifiedDiff(const QString &content, const QString &diff, QString *out, QString *error)
{
    struct Hunk
    {
        int oldStart = 0;
        QStringList oldLines;
        QStringList newLines;
    };

    static const QRegularExpression header(
        QStringLiteral("^@@\\s+-(\\d+)(?:,(\\d+))?\\s+\\+(\\d+)(?:,(\\d+))?\\s+@@"));

    QVector<Hunk> hunks;
    Hunk current;
    bool inHunk = false;
    bool sawHeader = false;

    const QStringList diffLines = diff.split(QLatin1Char('\n'));
    for (const QString &line : diffLines) {
        if (line.startsWith(QLatin1String("@@"))) {
            const QRegularExpressionMatch match = header.match(line);
            if (!match.hasMatch()) {
                *error = QStringLiteral("invalid hunk header: %1").arg(line.left(80));
                return false;
            }
            if (inHunk)
                hunks.append(current);
            current = Hunk();
            current.oldStart = match.captured(1).toInt();
            inHunk = true;
            sawHeader = true;
            continue;
        }
        if (!inHunk) // diff --git / --- / +++ headers take no part in matching
            continue;
        if (line.startsWith(QLatin1String("\\ No newline")))
            continue;
        if (line.startsWith(QLatin1Char('+'))) {
            current.newLines.append(line.mid(1));
        } else if (line.startsWith(QLatin1Char('-'))) {
            current.oldLines.append(line.mid(1));
        } else if (line.startsWith(QLatin1Char(' ')) || line.isEmpty()) {
            const QString text = line.isEmpty() ? QString() : line.mid(1);
            current.oldLines.append(text);
            current.newLines.append(text);
        } else {
            *error = QStringLiteral("unexpected line in hunk: %1").arg(line.left(80));
            return false;
        }
    }
    if (inHunk)
        hunks.append(current);
    if (!sawHeader || hunks.isEmpty()) {
        *error = QStringLiteral("no @@ hunks found in diff");
        return false;
    }

    QStringList lines = textLines(content);
    for (const Hunk &hunk : hunks) {
        if (hunk.oldLines.isEmpty()) {
            // Pure insertion: locate by the old line number from the hunk header
            const int at = qBound(0, hunk.oldStart - 1, lines.size());
            for (int i = 0; i < hunk.newLines.size(); ++i)
                lines.insert(at + i, hunk.newLines.at(i));
            continue;
        }

        QVector<int> matches;
        for (int i = 0; i + hunk.oldLines.size() <= lines.size(); ++i) {
            bool equal = true;
            for (int j = 0; j < hunk.oldLines.size(); ++j) {
                if (lines.at(i + j) != hunk.oldLines.at(j)) {
                    equal = false;
                    break;
                }
            }
            if (equal)
                matches.append(i);
        }

        int target = -1;
        if (matches.size() == 1) {
            target = matches.first();
        } else if (matches.size() > 1) {
            const int expected = hunk.oldStart - 1;
            if (expected >= 0 && matches.contains(expected)) {
                target = expected;
            } else {
                *error = QStringLiteral("hunk context matches %1 locations; include more "
                                        "surrounding lines.")
                             .arg(matches.size());
                return false;
            }
        } else {
            *error = QStringLiteral("hunk at old line %1 does not match the file. Re-read the "
                                    "file before retrying.")
                         .arg(hunk.oldStart);
            return false;
        }

        lines.erase(lines.begin() + target, lines.begin() + target + hunk.oldLines.size());
        for (int i = 0; i < hunk.newLines.size(); ++i)
            lines.insert(target + i, hunk.newLines.at(i));
    }

    *out = lines.join(QLatin1Char('\n'));
    if (content.endsWith(QLatin1Char('\n')))
        out->append(QLatin1Char('\n'));
    return true;
}

} // namespace

PatchApplier::PatchApplier(AgentLoop *agent, QObject *parent)
    : QObject(parent)
    , m_agent(agent)
{
}

void PatchApplier::invalidateToolCache()
{
    if (m_invalidateCache)
        m_invalidateCache();
}

QJsonObject PatchApplier::verifyStagedResult(const QString &key, QJsonObject result)
{
    if (!m_verifyPatches || !m_syntaxChecker
        || !(PatchVerify::isCppSource(key) || PatchVerify::isPythonSource(key)))
        return result;

    ++m_verifyCalls;
    const QJsonObject check = m_syntaxChecker(key);
    if (check.contains(QStringLiteral("error"))) {
        // No compiler, process timeout and the like: mark it skipped, without blocking the staged patch.
        result.insert(QStringLiteral("verify_skipped"), true);
        result.insert(QStringLiteral("verify_skip_reason"),
                      check.value(QStringLiteral("error")));
        return result;
    }
    if (check.value(QStringLiteral("ok")).toBool()) {
        if (m_verifyFailedPaths.remove(key))
            ++m_verifyFixes;
        return result;
    }

    ++m_verifyFailures;
    m_verifyFailedPaths.insert(key);
    return PatchVerify::mergeResult(key, check, result);
}

QJsonArray PatchApplier::stagedSnapshot() const
{
    auto fingerprintJson = [](const FileFingerprint &fp) {
        QJsonObject obj;
        obj.insert(QStringLiteral("exists"), fp.exists);
        obj.insert(QStringLiteral("size"), double(fp.size));
        obj.insert(QStringLiteral("mtime_ms"), double(fp.mtimeMs));
        obj.insert(QStringLiteral("digest"), QString::fromLatin1(fp.digest.toBase64()));
        return obj;
    };

    QJsonArray snapshot;
    for (auto it = m_stagedEdits.cbegin(); it != m_stagedEdits.cend(); ++it) {
        QJsonObject obj;
        obj.insert(QStringLiteral("path"), it.key());
        obj.insert(QStringLiteral("kind"), QStringLiteral("edit"));
        obj.insert(QStringLiteral("content"), it.value());
        obj.insert(QStringLiteral("fingerprint"),
                   fingerprintJson(m_stagedFingerprints.value(it.key())));
        snapshot.append(obj);
    }
    for (const QString &path : m_stagedDeletes) {
        QJsonObject obj;
        obj.insert(QStringLiteral("path"), path);
        obj.insert(QStringLiteral("kind"), QStringLiteral("delete"));
        obj.insert(QStringLiteral("fingerprint"), fingerprintJson(m_stagedFingerprints.value(path)));
        snapshot.append(obj);
    }
    return snapshot;
}

bool PatchApplier::restoreStaged(const QJsonArray &snapshot, QString *error)
{
    for (const QJsonValue &value : snapshot) {
        if (!value.isObject()) {
            if (error)
                *error = tr("Restore staged patch: the entry is not an object");
            return false;
        }
        const QJsonObject obj = value.toObject();
        const QString path = obj.value(QStringLiteral("path")).toString();
        if (path.isEmpty() || QDir::isAbsolutePath(path) || path.contains(QStringLiteral(".."))) {
            if (error)
                *error = tr("Restore staged patch: invalid path %1").arg(path);
            return false;
        }

        const QJsonObject fingerprint = obj.value(QStringLiteral("fingerprint")).toObject();
        FileFingerprint fp;
        fp.exists = fingerprint.value(QStringLiteral("exists")).toBool();
        fp.size = qint64(fingerprint.value(QStringLiteral("size")).toDouble());
        fp.mtimeMs = qint64(fingerprint.value(QStringLiteral("mtime_ms")).toDouble());
        fp.digest = QByteArray::fromBase64(
            fingerprint.value(QStringLiteral("digest")).toString().toLatin1());
        m_stagedFingerprints.insert(path, fp);

        if (obj.value(QStringLiteral("kind")).toString() == QLatin1String("delete"))
            m_stagedDeletes.insert(path);
        else
            m_stagedEdits.insert(path, obj.value(QStringLiteral("content")).toString());
    }
    invalidateToolCache();
    return true;
}

void PatchApplier::reset()
{
    m_stagedEdits.clear();
    m_stagedDeletes.clear();
    m_stagedFingerprints.clear();
    m_committedFiles.clear();
    m_externalWrites.clear();
    m_pendingCommitEdits.clear();
    m_commitDone = nullptr;
    m_verifyCalls = 0;
    m_verifyFailures = 0;
    m_verifyFixes = 0;
    m_verifyFailedPaths.clear();
}

void PatchApplier::onResponseTruncated()
{
    m_pendingCommitEdits.clear();
    m_commitDone = nullptr;
    if (m_stagedEdits.isEmpty() && m_stagedDeletes.isEmpty())
        return;
    m_stagedEdits.clear();
    m_stagedDeletes.clear();
    m_stagedFingerprints.clear();
    emit notice(tr("The model output was truncated at the length limit; the unconfirmed changes"
                   " staged in this turn were discarded"));
}

// Registers apply_patch: only the changed fragment is sent, avoiding the token cost and truncation
// risk of rewriting a whole large file.
// Strict matching (old_text must match exactly once) is validated by the server; on failure the error
// goes back to the model verbatim so it re-reads and retries.
void PatchApplier::registerTools()
{
    const QString root = QFileInfo(m_projectRoot).canonicalFilePath();

    m_agent->registerTool(
        QStringLiteral("apply_patch"),
        QStringLiteral(
            "Modify an existing UTF-8 text file inside the project with a strict, unique match. "
            "Arguments: {\"path\": \"<relative path>\", \"old_text\": \"<exact text to "
            "replace>\", \"new_text\": \"<replacement>\", \"start_line\": <optional 1-based "
            "line number>} OR {\"path\": \"...\", \"diff\": \"<unified diff with @@ hunks>\"} OR "
            "{\"path\": \"...\", \"patches\": [{\"old_text\": \"...\", \"new_text\": \"...\", "
            "\"start_line\": <optional>}, ...]}. patches are applied atomically in order: if any "
            "entry fails, the file is not modified and failed_index is returned. "
            "old_text must occur exactly once in the file; if it matches zero or multiple "
            "locations the call fails. On failure the result includes current_excerpt and "
            "excerpt_start_line with the file's current text (line-addressed) so you can rebuild "
            "old_text and retry without another read; conversation digests may not reflect "
            "earlier staged patches. "
            "No fuzzy matching is applied. Use apply_patch for every change to an existing file "
            "larger than 200 lines; a full-file ```edit rewrite is only accepted for small files."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("path"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("old_text"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("new_text"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("start_line"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                 {QStringLiteral("diff"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("patches"),
                  QJsonObject{
                      {QStringLiteral("type"), QStringLiteral("array")},
                      {QStringLiteral("items"),
                       QJsonObject{
                           {QStringLiteral("type"), QStringLiteral("object")},
                           {QStringLiteral("properties"),
                            QJsonObject{
                                {QStringLiteral("old_text"),
                                 QJsonObject{{QStringLiteral("type"),
                                              QStringLiteral("string")}}},
                                {QStringLiteral("new_text"),
                                 QJsonObject{{QStringLiteral("type"),
                                              QStringLiteral("string")}}},
                                {QStringLiteral("start_line"),
                                 QJsonObject{{QStringLiteral("type"),
                                              QStringLiteral("integer")}}}}},
                           {QStringLiteral("required"),
                            QJsonArray{QStringLiteral("old_text"),
                                       QStringLiteral("new_text")}}}}}}}},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("path")}}},
        [this, root](const QJsonObject &args) {
            if (root.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}};

            const QString relative = args.value(QStringLiteral("path")).toString().trimmed();
            if (relative.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing path")}};

            QString canonical;
            QString key;
            if (!resolveInsideProject(root, relative, &canonical, &key))
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("path is outside the project")}};

            if (m_stagedDeletes.contains(key))
                return QJsonObject{
                    {QStringLiteral("applied"), false},
                    {QStringLiteral("error"),
                     QStringLiteral("file is staged for deletion; create it again if needed")}};

            const QFileInfo info(canonical);
            if (!info.exists()) {
                return QJsonObject{
                    {QStringLiteral("applied"), false},
                    {QStringLiteral("error"),
                     QStringLiteral("file does not exist; use create_file to create it. "
                                    "apply_patch only modifies existing files.")}};
            }

            // With unsaved edits in the editor the disk content is not the baseline the user sees:
            // refuse the patch, otherwise it matches stale content and committing afterwards would
            // overwrite the user's edits.
            if (m_dirtyChecker && m_dirtyChecker(canonical)) {
                return QJsonObject{
                    {QStringLiteral("applied"), false},
                    {QStringLiteral("error"),
                     QStringLiteral("the file has unsaved editor changes; ask the user to save or "
                                    "discard them before patching, or call discard_staged_edits "
                                    "then re-read the file")}};
            }

            // One answer may patch a file repeatedly: base each patch on the staged content, not on disk
            QString content;
            const auto staged = m_stagedEdits.constFind(key);
            if (staged != m_stagedEdits.constEnd()) {
                content = staged.value();
            } else {
                QFile file(canonical);
                if (!file.open(QIODevice::ReadOnly))
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("cannot open file")}};
                const QByteArray data = file.readAll();
                file.close();
                if (data.contains('\0'))
                    return QJsonObject{{QStringLiteral("error"), QStringLiteral("binary file")}};
                content = QString::fromUtf8(data);
            }

            const QString diff = args.value(QStringLiteral("diff")).toString();
            const bool hasDiff = !diff.trimmed().isEmpty();
            const QJsonArray patches = args.value(QStringLiteral("patches")).toArray();
            const bool hasPatches = !patches.isEmpty();
            const bool hasReplacement = args.contains(QStringLiteral("old_text"))
                || args.contains(QStringLiteral("new_text"));

            QString patched;
            QString error;
            bool ok = false;
            int failedIndex = -1;
            if (hasDiff && (hasPatches || hasReplacement)) {
                error = QStringLiteral("\"diff\", \"patches\" and \"old_text\"/\"new_text\" are "
                                       "mutually exclusive; provide only one");
            } else if (hasDiff) {
                ok = applyUnifiedDiff(content, diff, &patched, &error);
            } else if (hasPatches) {
                // Atomic multi-part: applied in order to one in-memory content; any failure stages nothing
                QString working = content;
                for (int i = 0; i < patches.size(); ++i) {
                    const QJsonObject item = patches.at(i).toObject();
                    if (!item.contains(QStringLiteral("old_text"))
                        || !item.contains(QStringLiteral("new_text"))) {
                        error = QStringLiteral("patches[%1] must contain old_text and new_text")
                                    .arg(i);
                        failedIndex = i;
                        break;
                    }
                    QString next;
                    QString itemError;
                    if (!applyTextReplacement(
                            working, item.value(QStringLiteral("old_text")).toString(),
                            item.value(QStringLiteral("new_text")).toString(),
                            item.value(QStringLiteral("start_line")).toInt(), &next, &itemError)) {
                        error = QStringLiteral("patches[%1]: %2").arg(i).arg(itemError);
                        failedIndex = i;
                        break;
                    }
                    working = next;
                }
                if (failedIndex < 0) {
                    ok = true;
                    patched = working;
                }
            } else if (hasReplacement) {
                ok = applyTextReplacement(content,
                                          args.value(QStringLiteral("old_text")).toString(),
                                          args.value(QStringLiteral("new_text")).toString(),
                                          args.value(QStringLiteral("start_line")).toInt(),
                                          &patched, &error);
            } else {
                error = QStringLiteral("provide \"diff\", \"patches\" or \"old_text\"/\"new_text\"");
            }
            if (!ok) {
                QJsonObject result{{QStringLiteral("applied"), false},
                                   {QStringLiteral("error"), error}};
                if (failedIndex >= 0)
                    result.insert(QStringLiteral("failed_index"), failedIndex);
                if (hasDiff || hasPatches || hasReplacement) {
                    // Backfill the real content on failure: the model can fix old_text now, without guessing
                    const int hintLine = hasDiff
                        ? firstHunkOldLine(diff)
                        : args.value(QStringLiteral("start_line")).toInt();
                    const QString anchor = hasPatches
                        ? patches.at(qBound(0, failedIndex, patches.size() - 1))
                              .toObject()
                              .value(QStringLiteral("old_text"))
                              .toString()
                        : args.value(QStringLiteral("old_text")).toString();
                    const QJsonObject excerpt = failureExcerpt(content, anchor, hintLine);
                    result.insert(QStringLiteral("current_excerpt"),
                                  excerpt.value(QStringLiteral("current_excerpt")));
                    result.insert(QStringLiteral("excerpt_start_line"),
                                  excerpt.value(QStringLiteral("excerpt_start_line")));
                    result.insert(QStringLiteral("excerpt_end_line"),
                                  excerpt.value(QStringLiteral("excerpt_end_line")));
                    result.insert(QStringLiteral("total_lines"),
                                  excerpt.value(QStringLiteral("total_lines")));
                    result.insert(QStringLiteral("stale_read"), true);
                    result.insert(
                        QStringLiteral("note"),
                        QStringLiteral("The file was not modified. Rebuild old_text from "
                                       "current_excerpt (line-addressed by excerpt_start_line) "
                                       "and retry; older conversation digests may not reflect "
                                       "earlier staged patches."));
                }
                return result;
            }
            if (patched == content)
                return QJsonObject{{QStringLiteral("applied"), false},
                                   {QStringLiteral("error"),
                                    QStringLiteral("patch produced no change")}};

            // Stage first: patches for several files in one turn are confirmed and written together when
            // the answer ends, and any failure rolls everything back - no half-edited workspace.
            m_stagedEdits.insert(key, patched);
            // Record the disk version the staging is based on, to detect later whether a command changed it
            recordStagedFingerprint(key);

            // Line deltas for the trace: count +/- from the diff, estimate replacements from line counts
            int addedLines = 0;
            int removedLines = 0;
            const auto lineCount = [](const QString &text) -> int {
                if (text.isEmpty())
                    return 0;
                return int(text.count(QLatin1Char('\n'))
                           + (text.endsWith(QLatin1Char('\n')) ? 0 : 1));
            };
            if (hasDiff) {
                const QStringList diffLines = diff.split(QLatin1Char('\n'));
                for (const QString &line : diffLines) {
                    if (line.startsWith(QLatin1String("+++"))
                        || line.startsWith(QLatin1String("---")))
                        continue;
                    if (line.startsWith(QLatin1Char('+')))
                        ++addedLines;
                    else if (line.startsWith(QLatin1Char('-')))
                        ++removedLines;
                }
            } else if (hasPatches) {
                for (const QJsonValue &value : patches) {
                    const QJsonObject item = value.toObject();
                    addedLines += lineCount(item.value(QStringLiteral("new_text")).toString());
                    removedLines += lineCount(item.value(QStringLiteral("old_text")).toString());
                }
            } else {
                addedLines = lineCount(args.value(QStringLiteral("new_text")).toString());
                removedLines = lineCount(args.value(QStringLiteral("old_text")).toString());
            }

            QJsonObject result{
                {QStringLiteral("applied"), true},
                {QStringLiteral("staged"), true},
                {QStringLiteral("path"), key},
                {QStringLiteral("added_lines"), addedLines},
                {QStringLiteral("removed_lines"), removedLines},
                {QStringLiteral("bytes_before"), content.toUtf8().size()},
                {QStringLiteral("bytes_after"), patched.toUtf8().size()},
                {QStringLiteral("note"),
                 QStringLiteral("The change is staged. Call commit_edits to apply all staged "
                                "files now (one confirmation) so run_build/run_tests compile the "
                                "new code in this answer; otherwise they are applied when the "
                                "answer ends.")}};
            return verifyStagedResult(key, result);
        },
        false); // has side effects: results are not cached, and stale read results are invalidated afterwards

    m_agent->registerTool(
        QStringLiteral("create_file"),
        QStringLiteral(
            "Create a new UTF-8 text file inside the project. Arguments: "
            "{\"path\": \"<relative path>\", \"content\": \"<complete file content>\"}. "
            "The file must not exist yet; use apply_patch to modify existing files. "
            "The creation is staged: call commit_edits to create it on disk now, or it is "
            "created together with all other staged changes when the answer ends."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("path"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("content"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}}},
            {QStringLiteral("required"),
             QJsonArray{QStringLiteral("path"), QStringLiteral("content")}}},
        [this, root](const QJsonObject &args) {
            if (root.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}};
            const QString relative = args.value(QStringLiteral("path")).toString().trimmed();
            if (relative.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing path")}};

            QString absolute;
            QString key;
            if (!resolveInsideProject(root, relative, &absolute, &key))
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("path is outside the project")}};
            if (m_stagedDeletes.contains(key))
                return QJsonObject{{QStringLiteral("applied"), false},
                                   {QStringLiteral("error"),
                                    QStringLiteral("file is already staged for deletion")}};
            if (QFileInfo::exists(absolute) || m_stagedEdits.contains(key))
                return QJsonObject{
                    {QStringLiteral("applied"), false},
                    {QStringLiteral("error"),
                     QStringLiteral("file already exists; use apply_patch to modify it")}};

            const QString content = args.value(QStringLiteral("content")).toString();
            if (content.contains(QChar('\0')))
                return QJsonObject{{QStringLiteral("applied"), false},
                                   {QStringLiteral("error"), QStringLiteral("binary content")}};

            m_stagedEdits.insert(key, content);
            recordStagedFingerprint(key);
            QJsonObject result{
                {QStringLiteral("applied"), true},
                {QStringLiteral("staged"), true},
                {QStringLiteral("path"), key},
                {QStringLiteral("bytes_after"), content.toUtf8().size()},
                {QStringLiteral("note"),
                 QStringLiteral("The new file is staged. Call commit_edits to create it on disk "
                                "now, or it is created together with all other staged changes "
                                "when this answer ends.")}};
            return verifyStagedResult(key, result);
        },
        false);

    m_agent->registerTool(
        QStringLiteral("delete_file"),
        QStringLiteral(
            "Delete a file inside the project. Arguments: {\"path\": \"<relative path>\"}. "
            "The deletion is staged: call commit_edits to apply it now, or it is applied with "
            "all other staged changes when the answer ends. Use read_file first if unsure."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("path"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}}},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("path")}}},
        [this, root](const QJsonObject &args) {
            if (root.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}};
            const QString relative = args.value(QStringLiteral("path")).toString().trimmed();
            if (relative.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing path")}};

            QString absolute;
            QString key;
            if (!resolveInsideProject(root, relative, &absolute, &key))
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("path is outside the project")}};
            if (m_stagedDeletes.contains(key))
                return QJsonObject{{QStringLiteral("applied"), false},
                                   {QStringLiteral("error"),
                                    QStringLiteral("file is already staged for deletion")}};

            const bool existsOnDisk = QFileInfo::exists(absolute);
            const bool stagedBefore = m_stagedEdits.contains(key);
            if (!existsOnDisk && !stagedBefore)
                return QJsonObject{{QStringLiteral("applied"), false},
                                   {QStringLiteral("error"),
                                    QStringLiteral("file does not exist")}};

            if (!existsOnDisk && stagedBefore) {
                // A file created this turn but not yet on disk: cancelling the creation suffices
                m_stagedEdits.remove(key);
                m_stagedFingerprints.remove(key);
                return QJsonObject{
                    {QStringLiteral("applied"), true},
                    {QStringLiteral("staged"), true},
                    {QStringLiteral("path"), key},
                    {QStringLiteral("note"),
                     QStringLiteral("The file was created earlier in this answer and has not been "
                                    "written to disk; its creation was cancelled.")}};
            }

            m_stagedEdits.remove(key);
            m_stagedDeletes.insert(key);
            recordStagedFingerprint(key);
            return QJsonObject{
                {QStringLiteral("applied"), true},
                {QStringLiteral("staged"), true},
                {QStringLiteral("path"), key},
                {QStringLiteral("note"),
                 QStringLiteral("The deletion is staged. Call commit_edits to apply it now, or "
                                "it is applied together with all other staged changes when this "
                                "answer ends.")}};
        },
        false);

    // Commit within the same turn: let the model write staged changes to disk before the answer ends,
    // so run_build / run_tests compile the new code.
    // The user still confirms once; if they decline, the staging is kept and the usual batch
    // confirmation still runs when the answer ends.
    m_agent->registerAsyncTool(
        QStringLiteral("commit_edits"),
        QStringLiteral(
            "Apply all edits staged in this answer to disk now, after one user confirmation. "
            "Call it before run_build or run_tests so the command compiles the new code. "
            "Arguments: {\"reason\": \"<one short sentence shown to the user>\"}. "
            "Returns {\"applied\":true,\"files\":[...],\"added_lines\":n,\"removed_lines\":m} on "
            "success. If nothing is staged it fails; if the user declines, the staged edits stay "
            "staged and are applied when the answer ends. After a successful commit the staged "
            "area is empty, so later apply_patch calls stage a new batch."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("reason"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Short, user-facing reason for committing now.")}}}}},
            {QStringLiteral("required"), QJsonArray{}}},
        [this](const QJsonObject &args, AgentLoop::CancelToken token,
               std::function<void(const QJsonObject &)> done) {
            const auto fail = [&done](const QString &message) {
                done(QJsonObject{{QStringLiteral("applied"), false},
                                 {QStringLiteral("error"), message}});
            };
            if (m_stagedEdits.isEmpty() && m_stagedDeletes.isEmpty())
                return fail(QStringLiteral("no staged edits to commit"));
            if (m_commitDone)
                return fail(QStringLiteral("another commit is still awaiting confirmation"));

            const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
            if (root.isEmpty())
                return fail(QStringLiteral("no project open"));

            // As with the commit at the end of the answer, block unsaved editor content first
            if (m_dirtyChecker) {
                QStringList dirty;
                for (const QString &path : m_stagedEdits.keys()) {
                    if (m_dirtyChecker(QDir(root).absoluteFilePath(path)))
                        dirty.append(path);
                }
                for (const QString &path : m_stagedDeletes) {
                    if (m_dirtyChecker(QDir(root).absoluteFilePath(path)))
                        dirty.append(path);
                }
                if (!dirty.isEmpty()) {
                    dirty.sort();
                    return fail(QStringLiteral(
                                    "these files have unsaved editor changes; ask the user to "
                                    "save or discard them first, or call discard_staged_edits "
                                    "and re-read the files: ")
                                + dirty.join(QStringLiteral(", ")));
                }
            }

            QString summary;
            m_pendingCommitEdits = stagedProposals(&summary);
            m_commitDone = std::move(done);
            token.onCancel([this]() {
                m_commitDone = nullptr;
                m_pendingCommitEdits.clear();
            });
            emit commitApprovalRequested(m_pendingCommitEdits, summary,
                                         argString(args, "reason"));
        });

    // This turn's staging lives in memory only. When the staging baseline no longer matches disk or
    // the editor (e.g. another program changed the same file, or the patch went the wrong way), the
    // model needs a clear exit to discard it instead of getting stuck in repeated commit failures.
    // Discarding writes nothing to disk and leaves already committed files alone.
    m_agent->registerTool(
        QStringLiteral("discard_staged_edits"),
        QStringLiteral(
            "Discard all edits staged in this answer without writing anything to disk. Use it "
            "when the staged content is stale or inconsistent with the disk (for example after "
            "another command modified the file), or when the patch direction is wrong and you "
            "want to restart from the on-disk version. Arguments: {} (no arguments). Returns "
            "{\"discarded\":[paths],\"staged_edits\":n,\"staged_deletes\":m}. Files already "
            "committed to disk are not affected; re-read them with read_file before staging "
            "new changes."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), QJsonObject{}},
            {QStringLiteral("required"), QJsonArray{}}},
        [this](const QJsonObject &) {
            if (m_commitDone)
                return QJsonObject{
                    {QStringLiteral("discarded"), QJsonArray{}},
                    {QStringLiteral("error"),
                     QStringLiteral("a commit is still awaiting confirmation; wait for it to "
                                    "finish before discarding staged edits")}};
            if (m_stagedEdits.isEmpty() && m_stagedDeletes.isEmpty())
                return QJsonObject{
                    {QStringLiteral("discarded"), QJsonArray{}},
                    {QStringLiteral("staged_edits"), 0},
                    {QStringLiteral("staged_deletes"), 0},
                    {QStringLiteral("note"), QStringLiteral("There were no staged edits.")}};

            QStringList paths = m_stagedEdits.keys();
            paths.append(m_stagedDeletes.values());
            paths.sort();

            const int stagedEdits = m_stagedEdits.size();
            const int stagedDeletes = m_stagedDeletes.size();
            m_stagedEdits.clear();
            m_stagedDeletes.clear();
            m_stagedFingerprints.clear();

            // A clean tab returns to the disk content, so read_file immediately sees the real version
            if (m_editorReloader) {
                const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
                if (!root.isEmpty()) {
                    for (const QString &path : paths)
                        m_editorReloader(QDir(root).absoluteFilePath(path));
                }
            }
            invalidateToolCache();

            return QJsonObject{
                {QStringLiteral("discarded"), QJsonArray::fromStringList(paths)},
                {QStringLiteral("staged_edits"), stagedEdits},
                {QStringLiteral("staged_deletes"), stagedDeletes},
                {QStringLiteral("note"),
                 QStringLiteral("The staged edits were discarded and nothing was written to "
                                "disk. Re-read files with read_file before staging new changes.")}};
        },
        false);
}

// Hand this turn's staged patches to the UI: one confirmation, one snapshot; the UI rolls back on failure.
void PatchApplier::commitStagedEdits()
{
    if (m_stagedEdits.isEmpty() && m_stagedDeletes.isEmpty())
        return;

    // Check for dirty editors before committing: keeping the staging beats overwriting unsaved edits.
    if (m_dirtyChecker) {
        QStringList dirty;
        const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
        for (const QString &path : m_stagedEdits.keys()) {
            if (m_dirtyChecker(QDir(root).absoluteFilePath(path)))
                dirty.append(path);
        }
        for (const QString &path : m_stagedDeletes) {
            if (m_dirtyChecker(QDir(root).absoluteFilePath(path)))
                dirty.append(path);
        }
        if (!dirty.isEmpty()) {
            dirty.sort();
            emit notice(tr("The following files have unsaved changes in the editor and were not committed:"
                           " %1. Save or discard the changes and retry.")
                            .arg(dirty.join(QStringLiteral(", "))));
            return;
        }
    }

    const QVector<EditProposal> edits = stagedProposals(nullptr);
    m_stagedEdits.clear();
    m_stagedDeletes.clear();
    m_stagedFingerprints.clear();
    if (!edits.isEmpty())
        emit editsProposed(edits);
}

// Summarize staged changes into proposals. Staged content is computed by a local patch (stagedPatch=true),
// so committing is not subject to the "whole-file rewrite only for small files" limit.
QVector<EditProposal> PatchApplier::stagedProposals(QString *summary) const
{
    const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
    QVector<EditProposal> edits;
    QStringList lines;
    edits.reserve(m_stagedEdits.size() + m_stagedDeletes.size());

    const auto diskLines = [&root](const QString &path) {
        if (root.isEmpty())
            return -1;
        QFile file(QDir(root).absoluteFilePath(path));
        if (!file.open(QIODevice::ReadOnly))
            return -1;
        const QByteArray data = file.readAll();
        if (data.contains('\0'))
            return -1;
        return editContentLines(QString::fromUtf8(data));
    };

    QStringList paths = m_stagedEdits.keys();
    paths.sort();
    for (const QString &path : paths) {
        EditProposal proposal;
        proposal.path = path;
        proposal.content = m_stagedEdits.value(path);
        proposal.stagedPatch = true;
        edits.append(proposal);

        if (summary) {
            const int newLines = editContentLines(proposal.content);
            const int oldLines = diskLines(path);
            lines.append(oldLines >= 0
                             ? tr("%1 (%2 → %3 lines)").arg(path).arg(oldLines).arg(newLines)
                             : tr("%1 (new, %2 lines)").arg(path).arg(newLines));
        }
    }

    QStringList deleted = m_stagedDeletes.values();
    deleted.sort();
    for (const QString &path : deleted) {
        EditProposal proposal;
        proposal.path = path;
        proposal.deleted = true;
        proposal.stagedPatch = true;
        edits.append(proposal);

        if (summary) {
            const int oldLines = diskLines(path);
            lines.append(tr("%1 (deleted, %2 lines)").arg(path).arg(qMax(0, oldLines)));
        }
    }

    if (summary)
        *summary = lines.join(QLatin1Char('\n'));
    return edits;
}

QString PatchApplier::stagedAbsolutePath(const QString &path) const
{
    const QFileInfo info(path);
    if (info.isAbsolute())
        return info.absoluteFilePath();
    return QDir(QFileInfo(m_projectRoot).absoluteFilePath()).absoluteFilePath(path);
}

PatchApplier::FileFingerprint PatchApplier::fingerprintFile(const QString &absolutePath)
{
    FileFingerprint fingerprint;
    const QFileInfo info(absolutePath);
    if (!info.exists() || !info.isFile())
        return fingerprint;

    fingerprint.exists = true;
    fingerprint.size = info.size();
    fingerprint.mtimeMs = info.lastModified().toMSecsSinceEpoch();

    QFile file(absolutePath);
    if (file.open(QIODevice::ReadOnly)) {
        QCryptographicHash hash(QCryptographicHash::Sha1);
        if (hash.addData(&file))
            fingerprint.digest = hash.result();
    }
    return fingerprint;
}

void PatchApplier::recordStagedFingerprint(const QString &path)
{
    // When one answer patches the same file several times, the baseline stays the on-disk version from
    // the first staging; it is not overwritten here, or an on-disk change in between would be masked.
    if (!m_stagedFingerprints.contains(path))
        m_stagedFingerprints.insert(path, fingerprintFile(stagedAbsolutePath(path)));
}

QStringList PatchApplier::discardChangedStagedFiles()
{
    QStringList invalidated;
    for (auto it = m_stagedFingerprints.begin(); it != m_stagedFingerprints.end();) {
        const QString path = it.key();
        // Also clear fingerprints that are no longer staged
        if (!m_stagedEdits.contains(path) && !m_stagedDeletes.contains(path)) {
            it = m_stagedFingerprints.erase(it);
            continue;
        }
        if (fingerprintFile(stagedAbsolutePath(path)) == it.value()) {
            ++it;
            continue;
        }
        invalidated.append(path);
        m_stagedEdits.remove(path);
        m_stagedDeletes.remove(path);
        it = m_stagedFingerprints.erase(it);
    }
    invalidated.sort();
    if (invalidated.isEmpty())
        return invalidated;

    for (const QString &path : invalidated)
        m_externalWrites.insert(path);
    invalidateToolCache();
    // Sync clean tabs to the disk content the command changed, so read_file stops returning the old buffer
    if (m_editorReloader) {
        const QString root = QFileInfo(m_projectRoot).absoluteFilePath();
        for (const QString &path : invalidated)
            m_editorReloader(QDir(root).absoluteFilePath(path));
    }
    return invalidated;
}

void PatchApplier::resolveCommit(bool applied, const QString &error, int addedLines,
                                 int removedLines)
{
    auto done = std::move(m_commitDone);
    m_commitDone = nullptr;
    if (!done)
        return; // request already cancelled or the confirmation expired

    if (!applied) {
        // Declined or the write failed: keep the staging, the batch confirmation still runs when the answer ends
        const QString message = error.trimmed().isEmpty()
                                    ? QStringLiteral("user declined to apply staged edits")
                                    : error;
        m_pendingCommitEdits.clear();
        done(QJsonObject{{QStringLiteral("applied"), false},
                         {QStringLiteral("error"), message},
                         {QStringLiteral("staged"), true}});
        return;
    }

    QStringList files;
    files.reserve(m_pendingCommitEdits.size());
    for (const EditProposal &proposal : m_pendingCommitEdits)
        files.append(proposal.path);
    m_pendingCommitEdits.clear();

    // Already on disk: clear the staging and invalidate the tool cache so later read_file calls see it
    m_stagedEdits.clear();
    m_stagedDeletes.clear();
    m_stagedFingerprints.clear();
    // The in-memory index is still the snapshot from the start of this request and these files have not
    // been reindexed: record them, so search_text rescans them and index tools report index_stale.
    for (const QString &path : files)
        m_committedFiles.insert(path);
    invalidateToolCache();

    done(QJsonObject{
        {QStringLiteral("applied"), true},
        {QStringLiteral("files"), QJsonArray::fromStringList(files)},
        {QStringLiteral("added_lines"), addedLines},
        {QStringLiteral("removed_lines"), removedLines},
        {QStringLiteral("note"),
         QStringLiteral("The changes are now on disk. run_build / run_tests will compile the "
                        "new code; later apply_patch calls stage a new batch.")}});
}
