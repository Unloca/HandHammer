// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "ProjectTools.h"

#include "IndexBuilder.h"
#include "ToolArgs.h"
#include "ToolSupport.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <memory>

namespace {

// Ranges already read in this turn or session: when size/mtime are unchanged and the requested
// page is fully covered, return a short stub instead of resending the whole page, saving the
// context budget for genuinely new content.
bool readRangeCovered(const QVector<QPair<int, int>> &ranges, int first, int last)
{
    if (first > last)
        return true;
    int cursor = first;
    bool progressed = true;
    while (cursor <= last && progressed) {
        progressed = false;
        for (const QPair<int, int> &range : ranges) {
            if (range.first <= cursor && range.second >= cursor) {
                cursor = range.second + 1;
                progressed = true;
                break;
            }
        }
    }
    return cursor > last;
}

// ranges argument: accepts [[first,last], ...], also [{start,end}, ...] / [{first,last}, ...].
// Invalid items are skipped rather than rejecting the whole call, so one bad range does not fail the read.
QVector<QPair<int, int>> parseLineRanges(const QJsonValue &value, bool *isArray)
{
    QVector<QPair<int, int>> ranges;
    *isArray = value.isArray();
    if (!value.isArray())
        return ranges;
    for (const QJsonValue &item : value.toArray()) {
        int first = 0;
        int last = 0;
        if (item.isArray()) {
            const QJsonArray pair = item.toArray();
            if (pair.size() < 2)
                continue;
            first = pair.at(0).toInt();
            last = pair.at(1).toInt();
        } else if (item.isObject()) {
            const QJsonObject object = item.toObject();
            first = object.value(QStringLiteral("start"))
                        .toInt(object.value(QStringLiteral("first")).toInt());
            last = object.value(QStringLiteral("end"))
                       .toInt(object.value(QStringLiteral("last")).toInt());
        } else {
            continue;
        }
        if (first < 1 || last < 1)
            continue;
        if (last < first)
            std::swap(first, last);
        ranges.append(qMakePair(first, last));
        if (ranges.size() >= 100)
            break;
    }
    return ranges;
}

// Sort and merge overlapping/adjacent ranges: adjacent pages from many small reads become one
// segment, cutting calls and duplicate bytes.
QVector<QPair<int, int>> mergeLineRanges(QVector<QPair<int, int>> ranges)
{
    std::sort(ranges.begin(), ranges.end(),
              [](const QPair<int, int> &a, const QPair<int, int> &b) {
                  return a.first < b.first;
              });
    QVector<QPair<int, int>> merged;
    for (const QPair<int, int> &range : ranges) {
        if (!merged.isEmpty() && range.first <= merged.last().second + 1)
            merged.last().second = qMax(merged.last().second, range.second);
        else
            merged.append(range);
    }
    return merged;
}

// Subtract covered ranges from the requested ones, leaving only uncovered fragments (clamped to
// 1..totalLines).
// Models often shift the same range by a few lines and read again ([3040,3200] -> [3060,3210]);
// a per-line full-coverage check then fails and the whole page is resent, so fill only the gaps.
// covered must be sorted and merged (readCoverage guarantees that on write).
QVector<QPair<int, int>> subtractCoveredRanges(const QVector<QPair<int, int>> &wanted,
                                               const QVector<QPair<int, int>> &covered,
                                               int totalLines)
{
    QVector<QPair<int, int>> gaps;
    for (const QPair<int, int> &range : wanted) {
        const int first = qMax(1, range.first);
        const int last = qMin(range.second, totalLines);
        if (first > last)
            continue;
        int cursor = first;
        for (const QPair<int, int> &known : covered) {
            if (known.second < cursor)
                continue;
            if (known.first > last)
                break;
            if (known.first > cursor)
                gaps.append(qMakePair(cursor, qMin(known.first - 1, last)));
            cursor = qMax(cursor, known.second + 1);
            if (cursor > last)
                break;
        }
        if (cursor <= last)
            gaps.append(qMakePair(cursor, last));
    }
    return gaps;
}

// High-confidence regex signals: only auto-switch to regex when there is clear alternation,
// wildcard, or common escape, to avoid treating common literal code like foo() or operator-> as regex.
bool looksLikeRegexPattern(const QString &pattern)
{
    bool escaped = false;
    bool prevUnescapedDot = false;
    for (int i = 0; i < pattern.size(); ++i) {
        const QChar ch = pattern.at(i);
        if (escaped) {
            if (ch == QLatin1Char('b') || ch == QLatin1Char('d')
                || ch == QLatin1Char('s') || ch == QLatin1Char('w'))
                return true;
            escaped = false;
            prevUnescapedDot = false;
            continue;
        }
        if (ch == QLatin1Char('\\')) {
            escaped = true;
            prevUnescapedDot = false;
            continue;
        }
        if ((ch == QLatin1Char('*') || ch == QLatin1Char('+')) && prevUnescapedDot)
            return true;
        if (ch == QLatin1Char('|') && i > 0 && i + 1 < pattern.size())
            return true;
        prevUnescapedDot = ch == QLatin1Char('.');
    }
    return false;
}

} // namespace

ProjectTools::ProjectTools(Context context)
    : m_context(std::move(context))
{
}

void ProjectTools::registerTools(ToolRegistry &registry) const
{
    static const QHash<QString, QString> kEmptyEdits;
    static const QSet<QString> kEmptySet;

    const QString root = m_context.root;
    const QString activeFile = m_context.activeFile;
    const std::function<QString()> activeFileText = m_context.activeFileText;
    const CodeIndexSnapshotPtr index = m_context.index;
    const QHash<QString, QString> *stagedEdits =
        m_context.stagedEdits ? m_context.stagedEdits : &kEmptyEdits;
    const QSet<QString> *stagedDeletes =
        m_context.stagedDeletes ? m_context.stagedDeletes : &kEmptySet;
    const QSet<QString> *committedFiles =
        m_context.committedFiles ? m_context.committedFiles : &kEmptySet;
    const std::function<bool(const QString &)> dirtyChecker = m_context.dirtyChecker;

    // Without injected shared state, fall back to one per turn: tools stay unit-testable, but
    // coverage is not kept across replies.
    auto localCoverage = std::make_shared<QHash<QString, ReadCoverage>>();
    auto localStats = std::make_shared<ReadStats>();
    auto localDropped = std::make_shared<QHash<QString, DroppedCoverage>>();
    QHash<QString, ReadCoverage> *readCoverage =
        m_context.readCoverage ? m_context.readCoverage : localCoverage.get();
    ReadStats *readStats = m_context.readStats ? m_context.readStats : localStats.get();
    QHash<QString, DroppedCoverage> *droppedCoverage =
        m_context.droppedCoverage ? m_context.droppedCoverage : localDropped.get();
    const std::function<int()> currentRound = m_context.currentRound;

    registry.addTool(
        QStringLiteral("read_file"),
        QStringLiteral("Read a UTF-8 text file inside the project. Arguments: "
                       "{\"path\": \"<path relative to the project root>\", "
                       "\"offset\": <1-based first line, optional>, "
                       "\"limit\": <soft minimum page size in lines, optional, default 400, "
                       "max 2000>, "
                       "\"ranges\": <optional [[first,last], ...] list of line ranges>}. "
                       "Prefer one larger window or a ranges list over several small overlapping "
                       "slices; adjacent/overlapping ranges are merged server-side. When ranges is "
                       "given, offset/limit are ignored and the result carries a segments array "
                       "(one object with start_line/end_line/content per merged range); otherwise "
                       "the result carries content with start_line/end_line/total_lines. "
                       "A source field reports editor/staged/disk; when the file has unapplied "
                       "staged changes or unsaved editor content, the returned text already "
                       "includes them and pending is true. "
                       "limit is a soft lower bound: the server may return a larger page to avoid "
                       "many tiny round trips (at least 400 lines for files up to 256 KiB, and at "
                       "least 100 lines for larger files such as logs), while the byte budget may "
                       "still cut it earlier. "
                       "When truncated is true, truncated_by says why: limit (line/page cap) or "
                       "bytes (page budget). Paged reads return next_offset and remaining_lines; "
                       "truncated range segments return next_start_line for their unreturned part. "
                       "Call again with offset=next_offset (or a ranges entry starting at "
                       "next_start_line) to read the rest. When exactly one line is bigger "
                       "than the byte budget, the page returns that line's prefix plus "
                       "next_line_byte_offset and remaining_line_bytes; pass the same offset "
                       "with line_byte_offset=next_line_byte_offset to continue inside that "
                       "line. "
                       "Re-reading a page already read unchanged in this conversation may return "
                       "a short stub; if the requested ranges mostly overlap lines you already "
                       "read, only the missing lines are returned. Pass force=true with a reason "
                       "to get the full text again."),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                    {QStringLiteral("properties"),
                     QJsonObject{
                         {QStringLiteral("path"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                         {QStringLiteral("offset"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                      {QStringLiteral("description"),
                                       QStringLiteral("1-based first line to read")}}},
                         {QStringLiteral("limit"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                      {QStringLiteral("description"),
                                       QStringLiteral("soft minimum page size in lines; pages are "
                                                      "at least 400 lines for files up to 256 KiB "
                                                      "and at least 100 lines for larger files, "
                                                      "unless the byte budget ends them earlier, "
                                                      "max 2000")}}},
                         {QStringLiteral("ranges"),
                          QJsonObject{
                              {QStringLiteral("type"), QStringLiteral("array")},
                              {QStringLiteral("description"),
                               QStringLiteral("optional list of [first_line, last_line] pairs; "
                                              "use instead of offset/limit when you need several "
                                              "disjoint windows. Overlapping or adjacent ranges "
                                              "are merged")},
                              {QStringLiteral("items"),
                               QJsonObject{
                                   {QStringLiteral("type"), QStringLiteral("array")},
                                   {QStringLiteral("items"),
                                    QJsonObject{
                                        {QStringLiteral("type"), QStringLiteral("integer")}}},
                                   {QStringLiteral("minItems"), 2},
                                   {QStringLiteral("maxItems"), 2}}}}},
                         {QStringLiteral("force"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                      {QStringLiteral("description"),
                                       QStringLiteral("set true to return the text again even if "
                                                      "this page was already read unchanged; "
                                                      "reason is required in that case")}}},
                         {QStringLiteral("reason"),
                          QJsonObject{
                              {QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("why the text is needed again; required when "
                                              "force=true")}}}}},
                    {QStringLiteral("required"), QJsonArray{QStringLiteral("path")}}},
        [root, activeFile, activeFileText, stagedEdits, stagedDeletes, dirtyChecker,
         readCoverage, readStats, droppedCoverage, currentRound, localCoverage, localStats](
            const QJsonObject &args) {
            if (root.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}};
            const QString relativeArg = args.value(QStringLiteral("path")).toString().trimmed();
            if (relativeArg.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing path")}};

            QString absolute;
            QString relative;
            if (!resolveInsideProject(root, relativeArg, &absolute, &relative))
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("path is outside the project")}};

            if (stagedDeletes->contains(relative))
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("file is staged for deletion and will be removed "
                                                   "when the user confirms")},
                                   {QStringLiteral("path"), relative}};

            // Content source priority: unsaved editor content > staged edits > disk
            QString source = QStringLiteral("disk");
            QByteArray data;
            bool pending = false;
            if (!activeFile.isEmpty() && relative == activeFile && activeFileText
                && (!dirtyChecker || dirtyChecker(absolute))) {
                data = activeFileText().toUtf8();
                source = QStringLiteral("editor");
                pending = true;
            } else if (stagedEdits->contains(relative)) {
                data = stagedEdits->value(relative).toUtf8();
                source = QStringLiteral("staged");
                pending = true;
            }

            QFile file;
            QBuffer buffer;
            QIODevice *input = nullptr;
            if (source == QLatin1String("disk")) {
                file.setFileName(absolute);
                if (!file.open(QIODevice::ReadOnly))
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("cannot open file")}};
                if (file.peek(256 * 1024).contains('\0'))
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("binary file")}};
                input = &file;
            } else {
                if (data.contains('\0'))
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("binary file")}};
                buffer.setData(data);
                buffer.open(QIODevice::ReadOnly);
                input = &buffer;
            }

            int offset = intArgument(args, QStringLiteral("offset"), 1);
            if (offset < 1)
                offset = 1;
            // Continuation cursor for an overlong line: used together with offset, meaning
            // 「从该行的第 N 个字节继续」.
            qint64 lineByteOffset =
                qMax<qint64>(0, intArgument(args, QStringLiteral("line_byte_offset"), 0));
            const QFileInfo diskInfo(absolute);
            const qint64 diskSize = diskInfo.size();
            int limit = intArgument(args, QStringLiteral("limit"), 400);
            if (limit <= 0)
                limit = 400;
            limit = qMin(limit, 2000);
            // limit is a soft floor, not an exact page size: models often pass limit=50 and crawl
            // page by page, paying a full round trip every time. Small files get 400-line pages;
            // large files (logs, exports) keep the 100-line floor, otherwise limit=200 returning
            // 400 lines would double every result, and long sessions resend those results
            // repeatedly. The byte budget is always a hard cap.
            constexpr int kMinPageLines = 400;
            constexpr int kLargeFileMinPageLines = 100;
            constexpr qint64 kLargeFileBytes = 256 * 1024;
            const int minPageLines =
                diskSize > kLargeFileBytes ? kLargeFileMinPageLines : kMinPageLines;
            const int pageLines = qMin(qMax(limit, minPageLines), 2000);

            bool rangesIsArray = false;
            QVector<QPair<int, int>> requestedRanges =
                parseLineRanges(args.value(QStringLiteral("ranges")), &rangesIsArray);
            if (args.contains(QStringLiteral("ranges")) && rangesIsArray
                && requestedRanges.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("ranges must contain at least one valid "
                                                   "[first, last] line pair")},
                                   {QStringLiteral("path"), relative}};
            bool rangesMode = !requestedRanges.isEmpty();
            if (rangesMode)
                requestedRanges = mergeLineRanges(requestedRanges);

            // Reading pages already read from an unchanged file in the same session: return a short
            // stub so the page does not take up context again.
            // force=true fetches the body anyway but needs a reason (external edits change
            // mtime/size and invalidate the cache automatically).
            const bool force = args.value(QStringLiteral("force")).toBool();
            const QString forceReason = args.value(QStringLiteral("reason")).toString().trimmed();
            if (force && forceReason.isEmpty())
                return QJsonObject{
                    {QStringLiteral("error"),
                     QStringLiteral("force=true requires a non-empty reason: explain why the "
                                    "already-read text is needed again")},
                    {QStringLiteral("path"), relative}};
            const qint64 diskModified = diskInfo.lastModified().toMSecsSinceEpoch();
            // Aging-dropped coverage holds only while the file identity is unchanged; a change voids it.
            QVector<QPair<int, int>> droppedRanges;
            if (droppedCoverage && source == QLatin1String("disk") && !pending) {
                auto dropped = droppedCoverage->find(relative);
                if (dropped != droppedCoverage->end()) {
                    if (dropped->size == diskSize && dropped->lastModified == diskModified)
                        droppedRanges = dropped->ranges;
                    else
                        droppedCoverage->erase(dropped);
                }
            }
            const auto lineWasDropped = [&droppedRanges](int line) {
                for (const QPair<int, int> &range : droppedRanges) {
                    if (line >= range.first && line <= range.second)
                        return true;
                }
                return false;
            };
            bool previouslyCovered = false;
            bool partialRead = false;
            QJsonArray partialAlreadyRead;
            int lastNeeded = 0;
            if (source == QLatin1String("disk") && !pending) {
                const auto known = readCoverage->constFind(relative);
                if (known != readCoverage->constEnd() && known->size == diskSize
                    && known->lastModified == diskModified && known->totalLines > 0) {
                    // Normalized ranges for this request: ranges mode uses the list, offset/limit becomes one span.
                    QVector<QPair<int, int>> wanted;
                    if (rangesMode) {
                        wanted = requestedRanges;
                    } else if (offset <= known->totalLines) {
                        lastNeeded =
                            int(qMin<qint64>(qint64(offset) + pageLines - 1, known->totalLines));
                        wanted.append(qMakePair(offset, lastNeeded));
                    }
                    previouslyCovered = !wanted.isEmpty();
                    for (const QPair<int, int> &range : wanted) {
                        if (range.first > known->totalLines
                            || !readRangeCovered(
                                known->ranges, range.first,
                                int(qMin<qint64>(range.second, known->totalLines)))) {
                            previouslyCovered = false;
                            break;
                        }
                    }
                    if (previouslyCovered && !force) {
                        QJsonArray readRanges;
                        for (const QPair<int, int> &range : known->ranges)
                            readRanges.append(QJsonArray{range.first, range.second});
                        QJsonObject stub{
                            {QStringLiteral("path"), relative},
                            {QStringLiteral("total_lines"), known->totalLines},
                            {QStringLiteral("truncated"), false},
                            {QStringLiteral("source"), source},
                            {QStringLiteral("pending"), false},
                            {QStringLiteral("unchanged"), true},
                            {QStringLiteral("already_read"), readRanges},
                            {QStringLiteral("note"),
                             QStringLiteral("this page is unchanged since an earlier read in "
                                            "this conversation; reuse that result. Pass force=true "
                                            "with a reason if you need the text again.")}};
                        if (rangesMode) {
                            QJsonArray wantedJson;
                            for (const QPair<int, int> &range : requestedRanges)
                                wantedJson.append(QJsonArray{range.first, range.second});
                            stub.insert(QStringLiteral("ranges"), wantedJson);
                        } else {
                            stub.insert(QStringLiteral("start_line"), offset);
                            stub.insert(QStringLiteral("end_line"), lastNeeded);
                        }
                        return stub;
                    }
                    // Partial overlap: when the request already covers >= 80% of the range, fill in
                    // only the gaps instead of resending the page.
                    // Models re-reading the same window shifted by a few lines is exactly what this
                    // turns from duplicate body text into a few hundred bytes.
                    if (!force && !wanted.isEmpty()) {
                        const QVector<QPair<int, int>> gaps =
                            mergeLineRanges(subtractCoveredRanges(wanted, known->ranges,
                                                                  known->totalLines));
                        qint64 wantedLines = 0;
                        for (const QPair<int, int> &range : wanted) {
                            wantedLines += qMax<qint64>(
                                0, qMin<qint64>(range.second, known->totalLines) - range.first
                                       + 1);
                        }
                        qint64 gapLines = 0;
                        for (const QPair<int, int> &gap : gaps)
                            gapLines += gap.second - gap.first + 1;
                        if (gapLines > 0 && gapLines * 5 <= wantedLines) {
                            partialRead = true;
                            for (const QPair<int, int> &knownRange : known->ranges) {
                                for (const QPair<int, int> &range : wanted) {
                                    if (knownRange.second >= range.first
                                        && knownRange.first <= range.second) {
                                        partialAlreadyRead.append(
                                            QJsonArray{knownRange.first, knownRange.second});
                                        break;
                                    }
                                }
                            }
                            requestedRanges = gaps;
                            rangesMode = true;
                        }
                    }
                }
            }

            // A single page stays below AgentLoop's 64 KiB tool-result limit; otherwise the whole
            // result would be wrapped into prefix JSON, next_offset would be lost, and paging would stop.
            constexpr int kMaxPageBytes = 48 * 1024;
            QByteArray content;
            int totalLines = 0;
            int startLine = 0;
            int endLine = 0;
            bool truncated = false;
            bool pageLimited = false; // truncated by the page line cap
            bool byteLimited = false; // truncated by the page byte budget
            bool longLineTruncated = false; // one line exceeded the cap, only its prefix was returned
            qint64 longLineNextOffset = 0; // byte position for the next continuation within that line
            qint64 longLineRemaining = 0; // bytes of that line not returned yet
            qint64 producedBytes = 0;
            qint64 refetchLineBytes = 0; // the part of it that falls on 「老化丢弃」 lines

            struct Segment
            {
                int startLine = 0;
                int endLine = 0;
                QByteArray content;
                bool truncated = false;
                int nextStartLine = 0; // first line not returned in this segment, for exact continuation
            };
            QVector<Segment> segments;

            if (rangesMode) {
                segments.resize(requestedRanges.size());
                // Segments share one page budget, split evenly so an early long segment cannot eat
                // it all and leave the later ones empty, which would force another read.
                const int quota =
                    qMax(1, kMaxPageBytes / qMax(1, int(segments.size())));
                for (int i = 0; i < segments.size(); ++i) {
                    segments[i].startLine = requestedRanges[i].first;
                    segments[i].endLine = requestedRanges[i].first - 1;
                }
                int rangeIndex = 0;
                while (!input->atEnd()) {
                    const QByteArray line = input->readLine();
                    ++totalLines;
                    while (rangeIndex < requestedRanges.size()
                           && requestedRanges[rangeIndex].second < totalLines)
                        ++rangeIndex;
                    if (rangeIndex >= requestedRanges.size())
                        continue;
                    const QPair<int, int> &range = requestedRanges[rangeIndex];
                    if (totalLines < range.first)
                        continue;
                    Segment &segment = segments[rangeIndex];
                    if (segment.truncated)
                        continue;
                    if (segment.content.size() + line.size() > quota) {
                        segment.truncated = true;
                        segment.nextStartLine = totalLines;
                        truncated = true;
                        byteLimited = true;
                        continue;
                    }
                    segment.content.append(line);
                    segment.endLine = totalLines;
                    producedBytes += line.size();
                    if (lineWasDropped(totalLines))
                        refetchLineBytes += line.size();
                }
                // Out of range or budget exhausted: still report the requested range with empty
                // content, so the model does not think its arguments were lost.
                for (int i = 0; i < segments.size(); ++i) {
                    Segment &segment = segments[i];
                    if (segment.truncated) {
                        // Truncated by the budget: report the last line actually returned and give
                        // the continuation start; end_line must not be set to the requested end
                        // (the model would assume the body is already in hand).
                        if (segment.nextStartLine <= 0)
                            segment.nextStartLine = segment.startLine;
                        continue;
                    }
                    if (segment.endLine < segment.startLine) {
                        segment.endLine =
                            int(qMin<qint64>(requestedRanges[i].second, totalLines));
                        if (segment.endLine < segment.startLine)
                            segment.endLine = segment.startLine;
                    }
                }
            } else {
                bool pageFull = false; // page full; remaining lines are only counted, so content has no gaps
                while (!input->atEnd()) {
                    const QByteArray line = input->readLine();
                    ++totalLines;
                    if (pageFull || totalLines < offset)
                        continue;
                    if (endLine > 0 && endLine - offset + 1 >= pageLines) {
                        pageFull = true;
                        truncated = true;
                        pageLimited = true;
                        continue;
                    }
                    if (content.size() + line.size() > kMaxPageBytes) {
                        if (content.isEmpty()) {
                            // One line alone exceeds the cap: return its prefix and give a
                            // line_byte_offset continuation cursor, so the model does not keep
                            // requesting the same page and still miss the following bytes.
                            const qint64 available = qMax<qint64>(0, line.size() - lineByteOffset);
                            QByteArray cut = line.mid(int(lineByteOffset), kMaxPageBytes);
                            while (!cut.isEmpty()
                                   && (static_cast<uchar>(cut.back()) & 0xC0) == 0x80)
                                cut.chop(1);
                            content.append(cut);
                            startLine = totalLines;
                            endLine = totalLines;
                            if (cut.size() < available) {
                                longLineTruncated = true;
                                longLineNextOffset = lineByteOffset + cut.size();
                                longLineRemaining = available - cut.size();
                            }
                            if (lineWasDropped(totalLines))
                                refetchLineBytes += cut.size();
                        }
                        pageFull = true;
                        truncated = true;
                        byteLimited = true;
                        continue;
                    }
                    if (startLine == 0)
                        startLine = totalLines;
                    content.append(line);
                    endLine = totalLines;
                    if (lineWasDropped(totalLines))
                        refetchLineBytes += line.size();
                }
                producedBytes = content.size();
            }

            QStringList notes;
            if (totalLines == 0)
                notes.append(QStringLiteral("file is empty"));
            else if (!rangesMode && offset > totalLines)
                notes.append(QStringLiteral("offset is beyond the end of the file "
                                            "(total_lines=%1)")
                                 .arg(totalLines));
            if (longLineTruncated)
                notes.append(QStringLiteral("a line exceeds the %1-byte page limit; only its "
                                            "prefix is returned. %2 bytes of that line remain: "
                                            "pass the same offset together with "
                                            "line_byte_offset=%3 to read the next part (the file "
                                            "cannot be split mid-line on disk)")
                                 .arg(kMaxPageBytes)
                                 .arg(longLineRemaining)
                                 .arg(longLineNextOffset));
            if (rangesMode && truncated)
                notes.append(QStringLiteral("the ranges exceed the %1-byte page budget; truncated "
                                            "segments report next_start_line for the unreturned "
                                            "part")
                                 .arg(kMaxPageBytes));
            if (!rangesMode && truncated && !longLineTruncated)
                notes.append(QStringLiteral("page ended at line %1; %2 lines remain. Pass "
                                            "offset=%1 to continue, or request a larger limit / "
                                            "use ranges to read more in one call")
                                 .arg(endLine + 1)
                                 .arg(qMax(0, totalLines - endLine)));
            if (pending)
                notes.append(QStringLiteral("content includes unapplied changes; the file on disk "
                                            "may differ"));
            // Unsaved editor content is neither on disk nor in the staging area: apply_patch /
            // create_file reject this file outright. Say so up front, or the model ends in a
            // read-fine / patch-fails / retry loop.
            if (source == QLatin1String("editor"))
                notes.append(QStringLiteral("this content comes from the open editor and has "
                                            "unsaved changes; apply_patch and create_file are "
                                            "refused for this file until the user saves or "
                                            "discards them"));
            if (partialRead)
                notes.append(QStringLiteral("only the lines you had not read yet are returned; "
                                            "the overlapping lines were already read unchanged in "
                                            "this conversation, so they are omitted rather than "
                                            "repeated. Pass force=true with a reason if you truly "
                                            "need that text again"));

            // Record the line ranges returned in full; a truncated line cannot be counted as covered.
            if (source == QLatin1String("disk") && !pending) {
                ReadCoverage &coverage = (*readCoverage)[relative];
                if (coverage.size != diskSize || coverage.lastModified != diskModified) {
                    coverage = ReadCoverage{};
                    coverage.size = diskSize;
                    coverage.lastModified = diskModified;
                }
                coverage.totalLines = totalLines;
                if (rangesMode) {
                    for (const Segment &segment : segments) {
                        if (!segment.content.isEmpty() && segment.endLine >= segment.startLine)
                            coverage.ranges.append(
                                qMakePair(segment.startLine, segment.endLine));
                    }
                } else if (!longLineTruncated && startLine > 0 && endLine >= startLine) {
                    coverage.ranges.append(qMakePair(startLine, endLine));
                }
                if (!coverage.ranges.isEmpty()) {
                    std::sort(coverage.ranges.begin(), coverage.ranges.end());
                    QVector<QPair<int, int>> merged;
                    for (const QPair<int, int> &range : coverage.ranges) {
                        if (!merged.isEmpty() && range.first <= merged.last().second + 1)
                            merged.last().second = qMax(merged.last().second, range.second);
                        else
                            merged.append(range);
                    }
                    coverage.ranges = merged;
                }
            }

            // Read back after aging dropped the coverage: count refetch by the lines actually
            // returned, de-duplicated per reply round.
            // These bytes are still part of totalBytes but must not be judged as a duplicate read
            // of unaged content.
            if (refetchLineBytes > 0) {
                readStats->refetchBytes += refetchLineBytes;
                if (currentRound) {
                    const int round = currentRound();
                    if (round != readStats->lastRefetchRound) {
                        readStats->lastRefetchRound = round;
                        ++readStats->refetchRounds;
                    }
                } else {
                    ++readStats->refetchRounds;
                }
                if (droppedCoverage) {
                    QVector<QPair<int, int>> returned;
                    if (rangesMode) {
                        for (const Segment &segment : segments) {
                            if (!segment.content.isEmpty()
                                && segment.endLine >= segment.startLine)
                                returned.append(qMakePair(segment.startLine, segment.endLine));
                        }
                    } else if (!longLineTruncated && startLine > 0 && endLine >= startLine) {
                        returned.append(qMakePair(startLine, endLine));
                    }
                    auto dropped = droppedCoverage->find(relative);
                    if (dropped != droppedCoverage->end()) {
                        const QVector<QPair<int, int>> left =
                            subtractCoveredRanges(dropped->ranges, returned, totalLines);
                        if (left.isEmpty())
                            droppedCoverage->erase(dropped);
                        else
                            dropped->ranges = left;
                    }
                }
            }

            // reread_ratio counts only body text actually sent to the context: a default stub
            // produces no bytes, while force=true over covered ranges counts every byte as a
            // duplicate read.
            readStats->totalBytes += producedBytes;
            if (force) {
                readStats->forceReasons.append(forceReason);
                if (previouslyCovered)
                    readStats->rereadBytes += producedBytes;
            }

            QJsonObject result{{QStringLiteral("path"), relative},
                               {QStringLiteral("total_lines"), totalLines},
                               {QStringLiteral("truncated"), truncated},
                               {QStringLiteral("source"), source},
                               {QStringLiteral("pending"), pending}};
            if (truncated)
                result.insert(QStringLiteral("truncated_by"),
                              byteLimited ? QStringLiteral("bytes") : QStringLiteral("limit"));
            if (rangesMode) {
                QJsonArray segmentArray;
                for (const Segment &segment : segments) {
                    QJsonObject item{{QStringLiteral("start_line"), segment.startLine},
                                     {QStringLiteral("end_line"), segment.endLine},
                                     {QStringLiteral("content"),
                                      QString::fromUtf8(segment.content)},
                                     {QStringLiteral("truncated"), segment.truncated}};
                    if (segment.truncated && segment.nextStartLine > 0)
                        item.insert(QStringLiteral("next_start_line"), segment.nextStartLine);
                    segmentArray.append(item);
                }
                result.insert(QStringLiteral("segments"), segmentArray);
            } else {
                result.insert(QStringLiteral("content"), QString::fromUtf8(content));
                result.insert(QStringLiteral("start_line"), startLine);
                result.insert(QStringLiteral("end_line"), endLine);
                if (truncated) {
                    result.insert(QStringLiteral("next_offset"), endLine + 1);
                    result.insert(QStringLiteral("remaining_lines"),
                                  qMax(0, totalLines - endLine));
                }
                if (longLineTruncated) {
                    // Continuation inside an overlong line: offset stays, only the in-line byte cursor advances.
                    result.insert(QStringLiteral("next_offset"), startLine);
                    result.insert(QStringLiteral("next_line_byte_offset"),
                                  int(longLineNextOffset));
                    result.insert(QStringLiteral("remaining_line_bytes"),
                                  int(longLineRemaining));
                }
            }
            if (force)
                result.insert(QStringLiteral("force_reason"), forceReason);
            if (partialRead)
                result.insert(QStringLiteral("already_read"), partialAlreadyRead);
            if (!notes.isEmpty())
                result.insert(QStringLiteral("note"), notes.join(QLatin1Char(' ')));
            return result;
        },
        true); // read-only

    registry.addTool(
        QStringLiteral("list_files"),
        QStringLiteral("List files or immediate subdirectories inside the project. Arguments: "
                       "{\"directory\": \"<relative dir, optional>\", "
                       "\"pattern\": \"<glob, optional, default *>\", "
                       "\"kind\": \"<optional: files|dirs, default files>\"}. "
                       "Returns up to 200 relative paths; kind=dirs lists immediate "
                       "subdirectories under \"directories\"."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("directory"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("pattern"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("kind"),
                  QJsonObject{
                      {QStringLiteral("type"), QStringLiteral("string")},
                      {QStringLiteral("enum"),
                       QJsonArray{QStringLiteral("files"), QStringLiteral("dirs")}}}}}}},
        [root, stagedEdits, stagedDeletes](const QJsonObject &args) {
            if (root.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}};

            const QString pattern = normalizeGlob(
                args.value(QStringLiteral("pattern")).toString());
            const QString kind =
                args.value(QStringLiteral("kind")).toString().trimmed().toLower();
            const bool wantDirs = kind == QLatin1String("dirs")
                                  || kind == QLatin1String("directories");

            QDir dir(root);
            QString sub = args.value(QStringLiteral("directory")).toString().trimmed();
            // Models often pass "*"/"**" as directory to mean the root directory, not as pattern
            if (sub == QLatin1String("*") || sub == QLatin1String("**"))
                sub.clear();
            if (!sub.isEmpty() && sub != QLatin1String(".")) {
                const QFileInfo target(QDir(root).absoluteFilePath(sub));
                if (target.isFile()) {
                    return QJsonObject{
                        {QStringLiteral("error"),
                         QStringLiteral("path is a file, use read_file: ") + sub}};
                }
                dir = QDir(target.absoluteFilePath());
            }
            if (!dir.exists()) {
                return QJsonObject{
                    {QStringLiteral("error"),
                     QStringLiteral("directory not found: ")
                         + (sub.isEmpty() ? QStringLiteral(".") : sub)}};
            }

            // kind=dirs: list only the current level's subdirectories, for finding build/ style
            // directories; file mode stays recursive.
            if (wantDirs) {
                QJsonArray directories;
                bool truncated = false;
                const QFileInfoList entries = dir.entryInfoList(
                    QStringList{pattern}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
                for (const QFileInfo &entry : entries) {
                    if (directories.size() >= 200) {
                        truncated = true;
                        break;
                    }
                    directories.append(
                        QDir(root).relativeFilePath(entry.absoluteFilePath()));
                }
                return QJsonObject{{QStringLiteral("directories"), directories},
                                   {QStringLiteral("truncated"), truncated}};
            }

            const QString base = QDir(root).relativeFilePath(dir.absolutePath());
            const QString prefix = base == QLatin1String(".") ? QString()
                                                              : base + QLatin1Char('/');

            // Staged new files are not on disk yet, so merge them in; staged deletions are removed.
            QJsonArray files;
            QSet<QString> seen;
            bool truncated = false;
            for (auto it = stagedEdits->cbegin(); it != stagedEdits->cend(); ++it) {
                const QString &relative = it.key();
                if (stagedDeletes->contains(relative))
                    continue;
                if (!prefix.isEmpty() && !relative.startsWith(prefix))
                    continue;
                if (!QDir::match(pattern, QFileInfo(relative).fileName()))
                    continue;
                if (QFileInfo::exists(QDir(root).absoluteFilePath(relative)))
                    continue; // already on disk and covered by the directory scan, so skip it
                if (files.size() >= 200) {
                    truncated = true;
                    break;
                }
                files.append(relative);
                seen.insert(relative);
            }

            QDirIterator it(dir.absolutePath(), QStringList{pattern}, QDir::Files,
                            QDirIterator::Subdirectories);
            while (it.hasNext() && files.size() < 200) {
                const QString relative = QDir(root).relativeFilePath(it.next());
                if (stagedDeletes->contains(relative) || seen.contains(relative))
                    continue;
                files.append(relative);
            }
            const bool more = truncated || it.hasNext();
            QJsonObject result{{QStringLiteral("files"), files},
                               {QStringLiteral("truncated"), more},
                               {QStringLiteral("pending"), !stagedEdits->isEmpty()
                                                               || !stagedDeletes->isEmpty()}};
            if (more) {
                result.insert(QStringLiteral("note"),
                              QStringLiteral("listing stops at 200 entries; pass a narrower "
                                             "directory or a pattern to avoid a large listing"));
            }
            return result;
        },
        true); // read-only

    // Generic text search: a restricted grep, read-only and implemented in-process.
    // No shelling out to grep/find: avoids cross-platform argument differences, and never splices
    // model-supplied arguments into a command line.
    const QStringList textFilters = IndexBuilder::textFilters();
    registry.addTool(
        QStringLiteral("search_text"),
        QStringLiteral("Search text across project files (like grep). Arguments: "
                       "{\"pattern\": \"<text or regex>\", \"path\": \"<relative dir or file, "
                       "optional>\", \"glob\": \"<file name glob, optional>\", \"regex\": "
                       "<optional bool, treat pattern as a regular expression; set true for "
                       "alternation like foo|bar>, \"case_sensitive\": "
                       "<optional bool>, \"whole_word\": <optional bool>, \"context_lines\": "
                       "<optional 0-10, lines before and after each hit>, \"limit\": <optional, "
                       "default 100, max 200>, \"offset\": <optional, skip this many matches>}. "
                       "Literal searches containing regex metacharacters that find nothing are "
                       "retried once as regex and marked regex_inferred. "
                       "Returns matching file, line number, line text and "
                       "optional context lines. When truncated is true, truncated_by says why and "
                       "next_offset is the offset to pass to continue reading matches. Uses the "
                       "code index file list when available, "
                       "otherwise scans text files under the project root."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("pattern"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("path"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("glob"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("case_sensitive"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")}}},
                 {QStringLiteral("whole_word"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")}}},
                 {QStringLiteral("regex"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                              {QStringLiteral("description"),
                               QStringLiteral("Set true when pattern uses regular expression "
                                              "syntax such as foo|bar alternation, .*, or \\b "
                                              "word boundaries.")}}},
                 {QStringLiteral("context_lines"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                 {QStringLiteral("limit"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                 {QStringLiteral("offset"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}}}},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("pattern")}}},
        [root, index, textFilters, stagedEdits, stagedDeletes, committedFiles](const QJsonObject &args) {
            if (root.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}};

            const QString pattern = args.value(QStringLiteral("pattern")).toString().trimmed();
            if (pattern.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("missing pattern")}};

            // Subdirectory/single-file scoping: after canonicalization it must still be inside the project root
            const QString sub = args.value(QStringLiteral("path")).toString().trimmed();
            QString searchRoot = root;
            if (!sub.isEmpty() && sub != QLatin1String(".")) {
                searchRoot = QFileInfo(QDir(root).absoluteFilePath(sub)).canonicalFilePath();
                if (searchRoot.isEmpty())
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("path not found")},
                                       {QStringLiteral("path"), sub}};
                if (searchRoot != root && !searchRoot.startsWith(root + QLatin1Char('/')))
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("path is outside the project")}};
            }

            const QFileInfo searchInfo(searchRoot);
            const QString relativeBase = QDir(root).relativeFilePath(searchRoot);
            const bool singleFile = searchInfo.isFile();
            const QString dirPrefix =
                (!singleFile && relativeBase != QLatin1String("."))
                    ? relativeBase + QLatin1Char('/')
                    : QString();
            // An explicitly given directory may fall in the default skip set (build*/out*/hidden
            // dirs) that the index never contains, so 「count 0」 does not mean no match. Record it
            // and explain in the reply.
            bool skippedScope = false;
            {
                const QStringList parts = relativeBase.split(QLatin1Char('/'));
                for (int i = 0; i < parts.size(); ++i) {
                    if (singleFile && i == parts.size() - 1)
                        break; // the file name itself plays no part in the directory skip decision
                    const QString &part = parts.at(i);
                    if (part.isEmpty() || part == QLatin1String(".")
                        || part == QLatin1String(".."))
                        continue; // the project root "." must not count as a hidden directory
                    if (IndexBuilder::isSkippedDir(part)) {
                        skippedScope = true;
                        break;
                    }
                }
            }

            const QString glob = normalizeGlob(args.value(QStringLiteral("glob")).toString());

            // The tool runs synchronously on the UI thread, so bound the scan to avoid freezing the
            // UI on large projects.
            // When a directory normally excluded from the index is named explicitly, the user means
            // it, so relax the cap.
            const bool searchExplicitScope = skippedScope && !singleFile;
            const int maxSearchFiles = searchExplicitScope ? 4000 : 2000;
            QStringList files;
            bool filesTruncated = false;
            // Directory names of an explicit scope do not take part in the skip decision (e.g.
            // path=build); only hidden dirs/node_modules below it are skipped, otherwise the scanner
            // would prune the whole explicit scope again.
            const int explicitScopeParts =
                searchExplicitScope ? relativeBase.split(QLatin1Char('/')).size() : 0;
            // Directory scan fallback: text types (or the explicit glob) only, skipping hidden/output dirs.
            const auto scanDirFiles = [&](const QStringList &nameFilters) {
                QDirIterator it(searchRoot, nameFilters, QDir::Files,
                                QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    const QString relative = QDir(root).relativeFilePath(it.next());
                    if (stagedDeletes->contains(relative))
                        continue;
                    const QStringList parts = relative.split(QLatin1Char('/'));
                    bool skipped = false;
                    for (int i = explicitScopeParts; i + 1 < parts.size(); ++i) {
                        const QString &part = parts.at(i);
                        if (IndexBuilder::isSkippedDir(part)
                            || part == QLatin1String("node_modules")) {
                            skipped = true;
                            break;
                        }
                    }
                    if (skipped)
                        continue;
                    files.append(relative);
                    if (files.size() >= maxSearchFiles) {
                        filesTruncated = true;
                        break;
                    }
                }
            };
            if (index && !index->files.isEmpty() && !searchExplicitScope) {
                for (const QString &file : index->files) {
                    if (stagedDeletes->contains(file))
                        continue; // staged for deletion, must not be found
                    if (singleFile ? file != relativeBase
                                   : (!dirPrefix.isEmpty() && !file.startsWith(dirPrefix)))
                        continue;
                    if (!QDir::match(glob, QFileInfo(file).fileName()))
                        continue;
                    files.append(file);
                    if (files.size() >= maxSearchFiles) {
                        filesTruncated = true;
                        break;
                    }
                }
                // An explicit glob suffix may be missing from the text index (e.g. .kicad_pcb /
                // .csv / .log).
                // When the index finds nothing, fall back to scanning the directory, avoiding
                // 「文件存在却 files_scanned=0」.
                if (!singleFile && files.isEmpty() && glob != QLatin1String("*"))
                    scanDirFiles(QStringList{glob});
            } else if (singleFile) {
                if (!stagedDeletes->contains(relativeBase))
                    files.append(relativeBase);
            } else {
                QStringList nameFilters =
                    glob == QLatin1String("*") ? textFilters : QStringList{glob};
                // When an explicitly searched directory is excluded from the index, scan log/output
                // text too: those suffixes are not in the code index, yet under build*/out* they are
                // exactly what needs grepping.
                if (searchExplicitScope && glob == QLatin1String("*")) {
                    nameFilters << QStringLiteral("*.log") << QStringLiteral("*.out")
                                << QStringLiteral("*.err") << QStringLiteral("*.trace");
                }
                scanDirFiles(nameFilters);
            }

            // Single-file search is not bound by the index file list: the index skips build*/out*
            // and similar dirs, but an explicitly named file must still be searched, otherwise
            // path=build/CMakeCache.txt silently returns count 0 / files_scanned 0, looking like
            // 「文件里没有这个串」.
            if (singleFile && !files.contains(relativeBase)
                && !stagedDeletes->contains(relativeBase)
                && QFileInfo(QDir(root).absoluteFilePath(relativeBase)).isFile()) {
                files.append(relativeBase);
            }

            // Staged new files are in neither the index nor on disk, so add them to the search list separately
            for (auto it = stagedEdits->cbegin(); it != stagedEdits->cend(); ++it) {
                const QString &relative = it.key();
                if (stagedDeletes->contains(relative) || files.contains(relative))
                    continue;
                if (singleFile ? relative != relativeBase
                               : (!dirPrefix.isEmpty() && !relative.startsWith(dirPrefix)))
                    continue;
                if (!QDir::match(glob, QFileInfo(relative).fileName()))
                    continue;
                if (QFileInfo::exists(QDir(root).absoluteFilePath(relative)))
                    continue; // on disk already, it is in the file list
                files.append(relative);
            }

            // Files committed this turn (commit_edits) whose in-memory index has not been rebuilt:
            // they are already on disk, but index->files is a snapshot from request start, so
            // leaving them out silently misses matches.
            for (const QString &relative : *committedFiles) {
                if (stagedDeletes->contains(relative) || files.contains(relative))
                    continue;
                if (singleFile ? relative != relativeBase
                               : (!dirPrefix.isEmpty() && !relative.startsWith(dirPrefix)))
                    continue;
                if (!QDir::match(glob, QFileInfo(relative).fileName()))
                    continue;
                if (!QFileInfo::exists(QDir(root).absoluteFilePath(relative)))
                    continue;
                files.append(relative);
            }

            SearchOptions options;
            options.caseSensitive = argBool(args, "case_sensitive");
            options.wholeWord = argBool(args, "whole_word");
            options.regex = argBool(args, "regex");
            options.contextLines = qBound(0, argInt(args, "context_lines", 0), 10);
            const auto regexPattern = [&]() {
                return QRegularExpression(
                    pattern, options.caseSensitive ? QRegularExpression::NoPatternOption
                                                   : QRegularExpression::CaseInsensitiveOption);
            };
            // An invalid regex gets an immediate error, so the model does not retry over empty results
            if (options.regex) {
                const QRegularExpression probe = regexPattern();
                if (!probe.isValid())
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("invalid regular expression: ")
                                            + probe.errorString()},
                                       {QStringLiteral("pattern"), pattern}};
            }
            const int limit = qBound(1, argInt(args, "limit", 100), 200);
            const int offset = qBound(0, argInt(args, "offset", 0), 1000);
            // Hits advance with offset; fetch one extra to tell whether more remain; the cap keeps
            // offset from being abused.
            options.limit = qMin(2000, offset + limit + 1); // one extra to detect remaining hits

            QVector<SearchHit> hits = IndexBuilder::searchText(
                root, files, pattern, options, nullptr, stagedEdits);
            bool regexInferred = false;
            bool regexRetriedEmpty = false;
            // Models occasionally pass regexes like foo|bar as literal text and forget regex:
            // on a literal zero-hit search with high-confidence regex signals, retry once as regex
            // automatically to save a whole model round trip.
            if (!options.regex && hits.isEmpty() && !files.isEmpty()
                && looksLikeRegexPattern(pattern)) {
                const QRegularExpression probe = regexPattern();
                if (probe.isValid()) {
                    SearchOptions regexOptions = options;
                    regexOptions.regex = true;
                    const QVector<SearchHit> regexHits = IndexBuilder::searchText(
                        root, files, pattern, regexOptions, nullptr, stagedEdits);
                    if (!regexHits.isEmpty()) {
                        hits = regexHits;
                        options.regex = true;
                        regexInferred = true;
                    } else {
                        regexRetriedEmpty = true;
                    }
                }
            }

            constexpr int kMaxSearchPayloadBytes = 40 * 1024;
            QJsonArray matches;
            qint64 payloadBytes = 0;
            bool byteLimited = false;
            for (int i = offset; i < hits.size() && matches.size() < limit; ++i) {
                const QJsonObject item = referenceJson(hits.at(i));
                const int itemBytes =
                    int(QJsonDocument(item).toJson(QJsonDocument::Compact).size());
                // A single over-budget hit is still let through, otherwise offset could never advance.
                if (!matches.isEmpty() && payloadBytes + itemBytes > kMaxSearchPayloadBytes) {
                    byteLimited = true;
                    break;
                }
                matches.append(item);
                payloadBytes += itemBytes;
            }
            const bool truncated = hits.size() > offset + matches.size();
            const int nextOffset = offset + matches.size();

            QJsonObject result{{QStringLiteral("pattern"), pattern},
                               {QStringLiteral("matches"), matches},
                               {QStringLiteral("count"), matches.size()},
                               {QStringLiteral("offset"), offset},
                               {QStringLiteral("truncated"), truncated},
                               {QStringLiteral("files_scanned"), files.size()},
                               {QStringLiteral("files_truncated"), filesTruncated},
                               {QStringLiteral("pending"), !stagedEdits->isEmpty()
                                                               || !stagedDeletes->isEmpty()}};
            if (regexInferred) {
                result.insert(QStringLiteral("regex"), true);
                result.insert(QStringLiteral("regex_inferred"), true);
                result.insert(QStringLiteral("note"),
                              QStringLiteral("literal search had no matches; retried with "
                                             "regex=true because the pattern contains regex "
                                             "metacharacters"));
            }
            if (truncated) {
                result.insert(QStringLiteral("truncated_by"),
                              byteLimited ? QStringLiteral("bytes") : QStringLiteral("limit"));
                result.insert(QStringLiteral("next_offset"), nextOffset);
            }
            // With no hits, give an actionable hint so the model does not retry blindly or fall back
            // to a shell.
            // Note: the hint is needed for path (subdirectory/single file) as well, otherwise a
            // range-limited zero result leaves the model guessing and retrying with a different path.
            if (matches.isEmpty()) {
                QStringList hints;
                // Models sometimes put a path into pattern: judging within the current scope is more accurate
                const QFileInfo maybePath(QDir(searchRoot).absoluteFilePath(pattern));
                if (maybePath.exists())
                    hints << QStringLiteral("pattern looks like a path; pass it via \"path\" "
                                            "and put the text to find in \"pattern\"");
                // With regex=false, metacharacters match literally: present but zero hits usually means regex
                if (!options.regex) {
                    static const QString kRegexMeta =
                        QStringLiteral(".^$|()[]{}*+?\\");
                    bool hasMeta = false;
                    for (const QChar ch : pattern) {
                        if (kRegexMeta.contains(ch)) {
                            hasMeta = true;
                            break;
                        }
                    }
                    if (hasMeta) {
                        if (regexRetriedEmpty) {
                            hints << QStringLiteral("pattern contains regex metacharacters but "
                                                    "\"regex\" is false; a literal search and an "
                                                    "automatic regex retry both matched nothing, "
                                                    "so check the pattern or search scope");
                        } else {
                            hints << QStringLiteral("pattern contains regex metacharacters but "
                                                    "\"regex\" is false, so it was matched "
                                                    "literally; set \"regex\": true to treat it as a "
                                                    "regular expression, or remove/escape the "
                                                    "metacharacters for a literal search");
                        }
                    }
                }
                // The explicit glob matched no files: likely a suffix missing from the index, or a bad path.
                if (files.isEmpty()) {
                    if (glob != QLatin1String("*"))
                        hints << QStringLiteral("glob \"%1\" matched no searchable files; the "
                                                "suffix may not be in the text index. Pass an "
                                                "explicit file via \"path\", or inspect the "
                                                "directory with list_files")
                                     .arg(glob);
                    else
                        hints << QStringLiteral("no searchable text files were found under the "
                                                "requested path; check the path with list_files");
                }
                if (!hints.isEmpty())
                    result.insert(QStringLiteral("hint"), hints.join(QLatin1Char(' ')));
            }
            // When truncating, say how to continue; page through rather than re-searching with other keywords.
            if (truncated) {
                const QString truncationHint =
                    QStringLiteral("showing matches %1..%2 of more available; pass offset=%3 to "
                                   "continue, or narrow with path/glob/context_lines")
                        .arg(offset)
                        .arg(nextOffset)
                        .arg(nextOffset);
                const QString existing = result.value(QStringLiteral("note")).toString();
                result.insert(QStringLiteral("note"),
                              existing.isEmpty()
                                  ? truncationHint
                                  : existing + QLatin1Char(' ') + truncationHint);
            }
            // When the search scope itself is excluded from the index, 0 hits is a scoping matter
            // rather than a content one; explicit paths are now scanned directly instead of only
            // covering the index file list.
            if (skippedScope) {
                const QString existing = result.value(QStringLiteral("note")).toString();
                const QString scopeNote =
                    QStringLiteral("the requested path is normally excluded from the code index "
                                   "(build*/out*/hidden); it was scanned directly, so matches "
                                   "cover the explicit path rather than the index");
                result.insert(QStringLiteral("note"),
                              existing.isEmpty() ? scopeNote
                                                 : scopeNote + QLatin1Char(' ') + existing);
            }
            if (filesTruncated) {
                const QString existing = result.value(QStringLiteral("note")).toString();
                const QString truncNote =
                    QStringLiteral("search stopped after %1 files under the requested path; "
                                   "narrow it with path/glob for complete results")
                        .arg(maxSearchFiles);
                result.insert(QStringLiteral("note"),
                              existing.isEmpty() ? truncNote
                                                 : existing + QLatin1Char(' ') + truncNote);
            }
            return result;
        },
        true); // read-only
}

