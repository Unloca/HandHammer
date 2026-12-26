// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AgentLoop.h"

#include "EditProposal.h"
#include "RunStore.h"
#include "TlsPolicy.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUuid>
#include <QVector>

#include <QFutureWatcher>
#include <QPointer>
#include <QtConcurrent/QtConcurrentMap>

#include <memory>

// Structured logging goes through the handhammer.agent category, toggleable via QT_LOGGING_RULES
Q_LOGGING_CATEGORY(lcAgent, "handhammer.agent")

namespace {

// Per-round response body cap: responses during the tool-calling phase are usually small;
// long thinking of reasoning models counts toward the bytes too, and 32 MiB covers normal
// long answers, above which the data is treated as bad and retried.
constexpr int kMaxResponseBytes = 32 * 1024 * 1024; // 32 MiB

// Per-tool_call argument cap: arguments arrive as unbounded fragments, so there is no
// natural boundary. Normal arguments are far smaller; exceeding this means the model is
// looping out of control inside the arguments, which a retry will not fix.
constexpr int kMaxToolCallArgumentsBytes = 1 * 1024 * 1024; // 1 MiB

// Budget added when the user picks 「继续」: rounds get at least 16 (half of that again for
// large budgets), tokens get a base allowance (800k, roughly 12 rounds of 65k context), so
// the limit is not hit again right after the dialog closes.
constexpr int kBudgetMinExtraRounds = 16;
constexpr qint64 kBudgetExtraPromptTokens = 800000;
// Recommended number of extensions: only used to show 「已超过推荐次数」 in the UI, no longer
// a hard wrap-up condition. Whether to continue is always the user's call; cost control
// belongs to the task-level budget and the user.
constexpr int kMaxBudgetExtensions = 3;

// Size limits for plan / todo: tool results must stay small and snapshots readable, so the
// excess is truncated.
constexpr int kMaxPlanItems = 40;
constexpr int kMaxTodoItems = 60;
constexpr int kMaxTaskItemChars = 300;

// Total duration cap of one response: each tool round resets its own timer, so this adds an
// overall gate, matching TRAE CLI's absolute limit (30 minutes) so one response cannot drag on.
// Only active time counts: it pauses while waiting for user confirmation (certificate/budget)
// and resumes from the remaining allowance afterwards.
constexpr int kTotalTimeoutMs = 30 * 60 * 1000;

// Wall-clock gate: even if active time keeps being paused (e.g. a budget dialog left open
// overnight), the wall-clock time of one response cannot grow forever; past it, no new
// investigation starts and the response wraps up.
constexpr qint64 kMaxWallTimeMs = 6 * 60 * 60 * 1000;

// Idle limit between SSE fragments. Reasoning models emit nothing during prefill, which
// m_timeout (first byte) covers; once streaming starts, 90 seconds without any fragment
// means the connection is stuck, so retry instead of waiting for the whole round to time out.
constexpr int kStreamIdleTimeoutMs = 90 * 1000;

// Per-tool result cap: beyond it only the JSON prefix goes to the model, explicitly marked as truncated
constexpr int kMaxToolResultBytes = 64 * 1024; // 64 KiB

// The combined budget of all role=tool messages is derived from the model window (see
// contextBudgetTokens) instead of a fixed 128 KiB: window sizes differ per model, so a fixed
// value still overflows on small windows and over-trims on large ones.

// Transient failure retries: at most 2, with 500ms / 1000ms backoff
constexpr int kMaxRetries = 2;
constexpr int kRetryBaseDelayMs = 500;

// Context overflow recovery: the real server window can be much smaller than configured, and
// one trim may not be enough, so allow a few trim-and-retry rounds; stop immediately when
// there is nothing left to trim, to avoid spinning.
constexpr int kMaxOverflowRecoveries = 3;

// Combined cap on tool result caching within one response: the cache only saves repeated
// lookups and should not take much memory
constexpr int kMaxToolCacheBytes = 512 * 1024; // 512 KiB

// Parallel batch size for read-only tools: a round rarely has more than 4 independent
// queries, and limiting concurrency keeps the thread pool from queueing up
constexpr int kMaxParallelReadOnlyTools = 4;

// Parallel batch size for async tools (B3): how many "parallelizable" async tools may start
// in one round. Async tools have side effects (running commands etc.) and are heavier than
// read-only queries, so the limit matches the read-only batch and does not flood the machine.
constexpr int kMaxParallelAsyncTools = 4;

// How many consecutive rounds of fully cached tool calls count as going in circles: nudge the
// model to converge first, so precious rounds are not spent on repeated lookups (measured:
// the same file read 20+ times in one response).
constexpr int kRedundantRoundLimit = 3;

// Job and result for running read-only tools in parallel. Tool closures capture only
// read-only copies such as the root dir / index snapshot, so running them on a worker thread
// is safe; cache reads and writes still happen on the UI thread.
struct ReadOnlyJob
{
    std::function<QJsonObject()> run;
};

struct ReadOnlyOutcome
{
    QJsonObject result;
    qint64 elapsedMs = -1;
};

// Run one read-only tool on a worker thread and record its own duration.
// A plain function rather than a lambda: Qt 5's QtConcurrent::mapped needs a deducible result_type.
ReadOnlyOutcome runReadOnlyJob(const ReadOnlyJob &job)
{
    QElapsedTimer timer;
    timer.start();
    ReadOnlyOutcome outcome;
    outcome.result = job.run();
    outcome.elapsedMs = timer.elapsed();
    return outcome;
}

// Paths affected by a write: prefer the path in the tool result, then the one in the args.
// An empty result means the scope is unknown (e.g. running a command) and the cache must be
// cleared entirely.
QString changedPathOf(const QJsonObject &args, const QJsonObject &result)
{
    QString path = result.value(QStringLiteral("path")).toString().trimmed();
    if (path.isEmpty())
        path = args.value(QStringLiteral("path")).toString().trimmed();
    if (path.isEmpty())
        return QString();
    return QDir::fromNativeSeparators(QDir::cleanPath(path));
}

// Degenerate output detection: the model occasionally falls into a repetition loop such as
// 「调用。调用。调用。」 and emits a dozen KB at once. The test is the zlib compression ratio of a
// window of text: normal Chinese/code is usually above 25%, degenerate text close to 0%.
constexpr int kDegenerateWindowChars = 4000;
constexpr int kDegenerateCheckStep = 2000;
constexpr int kDegenerateRatioPercent = 8;

// Semantic key of an identical call: tool name + normalized arguments. run_command's
// purpose/risk_hint are only notes for the user, and rephrasing them does not change the
// command itself, so they must not let the same command slip past deduplication.
QString repeatKeyFor(const QString &toolName, const QJsonObject &args)
{
    QJsonObject semantic = args;
    if (toolName == QLatin1String("run_command")) {
        semantic.remove(QStringLiteral("purpose"));
        semantic.remove(QStringLiteral("risk_hint"));
    }
    return toolName + QLatin1Char('\n')
        + QString::fromUtf8(QJsonDocument(semantic).toJson(QJsonDocument::Compact));
}

// Semantic target key: ignores parameters that only affect display granularity/paging,
// used to detect "repeatedly querying the same place".
// read_file needs separate overlap checks per line range; only git_diff and search_text here.
QString semanticTargetKey(const QString &toolName, const QJsonObject &args)
{
    const auto cleanPath = [](const QString &raw) {
        const QString path = raw.trimmed();
        if (path.isEmpty())
            return QStringLiteral(".");
        return QDir::fromNativeSeparators(QDir::cleanPath(path));
    };
    if (toolName == QLatin1String("git_diff")) {
        return QStringLiteral("git_diff\n")
            + cleanPath(args.value(QStringLiteral("path")).toString())
            + (args.value(QStringLiteral("staged")).toBool() ? QStringLiteral("\nstaged")
                                                             : QStringLiteral("\nworktree"));
    }
    if (toolName == QLatin1String("search_text")) {
        return QStringLiteral("search_text\n")
            + args.value(QStringLiteral("pattern")).toString() + QLatin1Char('\n')
            + cleanPath(args.value(QStringLiteral("path")).toString()) + QLatin1Char('\n')
            + args.value(QStringLiteral("glob")).toString() + QLatin1Char('\n')
            + (args.value(QStringLiteral("regex")).toBool() ? QLatin1Char('1') : QLatin1Char('0'))
            + (args.value(QStringLiteral("case_sensitive")).toBool() ? QLatin1Char('1')
                                                                     : QLatin1Char('0'))
            + (args.value(QStringLiteral("whole_word")).toBool() ? QLatin1Char('1')
                                                                 : QLatin1Char('0'));
    }
    return QString();
}

QVector<QPair<int, int>> mergeReadRanges(QVector<QPair<int, int>> ranges)
{
    std::sort(ranges.begin(), ranges.end(),
              [](const QPair<int, int> &left, const QPair<int, int> &right) {
                  return left.first < right.first;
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

// Line ranges covered by this read_file request (approximating the tool's actual page size):
// used to detect semantic duplicates and overlapping reads.
QVector<QPair<int, int>> requestedReadRanges(const QJsonObject &args)
{
    QVector<QPair<int, int>> ranges;
    const QJsonValue value = args.value(QStringLiteral("ranges"));
    if (value.isArray()) {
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
            if (last < first) {
                const int temp = first;
                first = last;
                last = temp;
            }
            ranges.append(qMakePair(first, last));
            if (ranges.size() >= 100)
                break;
        }
    }
    if (ranges.isEmpty()) {
        int offset = args.value(QStringLiteral("offset")).toInt(1);
        if (offset < 1)
            offset = 1;
        int limit = args.value(QStringLiteral("limit")).toInt(400);
        if (limit <= 0)
            limit = 400;
        limit = qMin(limit, 2000);
        const int span = qMax(limit, 400); // the tool raises the page for small files to at least 400 lines
        ranges.append(qMakePair(offset, offset + span - 1));
    }
    return mergeReadRanges(std::move(ranges));
}

// Only read-only results may be reused for an identical call: writes or commands with unknown
// side effects are executed for real even with identical arguments, otherwise the changes that
// should have happened would be swallowed.
bool repeatableTool(const QString &name, const QJsonObject &result)
{
    static const QSet<QString> readOnlyTools{
        QStringLiteral("callees_of"),       QStringLiteral("callers_of"),
        QStringLiteral("diagnostics"),      QStringLiteral("file_outline"),
        QStringLiteral("find_definition"),  QStringLiteral("find_references"),
        QStringLiteral("git_diff"),         QStringLiteral("git_status"),
        QStringLiteral("index_summary"),    QStringLiteral("list_files"),
        QStringLiteral("read_current_file"), QStringLiteral("read_file"),
        QStringLiteral("read_selection"),   QStringLiteral("search_symbol"),
        QStringLiteral("search_text"),      QStringLiteral("symbol_context"),
        QStringLiteral("system_info")};
    if (readOnlyTools.contains(name))
        return true;
    // Command tools are marked read_only by the execution layer (git diff/status etc. in the allow list).
    return name.startsWith(QLatin1String("run_"))
        && result.value(QStringLiteral("read_only")).toBool();
}

// These tools write session-level state while returning results (read coverage / statistics),
// so they must run serially: calling them concurrently on QtConcurrent worker threads would
// mutate the same QHash at once and corrupt the heap.
bool statefulReadTool(const QString &name)
{
    return name == QLatin1String("read_file")
        || name == QLatin1String("read_current_file")
        || name == QLatin1String("read_selection");
}

QString errorMessage(const QJsonValue &value)
{
    if (value.isObject())
        return value.toObject().value(QStringLiteral("message")).toString();
    if (value.isString())
        return value.toString();
    return QString();
}

// Tool argument summary: prefer the field most meaningful to the user, falling back to compact JSON.
QString summarizeToolArgs(const QJsonObject &args)
{
    static const char *const keys[] = {"path", "command", "name", "text", "query", "pattern",
                                       "file"};
    for (const char *key : keys) {
        QString value = args.value(QLatin1String(key)).toString().simplified();
        if (value.isEmpty())
            continue;
        if (value.size() > 160)
            value = value.left(160) + QStringLiteral("…");
        return value;
    }
    if (args.isEmpty())
        return QString();
    QString json = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    if (json.size() > 160)
        json = json.left(160) + QStringLiteral("…");
    return json;
}

// Users may ask in Chinese or other languages, and the model sometimes translates argument
// keys or camel-cases/uppercases tool names. Normalize once against the registered argument
// schema so naming-style differences do not make the call fail outright.
QString canonicalArgumentKey(const QString &key, const QJsonObject &properties)
{
    if (properties.contains(key))
        return key;

    for (const QString &candidate : properties.keys()) {
        if (candidate.compare(key, Qt::CaseInsensitive) == 0)
            return candidate;
    }

    static const QHash<QString, QStringList> aliases = {
        {QStringLiteral("name"),
         {QStringLiteral("symbol"), QStringLiteral("function"), QStringLiteral("func"),
          QStringLiteral("identifier"), QStringLiteral("符号"), QStringLiteral("函数"),
          QStringLiteral("名称")}},
        {QStringLiteral("query"),
         {QStringLiteral("text"), QStringLiteral("keyword"), QStringLiteral("keywords"),
          QStringLiteral("q"), QStringLiteral("关键词"), QStringLiteral("查询")}},
        {QStringLiteral("path"),
         {QStringLiteral("file"), QStringLiteral("filename"), QStringLiteral("filepath"),
          QStringLiteral("file_path"), QStringLiteral("文件"), QStringLiteral("路径")}},
        {QStringLiteral("limit"),
         {QStringLiteral("max"), QStringLiteral("count"), QStringLiteral("size"),
          QStringLiteral("数量")}},
    };
    for (auto it = aliases.constBegin(); it != aliases.constEnd(); ++it) {
        if (!properties.contains(it.key()))
            continue;
        for (const QString &alias : it.value()) {
            if (alias.compare(key, Qt::CaseInsensitive) == 0)
                return it.key();
        }
    }
    return QString();
}

// Strip the English/Chinese quotes wrapping an argument value, leaving the inside as is
QString stripWrappingQuotes(const QString &text)
{
    if (text.size() < 2)
        return text;
    const QChar first = text.front();
    const QChar last = text.back();
    const bool wrapped = (first == QLatin1Char('"') && last == QLatin1Char('"'))
        || (first == QLatin1Char('\'') && last == QLatin1Char('\''))
        || (first == QChar(0x201C) && last == QChar(0x201D))
        || (first == QChar(0x300C) && last == QChar(0x300D))
        || (first == QChar(0x2018) && last == QChar(0x2019));
    return wrapped ? text.mid(1, text.size() - 2).trimmed() : text;
}

QJsonObject normalizeArguments(const QJsonObject &args, const QJsonObject &properties)
{
    QJsonObject normalized;
    for (auto it = args.constBegin(); it != args.constEnd(); ++it) {
        QString key = canonicalArgumentKey(it.key(), properties);
        if (key.isEmpty())
            key = it.key(); // unknown keys are kept as is, so the tool reports the error itself
        QJsonValue value = it.value();
        if (value.isString())
            value = stripWrappingQuotes(value.toString().trimmed());
        normalized.insert(key, value);
    }
    return normalized;
}

// Tool name normalization: case, hyphens, camel to snake case, then match ignoring underscores
QString normalizeToolName(const QString &name, const QStringList &knownNames)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return QString();

    // Common aliases: models trained on other IDE/CLI data write tools as exec_command,
    // shell, grep etc. Only a few deterministic mappings, and the target must really be registered.
    static const QHash<QString, QString> aliases{
        {QStringLiteral("exec_command"), QStringLiteral("run_command")},
        {QStringLiteral("execute_command"), QStringLiteral("run_command")},
        {QStringLiteral("run_shell"), QStringLiteral("run_command")},
        {QStringLiteral("shell"), QStringLiteral("run_command")},
        {QStringLiteral("bash"), QStringLiteral("run_command")},
        {QStringLiteral("read"), QStringLiteral("read_file")},
        {QStringLiteral("grep"), QStringLiteral("search_text")},
        {QStringLiteral("glob"), QStringLiteral("list_files")},
    };
    const auto alias = aliases.constFind(trimmed.toLower());
    if (alias != aliases.constEnd() && knownNames.contains(alias.value()))
        return alias.value();

    for (const QString &candidate : knownNames) {
        if (candidate.compare(trimmed, Qt::CaseInsensitive) == 0)
            return candidate;
    }

    QString snake;
    snake.reserve(trimmed.size() + 4);
    for (int i = 0; i < trimmed.size(); ++i) {
        const QChar ch = trimmed.at(i);
        if (ch == QLatin1Char('-') || ch == QLatin1Char(' ')) {
            snake.append(QLatin1Char('_'));
        } else if (ch.isUpper()) {
            if (i > 0 && (trimmed.at(i - 1).isLower() || trimmed.at(i - 1).isDigit()))
                snake.append(QLatin1Char('_'));
            snake.append(ch.toLower());
        } else {
            snake.append(ch);
        }
    }
    for (const QString &candidate : knownNames) {
        if (candidate.compare(snake, Qt::CaseInsensitive) == 0)
            return candidate;
    }

    const QString compact = QString(trimmed).remove(QLatin1Char('_')).toLower();
    for (const QString &candidate : knownNames) {
        if (QString(candidate).remove(QLatin1Char('_')).toLower() == compact)
            return candidate;
    }
    return QString();
}

QByteArray compactJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// Argument/result excerpt caps in the session trace: enough for review, without bloating the session file
constexpr int kMaxTraceArgsChars = 300;
constexpr int kMaxTraceExcerptChars = 300;

QString boundedCompactJson(const QJsonObject &object, int limit)
{
    const QString json = QString::fromUtf8(compactJson(object));
    return json.size() <= limit ? json : json.left(limit) + QStringLiteral("…");
}

// Command result excerpt: keep the exit code plus the head and tail of the output. A JSON
// prefix alone drops the verdict lines at the end of ctest/build output (e.g. No tests were
// found), and keeping both ends is better for later review.
QString commandResultExcerpt(const QJsonObject &result, int limit)
{
    QJsonObject excerpt{
        {QStringLiteral("exit_code"), result.value(QStringLiteral("exit_code"))},
        {QStringLiteral("timed_out"), result.value(QStringLiteral("timed_out"))}};
    const QString output =
        (result.value(QStringLiteral("stdout")).toString() + QLatin1Char('\n')
         + result.value(QStringLiteral("stderr")).toString())
            .trimmed();
    if (!output.isEmpty()) {
        const int head = limit * 2 / 3;
        const int tail = qMax(0, limit - head);
        excerpt.insert(QStringLiteral("output"),
                       output.size() <= limit
                           ? output
                           : output.left(head) + QStringLiteral(" … ") + output.right(tail));
    }
    if (result.contains(QStringLiteral("note")))
        excerpt.insert(QStringLiteral("note"), result.value(QStringLiteral("note")));
    return QString::fromUtf8(compactJson(excerpt));
}

// Empty-result heuristic: tools signal "query succeeded but found nothing" via count/matches/
// hits/symbols etc. Such results must keep some raw text, otherwise a later review cannot tell
// whether the tool broke, the arguments were wrong, or there really was no match.
bool looksEmptyResult(const QJsonObject &result)
{
    for (const char *key : {"count", "total", "returned"}) {
        const QJsonValue value = result.value(QLatin1String(key));
        if (value.isDouble() && value.toInt() == 0)
            return true;
    }
    for (const char *key : {"matches", "hits", "symbols", "results", "files", "entries",
                            "records", "keywords", "items", "outline"}) {
        const QJsonValue value = result.value(QLatin1String(key));
        if (value.isArray() && value.toArray().isEmpty())
            return true;
    }
    return false;
}

// All tool results are serialized here: when over the limit keep a JSON prefix rather than cutting invalid JSON
QString encodeToolResult(const QJsonObject &result, bool *truncated)
{
    const QByteArray data = compactJson(result);
    if (data.size() <= kMaxToolResultBytes) {
        if (truncated)
            *truncated = false;
        return QString::fromUtf8(data);
    }
    if (truncated)
        *truncated = true;

    // Never cut in the middle of a UTF-8 multi-byte character
    int cut = kMaxToolResultBytes;
    while (cut > 0 && (static_cast<uchar>(data.at(cut)) & 0xC0) == 0x80)
        --cut;

    const QJsonObject envelope{
        {QStringLiteral("truncated"), true},
        {QStringLiteral("original_bytes"), data.size()},
        {QStringLiteral("limit_bytes"), kMaxToolResultBytes},
        {QStringLiteral("note"),
         QStringLiteral("tool result exceeds the size limit; only a JSON prefix is shown")},
        {QStringLiteral("prefix"), QString::fromUtf8(data.left(cut))}};
    return QString::fromUtf8(compactJson(envelope));
}

// Keep a one-line evidence summary when stubbing: once an old tool result is replaced
// wholesale with 「已丢弃」, the model can no longer see which file it read, which range, or how
// many matches a search had, and tends to overturn its own conclusions.
QString stubEvidenceSummary(const QJsonObject &result)
{
    if (result.isEmpty())
        return QString();
    const auto location = [](const QJsonObject &entry) {
        const QString file = entry.value(QStringLiteral("file")).toString();
        const int line = entry.value(QStringLiteral("line")).toInt();
        return (file.isEmpty() || line <= 0) ? QString()
                                             : QStringLiteral("%1:%2").arg(file).arg(line);
    };

    // read_file: path + line range
    const QString path = result.value(QStringLiteral("path")).toString();
    const int start = result.value(QStringLiteral("start_line")).toInt();
    const int end = result.value(QStringLiteral("end_line")).toInt();
    if (!path.isEmpty() && start > 0)
        return QStringLiteral("%1:%2-%3").arg(path).arg(start).arg(end);

    // symbol_context: symbol @ file:line (the definition site is the key evidence)
    const QJsonObject definition = result.value(QStringLiteral("definition")).toObject();
    if (!definition.isEmpty()) {
        const QString symbol = result.value(QStringLiteral("symbol")).toString(
            definition.value(QStringLiteral("name")).toString());
        const QString loc = location(definition);
        if (!loc.isEmpty())
            return QStringLiteral("%1 @ %2")
                .arg(symbol.isEmpty() ? QStringLiteral("symbol") : symbol, loc);
    }

    // search_symbol / find_definition etc.: first hit + total
    const QJsonArray symbols = result.value(QStringLiteral("symbols")).toArray();
    if (!symbols.isEmpty()) {
        const QJsonObject first = symbols.first().toObject();
        const QString name = first.value(QStringLiteral("name")).toString(
            QStringLiteral("symbol"));
        const QString loc = location(first);
        const int total = result.value(QStringLiteral("total")).toInt(symbols.size());
        return loc.isEmpty() ? QStringLiteral("%1 (%2 hits)").arg(name).arg(total)
                             : QStringLiteral("%1 @ %2 (%3 hits)").arg(name, loc).arg(total);
    }

    // search_text: pattern + hit count
    if (result.contains(QStringLiteral("count"))
        && result.contains(QStringLiteral("pattern"))) {
        return QStringLiteral("search %1 -> %2 hits")
            .arg(result.value(QStringLiteral("pattern")).toString())
            .arg(result.value(QStringLiteral("count")).toInt());
    }

    // find_references / callers_of / callees_of: reference total
    const QJsonArray references = result.value(QStringLiteral("references")).toArray();
    if (!references.isEmpty()) {
        const int total = result.value(QStringLiteral("total")).toInt(references.size());
        return QStringLiteral("%1 references").arg(total);
    }
    return QString();
}

// Read ranges that round aging has moved out of context. Aging affects only the context, while
// read coverage still remembers "already read"; if the two drift apart, a re-read only yields a
// short stub and the model is forced to use force=true to get the body back.
struct AgedRead
{
    QString path;
    QJsonArray ranges;
};

// read_file results carry source/total_lines; pull the path and line ranges out of the raw result being stubbed.
void collectAgedRead(const QJsonObject &parsed, QVector<AgedRead> *agedReads)
{
    if (!agedReads || !parsed.contains(QStringLiteral("source"))
        || !parsed.contains(QStringLiteral("total_lines")))
        return;
    const QString path = parsed.value(QStringLiteral("path")).toString();
    const QString source = parsed.value(QStringLiteral("source")).toString();
    const bool fromDisk = source.isEmpty() || source == QLatin1String("disk");
    if (path.isEmpty() || !fromDisk || parsed.value(QStringLiteral("pending")).toBool())
        return;

    QJsonArray ranges;
    for (const QJsonValue &segmentValue :
         parsed.value(QStringLiteral("segments")).toArray()) {
        const QJsonObject segment = segmentValue.toObject();
        const int first = segment.value(QStringLiteral("start_line")).toInt();
        const int last = segment.value(QStringLiteral("end_line")).toInt();
        if (first > 0 && last >= first)
            ranges.append(QJsonArray{first, last});
    }
    if (ranges.isEmpty()) {
        const int first = parsed.value(QStringLiteral("start_line")).toInt();
        const int last = parsed.value(QStringLiteral("end_line")).toInt();
        if (first > 0 && last >= first)
            ranges.append(QJsonArray{first, last});
    }
    if (!ranges.isEmpty())
        agedReads->append(AgedRead{path, ranges});
}

// Extract failing test names from test output. ctest's summary line looks like
// 「4 - task_gcd (Failed)」; compression/aging that keeps only head and tail lines loses these
// names, making the model rerun the whole suite repeatedly.
QStringList failedTestNames(const QJsonObject &result)
{
    QString text = result.value(QStringLiteral("content")).toString();
    if (text.trimmed().isEmpty()) {
        for (const QJsonValue &value : result.value(QStringLiteral("segments")).toArray()) {
            const QString piece =
                value.toObject().value(QStringLiteral("content")).toString();
            if (!piece.trimmed().isEmpty()) {
                text = piece;
                break;
            }
        }
    }
    if (text.trimmed().isEmpty())
        text = result.value(QStringLiteral("stdout")).toString();

    QStringList names;
    static const QRegularExpression summary(
        QStringLiteral("^\\s*\\d+\\s*-\\s*(\\S+)\\s+\\(Failed\\)"),
        QRegularExpression::MultilineOption);
    static const QRegularExpression inlineFailed(
        QStringLiteral("Test\\s+#\\d+:\\s*(\\S+)\\s.*\\*\\*\\*Failed"));
    for (const QRegularExpression *pattern : {&summary, &inlineFailed}) {
        auto it = pattern->globalMatch(text);
        while (it.hasNext() && names.size() < 16) {
            const QString name = it.next().captured(1);
            if (!names.contains(name))
                names.append(name);
        }
    }
    return names;
}

// One-line summary kept in the aging stub: use the start of the result body so the model can
// judge whether a re-read is needed.
QString agedResultDigest(const QJsonObject &result)
{
    QString text = result.value(QStringLiteral("content")).toString();
    if (text.trimmed().isEmpty()) {
        for (const QJsonValue &value : result.value(QStringLiteral("segments")).toArray()) {
            const QString piece =
                value.toObject().value(QStringLiteral("content")).toString();
            if (!piece.trimmed().isEmpty()) {
                text = piece;
                break;
            }
        }
    }
    if (text.trimmed().isEmpty())
        text = result.value(QStringLiteral("stdout")).toString();
    if (text.trimmed().isEmpty())
        return QString();

    // The first two lines are usually the least informative file header/table header. Use
    // "first line … last line + line count" instead: better recognition for command output
    // (errors are usually at the end) and long file lists, so the model reruns less to confirm.
    QString firstLine;
    QString lastLine;
    int lineCount = 0;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        ++lineCount;
        if (firstLine.isEmpty())
            firstLine = trimmed;
        lastLine = trimmed;
    }
    if (lineCount == 0)
        return QString();
    QString digest = lineCount == 1
                         ? firstLine
                         : firstLine + QStringLiteral(" … ") + lastLine;
    if (digest.size() > 220)
        digest = digest.left(220) + QStringLiteral("…");
    if (lineCount > 2)
        digest += QStringLiteral(" (%1 lines)").arg(lineCount);
    return digest;
}

// Stub early tool results when they take too much context (keeping the newest keepNewest), and
// return how many were stubbed. maxTokens and total both use estimated tokens, the same unit as
// the context budget.
int stubToolResultsToBudget(QJsonArray *messages, qint64 maxTokens, int keepNewest,
                            const TokenEstimator &estimator,
                            const QSet<QString> &pinnedCallIds,
                            QVector<AgedRead> *agedReads = nullptr)
{
    QVector<int> toolIndexes;
    qint64 total = 0;
    for (int i = 0; i < messages->size(); ++i) {
        const QJsonObject message = messages->at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("tool"))
            continue;
        toolIndexes.append(i);
        total += estimator.estimate(message.value(QStringLiteral("content")).toString());
    }

    int dropped = 0;
    for (int i = 0; i + keepNewest < toolIndexes.size() && total > maxTokens; ++i) {
        const int index = toolIndexes.at(i);
        QJsonObject message = messages->at(index).toObject();
        if (pinnedCallIds.contains(message.value(QStringLiteral("tool_call_id")).toString()))
            continue;
        const QString content = message.value(QStringLiteral("content")).toString();
        const qint64 originalBytes = content.toUtf8().size();
        const qint64 originalTokens = estimator.estimate(content);
        QString note = QStringLiteral("older tool result dropped to keep the context small");
        const QJsonObject parsed =
            QJsonDocument::fromJson(content.toUtf8()).object();
        collectAgedRead(parsed, agedReads);
        const QString summary = stubEvidenceSummary(parsed);
        if (!summary.isEmpty())
            note += QStringLiteral("; evidence: ") + summary;
        const QString stub = QString::fromUtf8(compactJson(QJsonObject{
            {QStringLiteral("truncated"), true},
            {QStringLiteral("stubbed"), true},
            {QStringLiteral("original_bytes"), originalBytes},
            {QStringLiteral("note"), note}}));
        message.insert(QStringLiteral("content"), stub);
        messages->replace(index, message);
        total += estimator.estimate(stub) - originalTokens;
        ++dropped;
    }
    return dropped;
}

// Round-aging settings: keep the last two tool rounds verbatim, stub anything older and over 400 tokens.
constexpr int kAgeKeepToolRounds = 2;
constexpr qint64 kAgeStubMinTokens = 400;
// Assistant text compression: keep the last 6 tool rounds verbatim, cut older long narration to 600 chars.
constexpr int kAgeKeepAssistantRounds = 6;
constexpr int kAgeAssistantMaxChars = 600;
// Pinning for repeated reads: a single result up to 16KB, all pinned results 48KB in total.
constexpr qint64 kPinnedReadMaxBytes = 16 * 1024;
constexpr qint64 kPinnedReadTotalBytes = 48 * 1024;

// C1 rolling compaction settings: trigger at 80% window usage and >=6 rounds since the last
// compaction; fallback at 10 rounds and >=35% usage.
// High-pressure mode: at >=90% usage, compact after only >=3 rounds, taking over before the
// budget trimming starts dropping rounds.
constexpr int kCompactMinToolRounds = 4;
constexpr int kCompactKeepToolRounds = 2;
constexpr int kCompactMinRoundGap = 6;
constexpr int kCompactUrgentMinRoundGap = 3;
constexpr int kCompactUrgentContextPercent = 90;
constexpr int kCompactFallbackRoundGap = 10;
constexpr int kCompactContextPercent = 80;
constexpr int kCompactFallbackContextPercent = 35;
constexpr int kCompactSummaryRoundGap = 12; // also produce a semantic summary every 12 rounds
constexpr qint64 kCompactStateMaxTokens = 600;
constexpr int kCompactDigestMaxLines = 40;
constexpr int kCompactMaxChangedFiles = 40;
constexpr int kCompactMaxVerified = 12;
constexpr int kCompactMaxFailures = 8;
constexpr int kCompactItemMaxChars = 160;
constexpr int kCompactKeepReadPaths = 8; // keep the latest read of each file for direct patching

const QString kTaskStateBegin =
    QStringLiteral("[HandHammer task state — authoritative summary of earlier rounds]");
const QString kTaskStateEnd = QStringLiteral("[End of compacted earlier rounds]");

QString shortened(const QString &text, int maxChars = kCompactItemMaxChars)
{
    const QString flat = text.simplified();
    return flat.size() > maxChars ? flat.left(maxChars) + QStringLiteral("…") : flat;
}

// Deterministic summary of one compacted tool result: only path/line range/exit code/error, no body.
QString compactToolOutcome(const QString &toolName, const QJsonObject &result)
{
    const QString error = errorMessage(result.value(QStringLiteral("error"))).simplified();
    if (!error.isEmpty())
        return QStringLiteral("error: ") + shortened(error);

    if (toolName == QLatin1String("read_file")
        || toolName == QLatin1String("read_current_file")) {
        const QString path = result.value(QStringLiteral("path")).toString();
        QStringList ranges;
        for (const QJsonValue &value : result.value(QStringLiteral("segments")).toArray()) {
            const QJsonObject segment = value.toObject();
            const int first = segment.value(QStringLiteral("start_line")).toInt();
            const int last = segment.value(QStringLiteral("end_line")).toInt();
            if (first > 0 && last >= first)
                ranges << QStringLiteral("L%1-%2").arg(first).arg(last);
        }
        if (ranges.isEmpty()) {
            const int first = result.value(QStringLiteral("start_line")).toInt();
            const int last = result.value(QStringLiteral("end_line")).toInt();
            if (first > 0 && last >= first)
                ranges << QStringLiteral("L%1-%2").arg(first).arg(last);
        }
        return QStringLiteral("%1 %2").arg(path, ranges.join(QLatin1Char(','))).trimmed();
    }
    if (toolName == QLatin1String("apply_patch") || toolName == QLatin1String("create_file")
        || toolName == QLatin1String("delete_file")) {
        const QString path = result.value(QStringLiteral("path")).toString();
        const int added = result.value(QStringLiteral("added_lines")).toInt();
        const int removed = result.value(QStringLiteral("removed_lines")).toInt();
        if (result.value(QStringLiteral("applied")).toBool())
            return QStringLiteral("%1 (staged, +%2/-%3)").arg(path).arg(added).arg(removed);
        return QStringLiteral("%1 (not applied)").arg(path);
    }
    if (toolName == QLatin1String("run_command") || toolName == QLatin1String("run_build")
        || toolName == QLatin1String("run_tests")) {
        const QString command = result.value(QStringLiteral("command")).toString();
        const int exitCode = result.value(QStringLiteral("exit_code")).toInt();
        const bool timedOut = result.value(QStringLiteral("timed_out")).toBool();
        QString line = shortened(command.isEmpty() ? toolName : command, 100);
        line += QStringLiteral(" (exit %1%2)").arg(exitCode).arg(timedOut ? QStringLiteral(", timeout")
                                                                          : QString());
        return line;
    }
    if (toolName == QLatin1String("diagnostics")) {
        return QStringLiteral("%1 errors / %2 warnings")
            .arg(result.value(QStringLiteral("errors")).toInt())
            .arg(result.value(QStringLiteral("warnings")).toInt());
    }
    const QString digest = agedResultDigest(result);
    return digest.isEmpty() ? QStringLiteral("ok") : shortened(digest);
}

// Stub old results by "tool round" rather than by token budget: with a roomy window the budget
// trimming never fires, yet one big read is resent in full every following round. The stub keeps
// tool/target so the model can redo it easily.
int stubAgedToolResults(QJsonArray *messages, int keepRounds, qint64 minTokens,
                        const TokenEstimator &estimator,
                        const QSet<QString> &pinnedCallIds,
                        QVector<AgedRead> *agedReads)
{
    QHash<QString, QPair<QString, QString>> calls; // tool_call_id -> (name, target)
    for (const QJsonValue &value : *messages) {
        const QJsonArray toolCalls =
            value.toObject().value(QStringLiteral("tool_calls")).toArray();
        for (const QJsonValue &callValue : toolCalls) {
            const QJsonObject call = callValue.toObject();
            const QString id = call.value(QStringLiteral("id")).toString();
            if (id.isEmpty())
                continue;
            const QJsonObject function = call.value(QStringLiteral("function")).toObject();
            const QJsonObject args =
                QJsonDocument::fromJson(
                    function.value(QStringLiteral("arguments")).toString().toUtf8())
                    .object();
            QString target;
            for (const QString &key : {QStringLiteral("path"), QStringLiteral("command"),
                                       QStringLiteral("query"), QStringLiteral("symbol")}) {
                target = args.value(key).toString();
                if (!target.isEmpty())
                    break;
            }
            if (target.size() > 160)
                target = target.left(160) + QStringLiteral("…");
            calls.insert(id, qMakePair(function.value(QStringLiteral("name")).toString(),
                                       target));
        }
    }

    // Tool rounds form groups: assistant(tool_calls) plus the tool results that follow
    QVector<QPair<int, int>> groups;
    for (int i = 0; i < messages->size(); ++i) {
        const QJsonObject message = messages->at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("assistant")
            || message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            continue;
        int end = i;
        while (end + 1 < messages->size()
               && messages->at(end + 1).toObject().value(QStringLiteral("role")).toString()
                      == QLatin1String("tool"))
            ++end;
        groups.append(qMakePair(i, end));
        i = end;
    }

    int stubbed = 0;

    // Hot files: files successfully staged/written in this run. Their read results are the
    // source text for later patches; once aged into a summary the model can only guess old_text
    // from the digest. Pin only the latest read of each hot file, still under the single/total
    // caps, so large files are not kept whole in context.
    QSet<QString> hotFiles;
    QHash<QString, int> lastReadGroup;
    for (int g = 0; g < groups.size(); ++g) {
        for (int i = groups.at(g).first + 1; i <= groups.at(g).second; ++i) {
            const QJsonObject message = messages->at(i).toObject();
            const QString callId = message.value(QStringLiteral("tool_call_id")).toString();
            const QPair<QString, QString> info = calls.value(callId);
            if (info.first == QLatin1String("read_file")) {
                lastReadGroup.insert(QDir::cleanPath(info.second), g);
                continue;
            }
            if (info.first != QLatin1String("apply_patch")
                && info.first != QLatin1String("create_file")
                && info.first != QLatin1String("write_file"))
                continue;
            const QJsonObject parsed =
                QJsonDocument::fromJson(
                    message.value(QStringLiteral("content")).toString().toUtf8())
                    .object();
            if (!parsed.value(QStringLiteral("applied")).toBool())
                continue;
            QString path = parsed.value(QStringLiteral("path")).toString();
            if (path.isEmpty())
                path = info.second;
            if (!path.isEmpty())
                hotFiles.insert(QDir::cleanPath(path));
        }
    }
    qint64 pinnedHotBytes = 0;

    for (int g = 0; g < groups.size(); ++g) {
        const int age = groups.size() - 1 - g;
        if (age < keepRounds)
            break; // groups are in time order, later ones are only newer
        for (int i = groups.at(g).first + 1; i <= groups.at(g).second; ++i) {
            QJsonObject message = messages->at(i).toObject();
            const QString callId = message.value(QStringLiteral("tool_call_id")).toString();
            if (pinnedCallIds.contains(callId))
                continue; // same path read again already: keep the newest body, do not age it
            const QString content = message.value(QStringLiteral("content")).toString();
            if (content.isEmpty() || estimator.estimate(content) < minTokens)
                continue;
            const QJsonObject parsed = QJsonDocument::fromJson(content.toUtf8()).object();
            // Skip only results that are already stubs. Do not test on truncated: paged reads
            // and line-truncated large results also carry truncated=true, yet they are real
            // bodies and must be aged too, otherwise a 35KB log read is resent in full every
            // following round.
            const bool alreadyStub =
                parsed.value(QStringLiteral("stubbed")).toBool()
                || parsed.value(QStringLiteral("older_result")).toBool()
                || (parsed.contains(QStringLiteral("original_bytes"))
                    && !parsed.contains(QStringLiteral("content"))
                    && parsed.value(QStringLiteral("segments")).toArray().isEmpty()
                    && !parsed.contains(QStringLiteral("stdout"))
                    && !parsed.contains(QStringLiteral("matches")));
            if (alreadyStub)
                continue;
            const QPair<QString, QString> info = calls.value(callId);
            if (info.first == QLatin1String("read_file")) {
                const QString key = QDir::cleanPath(info.second);
                const qint64 bytes = content.toUtf8().size();
                if (hotFiles.contains(key) && lastReadGroup.value(key, -1) == g
                    && bytes <= kPinnedReadMaxBytes
                    && pinnedHotBytes + bytes <= kPinnedReadTotalBytes) {
                    pinnedHotBytes += bytes;
                    continue; // file being edited: keep its latest read, do not age it
                }
            }
            if (info.first == QLatin1String("read_file"))
                collectAgedRead(parsed, agedReads);
            QString note = QStringLiteral("older tool result stubbed by round age; re-run the "
                                          "tool if you need this content again");
            if (info.first == QLatin1String("read_file"))
                note = QStringLiteral("older read result stubbed by round age to keep the context "
                                      "small; call read_file again for the exact text (force=true "
                                      "with a reason only if it reports the page was already read)");
            QJsonObject stub{
                {QStringLiteral("truncated"), true},
                {QStringLiteral("stubbed"), true},
                {QStringLiteral("older_result"), true},
                {QStringLiteral("age_rounds"), age},
                {QStringLiteral("original_bytes"), content.toUtf8().size()},
                {QStringLiteral("note"), note}};
            if (!info.first.isEmpty())
                stub.insert(QStringLiteral("tool"), info.first);
            if (!info.second.isEmpty())
                stub.insert(QStringLiteral("target"), info.second);
            // Keep one line of evidence/summary in the stub: the key log line or path range is
            // still there, so usually the model need not re-read a whole block just to confirm
            // what it saw.
            const QString summary = stubEvidenceSummary(parsed);
            const QString digest = summary.isEmpty() ? agedResultDigest(parsed) : QString();
            if (!summary.isEmpty())
                stub.insert(QStringLiteral("evidence"), summary);
            else if (!digest.isEmpty())
                stub.insert(QStringLiteral("digest"), digest);
            message.insert(QStringLiteral("content"), QString::fromUtf8(compactJson(stub)));
            messages->replace(i, message);
            ++stubbed;
        }
    }
    return stubbed;
}

// Assistant text compression: tool results are already aged, but the model's own long narration
// accumulates over rounds and is resent every round. Keep the last keepRounds assistant messages
// that carry tool calls and truncate overlong earlier ones to their first part; tool_calls
// structure is untouched so assistant/tool pairing stays valid.
int compactOldAssistantText(QJsonArray *messages, int keepRounds, int maxChars)
{
    QVector<int> assistantToolIdx;
    for (int i = 0; i < messages->size(); ++i) {
        const QJsonObject message = messages->at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() == QLatin1String("assistant")
            && !message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            assistantToolIdx.append(i);
    }

    int compacted = 0;
    const int stop = assistantToolIdx.size() - keepRounds;
    for (int g = 0; g < stop; ++g) {
        const int idx = assistantToolIdx.at(g);
        QJsonObject message = messages->at(idx).toObject();
        const QString content = message.value(QStringLiteral("content")).toString();
        if (content.size() <= maxChars)
            continue;
        message.insert(QStringLiteral("content"),
                       content.left(maxChars)
                           + QStringLiteral("\n…(earlier reasoning truncated to keep the "
                                            "conversation small)"));
        messages->replace(idx, message);
        ++compacted;
    }

    // Intermediate narration without tool calls has no pairing constraint; keep the last 4 and truncate the rest.
    int keptNarration = 0;
    for (int i = messages->size() - 1; i >= 0; --i) {
        QJsonObject message = messages->at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("assistant"))
            continue;
        if (!message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            continue;
        ++keptNarration;
        if (keptNarration <= 4)
            continue;
        const QString content = message.value(QStringLiteral("content")).toString();
        if (content.size() <= maxChars)
            continue;
        message.insert(QStringLiteral("content"),
                       content.left(maxChars)
                           + QStringLiteral("\n…(earlier narration truncated)"));
        messages->replace(i, message);
        ++compacted;
    }
    return compacted;
}

// Estimate the token footprint of one message. Fixed structural overhead counts as 4 tokens (role + separators).
qint64 estimateMessageTokens(const QJsonObject &message, const TokenEstimator &estimator)
{
    qint64 tokens = 4;
    tokens += estimator.estimate(message.value(QStringLiteral("content")).toString());
    const QJsonArray calls = message.value(QStringLiteral("tool_calls")).toArray();
    for (const QJsonValue &callValue : calls) {
        const QJsonObject function =
            callValue.toObject().value(QStringLiteral("function")).toObject();
        tokens += estimator.estimate(function.value(QStringLiteral("name")).toString());
        tokens += estimator.estimate(function.value(QStringLiteral("arguments")).toString());
    }
    return tokens;
}

// Context overflow detection: wording differs a lot between providers, so match on keywords.
bool isContextOverflowMessage(const QString &detail)
{
    static const QRegularExpression pattern(
        QStringLiteral("context[ _]length[ _]exceeded|maximum context length|"
                       "context window|prompt is too long|input is too long|"
                       "too many tokens|reduce the length|maximum.{0,20}tokens"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(detail).hasMatch();
}

// Retry only transport failures and recoverable HTTP statuses: 4xx is usually arguments or auth, so retrying is pointless
bool isRetryableFailure(QNetworkReply::NetworkError error, int httpStatus)
{
    if (httpStatus > 0)
        return httpStatus == 408 || httpStatus == 429 || httpStatus >= 500;
    // No HTTP status code means the request never completed, so treat it as a transport failure
    return error != QNetworkReply::NoError;
}

// Extra note appended to the final answer when the model stops abnormally
QString finishReasonNote(const QString &finishReason)
{
    if (finishReason == QLatin1String("length")) {
        return QCoreApplication::translate(
            "AgentLoop","\n\n(Answer truncated because the model's length limit was reached)");
    }
    if (finishReason == QLatin1String("content_filter")) {
        return QCoreApplication::translate(
            "AgentLoop","\n\n(Answer interrupted by the content safety policy)");
    }
    return QString();
}

QString clampTaskItemText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.size() <= kMaxTaskItemChars)
        return trimmed;
    return trimmed.left(kMaxTaskItemChars - 1) + QChar(0x2026);
}

// A plan item may be a string or an object {text/step/title/goal}, matching the model's usual forms.
QString planItemText(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        for (const char *key : {"text", "step", "title", "goal"}) {
            const QString text = object.value(QLatin1String(key)).toString();
            if (!text.isEmpty())
                return text;
        }
    }
    return QString();
}

QString normalizedTodoStatus(const QString &raw)
{
    const QString status = raw.trimmed().toLower();
    if (status == QLatin1String("done") || status == QLatin1String("complete")
        || status == QLatin1String("completed"))
        return QStringLiteral("done");
    if (status == QLatin1String("doing") || status == QLatin1String("in_progress")
        || status == QLatin1String("in-progress") || status == QLatin1String("active"))
        return QStringLiteral("doing");
    if (status == QLatin1String("blocked"))
        return QStringLiteral("blocked");
    return QStringLiteral("pending");
}

QJsonArray normalizedPlan(const QJsonArray &input, bool *truncated)
{
    QJsonArray plan;
    for (const QJsonValue &value : input) {
        if (plan.size() >= kMaxPlanItems) {
            *truncated = true;
            break;
        }
        const QString text = clampTaskItemText(planItemText(value));
        if (!text.isEmpty())
            plan.append(text);
    }
    return plan;
}

QJsonArray normalizedTodo(const QJsonArray &input, bool *truncated)
{
    QJsonArray todo;
    for (const QJsonValue &value : input) {
        if (todo.size() >= kMaxTodoItems) {
            *truncated = true;
            break;
        }
        const QJsonObject object = value.toObject();
        const QString text = clampTaskItemText(planItemText(value));
        if (text.isEmpty())
            continue;
        todo.append(QJsonObject{
            {QStringLiteral("text"), text},
            {QStringLiteral("status"),
             value.isString() ? QStringLiteral("pending")
                              : normalizedTodoStatus(object.value(QStringLiteral("status"))
                                                        .toString())}});
    }
    return todo;
}

// The snapshot saves only message boundaries that are safe to resume: assistant.tool_calls must
// have all its matching tool results. When saving mid-execution, truncate to the previous complete
// boundary, so a resume request is not rejected for dangling tool_calls.
QJsonArray resumableHistory(const QJsonArray &messages)
{
    const int end = int(messages.size());
    int index = end - 1;
    while (index >= 0
           && messages.at(index).toObject().value(QStringLiteral("role")).toString()
                  == QLatin1String("tool"))
        --index;
    if (index < 0)
        return messages;

    const QJsonObject message = messages.at(index).toObject();
    if (message.value(QStringLiteral("role")).toString() != QLatin1String("assistant")
        || message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
        return messages;

    const int calls = int(message.value(QStringLiteral("tool_calls")).toArray().size());
    const int results = end - 1 - index;
    if (results >= calls)
        return messages;

    QJsonArray trimmed;
    for (int i = 0; i < index; ++i)
        trimmed.append(messages.at(i));
    return trimmed;
}

// Progress summary injected on resume: list only the plan and unfinished items, so the model does
// not replan or redo work.
QString taskStatePromptText(const QString &taskId, const QJsonArray &plan, const QJsonArray &todo)
{
    if (plan.isEmpty() && todo.isEmpty())
        return QString();

    QStringList lines;
    lines << QStringLiteral("## 上次运行的进度");
    if (!taskId.isEmpty())
        lines << QStringLiteral("task_id=%1").arg(taskId);
    if (!plan.isEmpty()) {
        lines << QStringLiteral("计划：");
        for (int i = 0; i < plan.size(); ++i)
            lines << QStringLiteral("%1. %2").arg(i + 1).arg(plan.at(i).toString());
    }
    if (!todo.isEmpty()) {
        lines << QStringLiteral("待办：");
        for (const QJsonValue &value : todo) {
            const QJsonObject item = value.toObject();
            const QString status = item.value(QStringLiteral("status")).toString();
            QString label = QStringLiteral("待办");
            if (status == QLatin1String("done"))
                label = QStringLiteral("已完成");
            else if (status == QLatin1String("doing"))
                label = QStringLiteral("进行中");
            else if (status == QLatin1String("blocked"))
                label = QStringLiteral("受阻");
            lines << QStringLiteral("- [%1] %2")
                         .arg(label, item.value(QStringLiteral("text")).toString());
        }
    }
    lines << QStringLiteral("只继续未完成（待办/进行中/受阻）的条目，已完成的不要重做；"
                            "开始新的长步骤前先调用 update_task_state 记录进展。");
    return lines.join(QLatin1Char('\n'));
}

} // namespace

bool AgentLoop::looksLikeToolCallLeak(const QString &text)
{
    if (text.isEmpty())
        return false;

    // Match only the tool-call marker itself, and require it near the end of the body: this
    // avoids false positives on normal answers that explain the tool-call format. Measured
    // leftovers always appear at the end (e.g. `...补丁。to=functions.x (commentary)`).
    static const QRegularExpression marker(
        QStringLiteral(R"(to=functions\.[A-Za-z0-9_]+|</?tool_calls?\b)"),
        QRegularExpression::CaseInsensitiveOption);
    // DSML-family markers (DeepSeek and others write calls as `<｜｜DSML｜｜ invoke name="...">`):
    // the marker is distinctive enough to skip the 240-char window, since a leftover can be
    // several hundred bytes with only the closing tag left at the end.
    static const QRegularExpression dsmlMarker(
        QStringLiteral(R"(</?[|｜]{2}DSML[|｜]{2})"),
        QRegularExpression::CaseInsensitiveOption);
    return marker.match(text.right(240)).hasMatch() || dsmlMarker.match(text).hasMatch();
}

AgentLoop::AgentLoop(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_totalTimeoutMs(kTotalTimeoutMs)
{
    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, &AgentLoop::onTimeout);

    m_idleTimer = new QTimer(this);
    m_idleTimer->setSingleShot(true);
    connect(m_idleTimer, &QTimer::timeout, this, &AgentLoop::onStreamIdle);

    m_totalTimeout = new QTimer(this);
    m_totalTimeout->setSingleShot(true);
    connect(m_totalTimeout, &QTimer::timeout, this, &AgentLoop::onTotalTimeout);

    m_retry = new QTimer(this);
    m_retry->setSingleShot(true);
    connect(m_retry, &QTimer::timeout, this, &AgentLoop::postRound);
}

AgentLoop::~AgentLoop()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

void AgentLoop::setEndpoint(const QUrl &url, const QString &apiKey, const QString &model,
                            const QString &tlsPinHost, const QStringList &tlsPins)
{
    m_url = url;
    m_apiKey = apiKey;
    m_model = model;
    m_tlsPinHost = tlsPinHost;
    m_tlsPins = tlsPins;
}

void AgentLoop::setMessages(const QJsonArray &messages)
{
    m_messages = messages;
}

void AgentLoop::registerTool(const QString &name, const QString &description,
                             const QJsonObject &parameters, ToolFn fn, bool cacheable)
{
    for (Tool &tool : m_tools) {
        if (tool.name == name) {
            tool.description = description;
            tool.parameters = parameters;
            tool.fn = std::move(fn);
            tool.asyncFn = nullptr;
            tool.cacheable = cacheable;
            // the implementation changed, so old results are void
            invalidateToolCache();
            return;
        }
    }
    Tool tool;
    tool.name = name;
    tool.description = description;
    tool.parameters = parameters;
    tool.fn = std::move(fn);
    tool.cacheable = cacheable;
    m_tools.append(std::move(tool));
}

void AgentLoop::registerTaskStateTool()
{
    const QJsonObject todoItem{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"),
         QJsonObject{
             {QStringLiteral("text"),
              QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
             {QStringLiteral("status"),
              QJsonObject{
                  {QStringLiteral("type"), QStringLiteral("string")},
                  {QStringLiteral("enum"),
                   QJsonArray{QStringLiteral("pending"), QStringLiteral("doing"),
                              QStringLiteral("done"), QStringLiteral("blocked")}}}}}},
        {QStringLiteral("required"), QJsonArray{QStringLiteral("text")}}};
    const QJsonObject parameters{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"),
         QJsonObject{
             {QStringLiteral("plan"),
              QJsonObject{
                  {QStringLiteral("type"), QStringLiteral("array")},
                  {QStringLiteral("description"),
                   QStringLiteral("Ordered high-level steps for the task. Replaces the stored "
                                  "plan when provided.")},
                  {QStringLiteral("items"),
                   QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}}},
             {QStringLiteral("todo"),
              QJsonObject{
                  {QStringLiteral("type"), QStringLiteral("array")},
                  {QStringLiteral("description"),
                   QStringLiteral("Actionable checklist with status. Replaces the stored todo "
                                  "list when provided.")},
                  {QStringLiteral("items"), todoItem}}}}},
        {QStringLiteral("required"), QJsonArray{}}};

    registerTool(
        QStringLiteral("update_task_state"),
        QStringLiteral(
            "Record or update the structured plan and todo list for the current task. This "
            "tool does not touch project files. For a task with several steps, or one that may "
            "outlive a single answer, call it first with a short plan and todo list, then call "
            "it again at each milestone with the full updated lists (each provided list "
            "replaces the previous one). Allowed todo statuses: pending, doing, done, blocked. "
            "Plan and todo are saved in the run snapshot, so a later resume continues from the "
            "unfinished items instead of redoing completed work."),
        parameters,
        [this](const QJsonObject &args) -> QJsonObject {
            const bool hasPlan = args.contains(QStringLiteral("plan"));
            const bool hasTodo = args.contains(QStringLiteral("todo"));
            if (!hasPlan && !hasTodo) {
                return QJsonObject{
                    {QStringLiteral("error"),
                     QStringLiteral("provide plan and/or todo; the tool replaces only the "
                                    "lists you send")}};
            }
            if (hasPlan && !args.value(QStringLiteral("plan")).isArray()) {
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("plan must be an array of strings")}};
            }
            if (hasTodo && !args.value(QStringLiteral("todo")).isArray()) {
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("todo must be an array of {text, status}")}};
            }

            bool truncated = false;
            QJsonArray plan = m_plan;
            QJsonArray todo = m_todo;
            if (hasPlan)
                plan = normalizedPlan(args.value(QStringLiteral("plan")).toArray(), &truncated);
            if (hasTodo)
                todo = normalizedTodo(args.value(QStringLiteral("todo")).toArray(), &truncated);

            if (m_taskId.isEmpty())
                m_taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            m_plan = plan;
            m_todo = todo;
            // Save immediately: if the process is killed, the plan does not fall back to the last run boundary.
            writeRunState(QStringLiteral("running"), QStringLiteral("task_state"));

            QJsonObject result{
                {QStringLiteral("ok"), true},
                {QStringLiteral("task_id"), m_taskId},
                {QStringLiteral("plan_count"), m_plan.size()},
                {QStringLiteral("todo_count"), m_todo.size()},
                {QStringLiteral("note"), QStringLiteral("saved to the run snapshot; no files "
                                                        "were modified")}};
            if (truncated)
                result.insert(QStringLiteral("truncated"), true);
            return result;
        },
        false); // has state-updating side effects, so it must not hit the tool result cache
}

void AgentLoop::registerAsyncTool(const QString &name, const QString &description,
                                  const QJsonObject &parameters, AsyncToolFn fn,
                                  AsyncGroupFn groupFn)
{
    for (Tool &tool : m_tools) {
        if (tool.name == name) {
            tool.description = description;
            tool.parameters = parameters;
            tool.fn = nullptr;
            tool.asyncFn = std::move(fn);
            tool.asyncGroupFn = std::move(groupFn);
            tool.cacheable = false;
            invalidateToolCache();
            return;
        }
    }
    Tool tool;
    tool.name = name;
    tool.description = description;
    tool.parameters = parameters;
    tool.asyncFn = std::move(fn);
    tool.asyncGroupFn = std::move(groupFn);
    tool.cacheable = false;
    m_tools.append(std::move(tool));
}

void AgentLoop::clearTools()
{
    m_tools.clear();
    invalidateToolCache();
}

const AgentLoop::Tool *AgentLoop::findTool(const QString &name) const
{
    for (const Tool &tool : m_tools) {
        if (tool.name == name)
            return &tool;
    }
    return nullptr;
}

bool AgentLoop::CancelToken::isCancelled() const
{
    return m_state && m_state->cancelled;
}

void AgentLoop::CancelToken::onCancel(std::function<void()> fn) const
{
    if (!m_state || !fn)
        return;
    if (m_state->cancelled) {
        fn();
        return;
    }
    m_state->callbacks.append(std::move(fn));
}

AgentLoop::CancelToken AgentLoop::cancelToken() const
{
    CancelToken token;
    token.m_state = m_cancelState;
    return token;
}

void AgentLoop::fireCancel()
{
    if (!m_cancelState || m_cancelState->cancelled)
        return;
    m_cancelState->cancelled = true;
    // A callback may register another cancel callback: take the list first, then run, so the
    // container is not modified while iterating
    const QVector<std::function<void()>> callbacks = m_cancelState->callbacks;
    m_cancelState->callbacks.clear();
    for (const auto &callback : callbacks)
        callback();
}

void AgentLoop::start()
{
    m_cancelled = false;
    m_active = true;
    // Every response gets fresh cancel state: cleanup callbacks registered last round must not affect this one
    m_cancelState = std::make_shared<CancelToken::State>();
    m_round = 0;
    m_attempt = 0;
    m_overflowRecoveries = 0;
    m_truncationRetries = 0;
    m_largeRewriteRetries = 0;
    m_convergeRequested = false;
    m_taskConvergeRequested = false;
    m_finalizing = false;
    m_budgetPending = false;
    m_budgetReason.clear();
    m_budgetExtensions = 0;
    m_redundantRounds = 0;
    m_roundHadFreshResult = false;
    m_roundNudgeStage = 0;
    m_tokenNudgeStage = 0;
    m_repeatCounts.clear();
    m_readLineTotals.clear();
    m_readCallCounts.clear();
    m_pinnedReadIdsByPath.clear();
    m_pinnedReadBytesByPath.clear();
    m_pinnedReadBytesById.clear();
    m_pinnedReadCallIds.clear();
    m_pinnedReadPathOrder.clear();
    m_pinnedReadTotalBytes = 0;
    m_readEvidence.clear();
    m_readEvidenceOrder.clear();
    m_readEvidenceBytes = 0;
    m_repeatOwner.clear();
    m_seenRepeatKeys.clear();
    m_seenCallRounds.clear();
    m_seenTargetRounds.clear();
    m_seenReadRanges.clear();
    m_duplicateCalls = 0;
    m_duplicateBytes = 0;
    m_commandBytes = 0;
    m_repeatedTargetCalls = 0;
    m_repeatedTargetBytes = 0;
    m_overlapReadBytes = 0;
    m_repeatNoticePending = false;
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    m_approvalPauseDepth = 0;
    m_suppressStagedCommit = false;
    m_finalizePending = false;
    m_finalizeReason.clear();
    m_toolBatchActive = false;
    m_suspendReason.clear();
    m_limitStopReason.clear();
    m_parentRunId.clear();
    // Plan / todo belong to the previous run: a new response starts empty and the model registers them again.
    m_plan = QJsonArray();
    m_todo = QJsonArray();
    // C1 state also resets per run; goal is extracted from the first user message before sendNext.
    m_goal.clear();
    m_changedFiles = QJsonArray();
    m_verified = QJsonArray();
    m_failures = QJsonArray();
    m_compactions = QJsonArray();
    m_lastCompactRound = 0;
    m_lastSummaryRound = 0;
    m_summaryMode = false;
    m_summaryMessages = QJsonArray();
    m_compactRanges.clear();
    m_compactDigestLines.clear();
    m_taskId.clear();
    m_runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_runStartedAt = QDateTime::currentDateTimeUtc();
    m_retry->stop();
    m_idleTimer->stop();
    m_pendingCalls = QJsonArray();
    m_nextCallIndex = 0;
    m_usagePromptTokens = 0;
    m_usageCompletionTokens = 0;
    m_usageTotalTokens = 0;
    m_usageCachedTokens = 0;
    m_roundUsage = QJsonArray();
    m_toolCallCount = 0;
    resetStreamState();
    // The cache lives only within one response: files may have changed in between, so it is not reused across questions
    invalidateToolCache();
    m_runTimer.start();
    m_activeAccumMs = 0;
    m_activeTimer.start();
    m_totalRemainingMs = m_totalTimeoutMs;
    m_totalTimeout->start(m_totalTimeoutMs);
    qCInfo(lcAgent,
           "event=start tools=%d max_rounds=%d soft_rounds=%d token_budget=%lld "
           "timeout_s=%d messages=%d",
           int(m_tools.size()), m_maxRounds, m_softRounds,
           static_cast<long long>(m_maxPromptTokens), m_timeoutSec, int(m_messages.size()));
    captureGoal();
    sendNext();
}

void AgentLoop::cancel()
{
    if (!m_active)
        return;
    m_cancelled = true;
    m_active = false;
    m_summaryMode = false;
    m_summaryMessages = QJsonArray();
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    m_budgetPending = false;
    m_budgetReason.clear();
    m_timeout->stop();
    m_idleTimer->stop();
    m_totalTimeout->stop();
    m_retry->stop();
    resetStreamState();
    m_pendingCalls = QJsonArray();
    m_nextCallIndex = 0;
    fireCancel();
    qCInfo(lcAgent, "event=cancel round=%d attempt=%d", m_round, m_attempt);
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

void AgentLoop::pauseActiveTime()
{
    if (m_activeTimer.isValid()) {
        m_activeAccumMs += m_activeTimer.elapsed();
        m_activeTimer.invalidate();
    }
    // Total duration is charged only for time actually worked: on pause remember the remaining
    // allowance and continue from there after resuming
    if (m_totalTimeout->isActive()) {
        m_totalRemainingMs = qMax(0, m_totalTimeout->remainingTime());
        m_totalTimeout->stop();
    }
}

void AgentLoop::resumeActiveTime(bool extendTotal)
{
    if (!m_activeTimer.isValid())
        m_activeTimer.start();
    if (extendTotal)
        m_totalRemainingMs = m_totalTimeoutMs;
    if (m_totalRemainingMs > 0)
        m_totalTimeout->start(static_cast<int>(m_totalRemainingMs));
}

void AgentLoop::pauseForApproval()
{
    if (!m_active || m_cancelled)
        return;
    if (m_approvalPauseDepth++ == 0)
        pauseActiveTime();
}

void AgentLoop::resumeAfterApproval()
{
    if (m_approvalPauseDepth <= 0)
        return;
    if (--m_approvalPauseDepth == 0 && m_active && !m_cancelled)
        resumeActiveTime(false);
}

void AgentLoop::suspend(const QString &reason)
{
    if (!m_active || m_cancelled)
        return;
    m_suspendReason = reason;
    writeRunState(QStringLiteral("suspended"), reason);
    qCWarning(lcAgent, "event=run_suspend run_id=%s round=%d reason=%s",
              qUtf8Printable(m_runId), m_round, qUtf8Printable(reason));
}

bool AgentLoop::resumeFrom(const RunRecord &record, const QString &instruction)
{
    if (m_active || m_cancelled)
        return false;
    if (record.history.isEmpty())
        return false;

    m_cancelled = false;
    m_active = true;
    m_cancelState = std::make_shared<CancelToken::State>();
    m_round = qMax(0, record.round);
    m_attempt = 0;
    m_overflowRecoveries = 0;
    m_truncationRetries = 0;
    m_largeRewriteRetries = 0;
    m_convergeRequested = false;
    m_taskConvergeRequested = false;
    m_finalizing = false;
    m_budgetPending = false;
    m_budgetReason.clear();
    m_budgetExtensions = 0;
    m_redundantRounds = 0;
    m_roundHadFreshResult = false;
    m_roundNudgeStage = 0;
    m_tokenNudgeStage = 0;
    m_repeatCounts.clear();
    m_readLineTotals.clear();
    m_readCallCounts.clear();
    m_pinnedReadIdsByPath.clear();
    m_pinnedReadBytesByPath.clear();
    m_pinnedReadBytesById.clear();
    m_pinnedReadCallIds.clear();
    m_pinnedReadPathOrder.clear();
    m_pinnedReadTotalBytes = 0;
    m_readEvidence.clear();
    m_readEvidenceOrder.clear();
    m_readEvidenceBytes = 0;
    m_repeatOwner.clear();
    m_seenRepeatKeys.clear();
    m_seenCallRounds.clear();
    m_duplicateCalls = 0;
    m_duplicateBytes = 0;
    m_commandBytes = 0;
    m_seenTargetRounds.clear();
    m_seenReadRanges.clear();
    m_repeatedTargetCalls = 0;
    m_repeatedTargetBytes = 0;
    m_overlapReadBytes = 0;
    m_repeatNoticePending = false;
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    m_approvalPauseDepth = 0;
    m_suppressStagedCommit = false;
    m_finalizePending = false;
    m_finalizeReason.clear();
    m_toolBatchActive = false;
    m_suspendReason.clear();
    m_limitStopReason.clear();
    m_pendingCalls = QJsonArray();
    m_nextCallIndex = 0;
    m_usagePromptTokens = int(record.promptTokens);
    m_usageCompletionTokens = int(record.completionTokens);
    m_usageTotalTokens = m_usagePromptTokens + m_usageCompletionTokens;
    m_usageCachedTokens = 0;
    m_roundUsage = record.roundUsage;
    m_toolCallCount = int(record.toolCalls);

    m_taskId = record.taskId;
    m_plan = record.plan;
    m_todo = record.todo;
    m_goal = record.goal;
    m_changedFiles = record.changedFiles;
    m_verified = record.verified;
    m_failures = record.failures;
    m_compactions = record.compactions;
    m_lastCompactRound = 0;
    m_lastSummaryRound = 0;
    m_summaryMode = false;
    m_summaryMessages = QJsonArray();
    m_compactRanges.clear();
    m_compactDigestLines.clear();
    // Old snapshots may lack task_id: create one when there is a plan/todo, and later runs reuse it.
    if (m_taskId.isEmpty() && (!m_plan.isEmpty() || !m_todo.isEmpty()))
        m_taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_sessionId = record.sessionId;
    m_parentRunId = record.runId;
    m_runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_runStartedAt = QDateTime::currentDateTimeUtc();

    m_messages = record.history;
    captureGoal();
    QString prompt =
        instruction.trimmed().isEmpty()
            ? tr("Continue the unfinished task: verify current progress and existing evidence"
                 " first, then keep going; do not redo completed work.")
            : instruction;
    // Plan/todo is structured progress inherited from the last run: put it in the resume prompt so
    // the model does not have to replan.
    const QString progress = taskStatePromptText(m_taskId, m_plan, m_todo);
    if (!progress.isEmpty()) {
        if (!prompt.trimmed().isEmpty())
            prompt += QStringLiteral("\n\n");
        prompt += progress;
    }
    m_messages.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                  {QStringLiteral("content"), prompt}});

    resetStreamState();
    invalidateToolCache();
    m_retry->stop();
    m_idleTimer->stop();
    m_runTimer.start();
    m_activeAccumMs = 0;
    m_activeTimer.start();
    m_totalRemainingMs = m_totalTimeoutMs;
    m_totalTimeout->start(m_totalTimeoutMs);
    qCInfo(lcAgent, "event=resume run_id=%s parent=%s round=%d messages=%d",
           qUtf8Printable(m_runId), qUtf8Printable(record.runId), m_round,
           int(m_messages.size()));
    writeRunState(QStringLiteral("running"), QStringLiteral("resume"));
    sendNext();
    return true;
}

void AgentLoop::extendTaskBudget(qint64 promptTokens, int rounds, qint64 activeMs)
{
    if (m_taskBudget.maxPromptTokens > 0)
        m_taskBudget.maxPromptTokens += qMax<qint64>(0, promptTokens);
    if (m_taskBudget.maxRounds > 0)
        m_taskBudget.maxRounds += qMax(0, rounds);
    if (m_taskBudget.maxActiveMs > 0)
        m_taskBudget.maxActiveMs += qMax<qint64>(0, activeMs);
}

void AgentLoop::writeRunState(const QString &status, const QString &reason)
{
    if (!m_runStore || m_runId.isEmpty())
        return;

    RunRecord record;
    record.runId = m_runId;
    record.taskId = m_taskId;
    record.parentRunId = m_parentRunId;
    record.projectRoot = m_runStore->projectRoot();
    record.sessionId = m_sessionId;
    record.providerId = m_providerId;
    record.status = status;
    record.reason = reason;
    record.startedAt = m_runStartedAt;
    record.updatedAt = QDateTime::currentDateTimeUtc();
    record.round = m_round;
    record.history = resumableHistory(m_messages);
    record.messageCount = record.history.size();
    record.activeMs = activeElapsedMs();
    record.wallMs = m_runTimer.isValid() ? m_runTimer.elapsed() : 0;
    record.promptTokens = m_usagePromptTokens;
    record.completionTokens = m_usageCompletionTokens;
    record.cachedTokens = m_usageCachedTokens;
    record.roundUsage = m_roundUsage;
    record.toolCalls = m_toolCallCount;
    record.duplicateCalls = m_duplicateCalls;
    record.duplicateBytes = m_duplicateBytes;
    record.commandBytes = m_commandBytes;
    record.repeatedTargetCalls = m_repeatedTargetCalls;
    record.repeatedTargetBytes = m_repeatedTargetBytes;
    record.overlapReadBytes = m_overlapReadBytes;
    record.plan = m_plan;
    record.todo = m_todo;
    record.goal = m_goal;
    record.changedFiles = m_changedFiles;
    record.verified = m_verified;
    record.failures = m_failures;
    record.compactions = m_compactions;
    if (m_runStateAugment)
        m_runStateAugment(record);

    QString error;
    if (!m_runStore->save(record, &error)) {
        qCWarning(lcAgent, "event=run_state_failed status=%s run_id=%s error=%s",
                  qUtf8Printable(status), qUtf8Printable(m_runId), qUtf8Printable(error));
        return;
    }
    qCInfo(lcAgent, "event=run_state status=%s run_id=%s round=%d",
           qUtf8Printable(status), qUtf8Printable(m_runId), m_round);
}

qint64 AgentLoop::activeElapsedMs() const
{
    return m_activeAccumMs + (m_activeTimer.isValid() ? m_activeTimer.elapsed() : 0);
}

void AgentLoop::invalidateToolCache(const QString &changedPath)
{
    // Any write can change what read-only tools return; identical-call dedup must not keep
    // reusing old results across writes. Duplicate statistics are whole-round cost and are not
    // reset with the cache.
    m_repeatOwner.clear();
    m_seenRepeatKeys.clear();
    // Semantic duplicates are only waste while files are unchanged; any write allows
    // querying the same target again.
    m_seenTargetRounds.clear();
    m_seenReadRanges.clear();
    if (changedPath.isEmpty()) {
        m_toolCache.clear();
        m_toolCacheBytes = 0;
        return;
    }

    const QString normalized = QDir::fromNativeSeparators(QDir::cleanPath(changedPath));
    for (auto it = m_toolCache.begin(); it != m_toolCache.end();) {
        const CachedToolResult &entry = it.value();
        // Project-wide results (empty path) can go stale after any write; a read keyed by path
        // only needs re-reading if that file changed or the file lies under the modified
        // directory, while other files' cache stays usable.
        const bool projectWide = entry.path.isEmpty();
        const bool sameFile = entry.path == normalized;
        const bool underChangedPath = !entry.path.isEmpty()
            && normalized.startsWith(entry.path + QLatin1Char('/'));
        if (projectWide || sameFile || underChangedPath) {
            m_toolCacheBytes -= entry.bytes;
            it = m_toolCache.erase(it);
        } else {
            ++it;
        }
    }
}

void AgentLoop::resolveTlsTrust(bool accepted)
{
    if (!m_awaitingTrust)
        return;
    m_awaitingTrust = false;

    if (!accepted) {
        fail(tr("Canceled: the certificate fingerprint of the first connection was not trusted,"
                " so the request was not sent."));
        return;
    }

    m_tlsPinHost = m_pendingTrustHost;
    m_tlsPins = TlsPolicy::appendPin(m_tlsPins, m_pendingTrustPin);
    TlsPolicy::logPinEvent(QStringLiteral("learned"), m_pendingTrustHost, m_tlsPins,
                           m_pendingTrustPin, m_pendingTrustCertificate);
    emit tlsPinLearned(m_pendingTrustHost, m_pendingTrustPin, m_pendingTrustCertificate);

    // Time spent on user confirmation is not charged to the response's total duration
    resumeActiveTime(false);
    m_attempt = 0;
    postRound();
}

void AgentLoop::resolveTlsPinUpdate(bool accepted)
{
    if (!m_awaitingPinUpdate)
        return;
    m_awaitingPinUpdate = false;

    if (!accepted) {
        TlsPolicy::logPinEvent(QStringLiteral("rejected"), m_pendingPinHost, m_tlsPins,
                               m_pendingPinActual, m_pendingPinCertificate);
        fail(tr("Aborted: the certificate fingerprint was not updated, so this request was not"
                " sent."));
        return;
    }

    m_tlsPins = TlsPolicy::appendPin(m_tlsPins, m_pendingPinActual);
    m_tlsPinHost = m_pendingPinHost;
    TlsPolicy::logPinEvent(QStringLiteral("updated"), m_pendingPinHost, m_tlsPins,
                           m_pendingPinActual, m_pendingPinCertificate);
    // The caller persists the pin set based on this; shares one signal with first-time learning
    emit tlsPinLearned(m_pendingPinHost, m_pendingPinActual, m_pendingPinCertificate);

    // Confirmation time is not charged to the total duration; a resend does not consume a retry
    resumeActiveTime(false);
    m_attempt = 0;
    postRound();
}

void AgentLoop::sendNext()
{
    if (!m_active || m_cancelled)
        return;

    // Wall-clock gate: a budget dialog may stay open for a long time (active timing is paused),
    // but one response cannot grow forever. Past the limit, start no new investigation and let
    // the model wrap up from existing results.
    if (m_runTimer.isValid() && m_runTimer.elapsed() >= kMaxWallTimeMs) {
        qCWarning(lcAgent, "event=wall_limit round=%d wall_ms=%lld", m_round,
                  static_cast<long long>(m_runTimer.elapsed()));
        requestFinalAnswer(tr("This answer has been running for %1 hours (including time spent waiting for"
                              " confirmation); wrapping up with the results so far")
                               .arg(kMaxWallTimeMs / 3600000));
        return;
    }

    // Task daily budget: accumulated across runs and checked before the fixed per-response
    // gates. Those gates stay as a run-level safeguard, while this makes several runs in one
    // day share an overall allowance.
    // Active time counts only real work; approval waits are not charged to the task budget.
    if (m_taskBudget.maxActiveMs > 0
        && m_taskBudget.usedActiveMs + activeElapsedMs() >= m_taskBudget.maxActiveMs) {
        qCWarning(lcAgent, "event=task_active_budget used_ms=%lld max_ms=%lld",
                  static_cast<long long>(m_taskBudget.usedActiveMs + activeElapsedMs()),
                  static_cast<long long>(m_taskBudget.maxActiveMs));
        requestBudgetDecision(
            tr("The daily active-time limit has been reached (%1 minutes)").arg(m_taskBudget.maxActiveMs / 60000));
        return;
    }
    if (m_taskBudget.maxRounds > 0
        && m_taskBudget.usedRounds + m_round >= m_taskBudget.maxRounds) {
        qCWarning(lcAgent, "event=task_round_budget used=%d max=%d",
                  m_taskBudget.usedRounds + m_round, m_taskBudget.maxRounds);
        requestBudgetDecision(
            tr("The daily tool-call round limit has been reached (%1 rounds)").arg(m_taskBudget.maxRounds));
        return;
    }
    if (m_taskBudget.maxPromptTokens > 0 && !m_finalizing) {
        const qint64 used = m_taskBudget.usedPromptTokens + m_usagePromptTokens;
        const qint64 estimated = used + estimateContextTokens(true);
        if (estimated > m_taskBudget.maxPromptTokens) {
            qCWarning(lcAgent,
                      "event=task_token_budget used=%lld estimated=%lld max=%lld round=%d",
                      static_cast<long long>(used), static_cast<long long>(estimated),
                      static_cast<long long>(m_taskBudget.maxPromptTokens), m_round);
            requestBudgetDecision(
                tr("Insufficient daily input-token budget (used %1 / %2; estimated %3 this round)")
                    .arg(used)
                    .arg(m_taskBudget.maxPromptTokens)
                    .arg(estimated));
            return;
        }
        // The pre-send estimate is already close to the limit: nudge the model to converge so it
        // does not hit the limit again next round.
        if (!m_taskConvergeRequested && used * 10 >= m_taskBudget.maxPromptTokens * 9) {
            m_taskConvergeRequested = true;
            m_messages.append(QJsonObject{
                {QStringLiteral("role"), QStringLiteral("user")},
                {QStringLiteral("content"),
                 QStringLiteral("Task daily budget notice: this task has used %1 of %2 input "
                                "tokens today. Stop starting new investigations, finish the "
                                "current work, verify it if possible, and write a concise final "
                                "answer with what remains.")
                     .arg(used)
                     .arg(m_taskBudget.maxPromptTokens)}});
            qCInfo(lcAgent, "event=task_soft_token_limit used=%lld max=%lld",
                   static_cast<long long>(used),
                   static_cast<long long>(m_taskBudget.maxPromptTokens));
            emit status(tr("Over 90% of the daily input-token budget is used; asking the model to converge"));
        }
    }

    // Budget checks run before the increment: the wrap-up request consumes no round and does not
    // alter the round statistics already recorded. Rounds and tokens are both hard budgets; once
    // reached, the user decides whether to continue or wrap up, and with no answer it wraps up alone.
    if (m_round >= m_maxRounds) {
        qCWarning(lcAgent, "event=round_limit round=%d max=%d", m_round, m_maxRounds);
        requestBudgetDecision(tr("The tool call round limit has been reached (%1 rounds)").arg(m_maxRounds));
        return;
    }
    if (m_maxPromptTokens > 0 && m_usagePromptTokens >= m_maxPromptTokens) {
        qCWarning(lcAgent, "event=token_budget round=%d prompt_tokens=%d budget=%lld", m_round,
                  m_usagePromptTokens, static_cast<long long>(m_maxPromptTokens));
        requestBudgetDecision(
            tr("This answer has used up its input token budget (%1)").arg(m_maxPromptTokens));
        return;
    }

    ++m_round;

    // Soft limit: inject a convergence nudge once; only if the model keeps calling tools do we hit the hard limit
    if (m_round > m_softRounds && !m_convergeRequested) {
        m_convergeRequested = true;
        m_messages.append(QJsonObject{
            {QStringLiteral("role"), QStringLiteral("user")},
            {QStringLiteral("content"),
             QStringLiteral("Tool budget notice: this answer has used %1 of at most %2 tool "
                            "rounds. Stop starting new investigations. Finish the current fix, "
                            "verify it if possible, and write the final answer: what changed, "
                            "which files were touched, how it was verified, and what remains.")
                 .arg(m_round - 1)
                 .arg(m_maxRounds)}});
        qCInfo(lcAgent, "event=soft_round_limit round=%d max=%d", m_round, m_maxRounds);
        emit status(tr("Tool call rounds are close to the limit; asking the model to converge and"
                       " conclude"));
    }

    maybeNudgeConvergence();

    m_attempt = 0;
    postRound();
}

void AgentLoop::maybeNudgeConvergence()
{
    if (m_convergeRequested || m_finalizing)
        return;

    // Round stages: 12/24/36/48, one nudge each.
    static constexpr int kRoundStages[] = {12, 24, 36, 48};
    constexpr int kRoundStageCount = int(sizeof(kRoundStages) / sizeof(kRoundStages[0]));
    if (m_roundNudgeStage < kRoundStageCount && m_round >= kRoundStages[m_roundNudgeStage]) {
        ++m_roundNudgeStage;
        m_messages.append(QJsonObject{
            {QStringLiteral("role"), QStringLiteral("user")},
            {QStringLiteral("content"),
             QStringLiteral("Efficiency checkpoint: %1 tool rounds used, %2/%3 input tokens "
                            "consumed. Every round resends the full conversation. If the evidence "
                            "already answers the question, write the final answer now. If not, "
                            "state exactly what is missing, batch independent calls in one turn, "
                            "and do not re-run commands whose result you already have.")
                 .arg(m_round)
                 .arg(m_usagePromptTokens)
                 .arg(m_maxPromptTokens > 0 ? QString::number(m_maxPromptTokens)
                                            : QStringLiteral("unlimited"))}});
        qCInfo(lcAgent, "event=convergence_nudge round=%d stage=%d used=%d budget=%lld",
              m_round, m_roundNudgeStage, m_usagePromptTokens, m_maxPromptTokens);
        emit status(tr("Used %1 tool-call rounds; prompting the model to assess whether it can answer"
                       " now").arg(m_round));
        return;
    }

    // Token stages: 25/50/75/90%, one nudge each, so the model wraps up before nearing the hard budget.
    if (m_maxPromptTokens <= 0 || m_tokenNudgeStage >= 4)
        return;
    static constexpr int kTokenStages[] = {25, 50, 75, 90};
    if (m_usagePromptTokens * 100 < m_maxPromptTokens * kTokenStages[m_tokenNudgeStage])
        return;
    ++m_tokenNudgeStage;
    const int percent = kTokenStages[m_tokenNudgeStage - 1];
    m_messages.append(QJsonObject{
        {QStringLiteral("role"), QStringLiteral("user")},
        {QStringLiteral("content"),
         QStringLiteral("Budget checkpoint: %1/%2 input tokens (%3%) already used. The hard "
                        "limit stops the answer without a conclusion. Produce a usable answer "
                        "now, or state the single blocking unknown and the next concrete check.")
             .arg(m_usagePromptTokens)
             .arg(m_maxPromptTokens)
             .arg(percent)}});
    qCInfo(lcAgent, "event=token_convergence_nudge round=%d percent=%d used=%d budget=%lld",
          m_round, percent, m_usagePromptTokens, m_maxPromptTokens);
    emit status(tr("This answer has used %1% of the input budget; prompting the model to converge").arg(percent));
}

void AgentLoop::requestBudgetDecision(const QString &reason)
{
    if (!m_active || m_cancelled || m_budgetPending || m_finalizing)
        return;

    // Running out of budget is always the user's call: even past the recommended number of
    // extensions, the program no longer wraps up on its own.
    m_budgetPending = true;
    m_budgetReason = reason;
    // Pause all timers while the user decides: the dialog may stay open long and must not count against the limit
    m_timeout->stop();
    m_idleTimer->stop();
    pauseActiveTime();
    m_retry->stop();

    // With no receiver (probes, UI-less calls) waiting is pointless, so treat it as "stop and wrap up"
    static const QMetaMethod budgetSignal =
        QMetaMethod::fromSignal(&AgentLoop::budgetLimitReached);
    if (!isSignalConnected(budgetSignal)) {
        m_budgetPending = false;
        m_budgetReason.clear();
        resumeActiveTime(true); // the wrap-up answer needs the full time limit
        qCInfo(lcAgent, "event=budget_auto_finalize round=%d reason=%s", m_round,
               qUtf8Printable(reason));
        requestFinalAnswer(reason);
        return;
    }

    qCInfo(lcAgent, "event=budget_prompt round=%d prompt_tokens=%d reason=%s", m_round,
           m_usagePromptTokens, qUtf8Printable(reason));
    emit status(tr("The call budget has been reached; waiting for confirmation to continue"));
    emit budgetLimitReached(reason, m_round, m_usagePromptTokens, m_budgetExtensions,
                            kMaxBudgetExtensions);
}

void AgentLoop::resolveBudget(bool continueAnswer)
{
    if (!m_budgetPending)
        return; // already cancelled or answered twice
    m_budgetPending = false;
    const QString reason = m_budgetReason;
    m_budgetReason.clear();
    if (!m_active || m_cancelled)
        return;

    // User chose to stop: produce the wrap-up answer under the original budget
    if (!continueAnswer) {
        // Stop triggered by the token gate: record the raised budget in the task so the next round
        // reuses it, instead of dropping back to 400k right after the user extended it.
        if (m_maxPromptTokens > 0 && m_usagePromptTokens >= m_maxPromptTokens)
            emit budgetExhausted(m_maxPromptTokens);
        resumeActiveTime(true); // the wrap-up answer needs the full time limit
        requestFinalAnswer(reason);
        return;
    }

    // User chose to continue: add budget and allow the convergence nudge once more.
    // No hard cap on extensions: whether to continue is the user's call, and cost control belongs
    // to the task-level budget and the user.
    ++m_budgetExtensions;
    const int extraRounds = qMax(kBudgetMinExtraRounds, m_maxRounds / 2);
    m_maxRounds += extraRounds;
    m_softRounds = qMax(1, m_maxRounds * 5 / 8);
    if (m_maxPromptTokens > 0)
        m_maxPromptTokens += kBudgetExtraPromptTokens;
    m_convergeRequested = false;
    m_taskConvergeRequested = false; // task quota extended: allow one more nudge within the extended quota
    m_redundantRounds = 0;
    m_attempt = 0;
    resumeActiveTime(true); // the user explicitly extended the budget, so grant the full time again
    qCInfo(lcAgent, "event=budget_extended round=%d max_rounds=%d token_budget=%lld", m_round,
           m_maxRounds, static_cast<long long>(m_maxPromptTokens));
    emit status(tr("Budget extended (+%1 rounds); continuing").arg(extraRounds));
    sendNext();
}

void AgentLoop::requestFinalAnswer(const QString &reason)
{
    if (!m_active || m_cancelled)
        return;

    // Once wrapping up, budget confirmations are no longer accepted (the dialog may still be open,
    // and later choices must be ignored)
    m_budgetPending = false;
    m_budgetReason.clear();
    // Remember why the limit was hit: after the wrap-up answer the snapshot is saved as suspended
    // so --resume can continue.
    if (!reason.isEmpty())
        m_limitStopReason = reason;

    // Already wrapping up: the wrap-up request cannot continue either, so keep what is shown and end normally
    if (m_finalizing) {
        finishWithNote(tr("The budget limit (%1) was reached and no closing summary could be generated.").arg(reason));
        return;
    }

    m_finalizing = true;
    m_attempt = 0;
    // Tell the model explicitly that the budget is exhausted; postRound() also drops the tools field
    m_messages.append(QJsonObject{
        {QStringLiteral("role"), QStringLiteral("user")},
        {QStringLiteral("content"),
         QStringLiteral("Runtime budget reached: %1. Do not call any more tools. Reply now with "
                        "a concise final answer based on the results already collected: what was "
                        "completed, which files were changed, how it was verified, and what is "
                        "still pending. If the work is incomplete, state exactly what remains.")
             .arg(reason)}});
    qCWarning(lcAgent, "event=budget_finalize round=%d prompt_tokens=%d reason=%s", m_round,
              m_usagePromptTokens, qUtf8Printable(reason));
    // Leave a visible boundary note in the body, so exhausting the budget does not look like a normal finish
    emit chunk(tr("\n\n> Run budget reached (%1). The following is the automatic wrap-up note.\n\n").arg(reason));
    emit status(tr("Run budget reached; generating a wrap-up answer…"));
    postRound();
}

void AgentLoop::finishWithNote(const QString &note)
{
    if (!m_active || m_cancelled)
        return;

    if (!note.isEmpty()) {
        if (!m_streamText.isEmpty() && !m_streamText.endsWith(QLatin1Char('\n')))
            emit chunk(QStringLiteral("\n\n"));
        emit chunk(note);
    }
    qCInfo(lcAgent, "event=finish_budget round=%d note_bytes=%lld", m_round,
           static_cast<long long>(note.toUtf8().size()));

    m_active = false;
    const bool resumable = m_suppressStagedCommit || !m_limitStopReason.isEmpty();
    const QString reason = resumable
        ? (m_suppressStagedCommit
               ? (m_suspendReason.isEmpty() ? note : m_suspendReason)
               : m_limitStopReason)
        : QString();
    writeRunState(resumable ? QStringLiteral("suspended") : QStringLiteral("finished"), reason);
    m_timeout->stop();
    m_idleTimer->stop();
    m_totalTimeout->stop();
    m_retry->stop();
    m_budgetPending = false;
    m_budgetReason.clear();
    m_pendingCalls = QJsonArray();
    m_nextCallIndex = 0;
    m_toolBatchActive = false;
    m_finalizePending = false;
    m_finalizeReason.clear();
    m_approvalPauseDepth = 0;
    reportUsage();
    emit finished();
}

// Input-side budget in tokens. Output headroom and safety margins are all computed by
// TokenBudget, so budget and estimation share one unit and no longer go through a "bytes / 3.2"
// conversion.
qint64 AgentLoop::contextBudgetTokens(bool aggressive) const
{
    return usableInputTokens(m_contextTokens, aggressive);
}

qint64 AgentLoop::estimateContextTokens(bool includeTools) const
{
    qint64 total = 3; // fixed overhead such as the reply primer
    for (const QJsonValue &value : m_messages)
        total += estimateMessageTokens(value.toObject(), m_tokenEstimator);
    // Tool schemas take input window space too; the wrap-up request sends no tools, so exclude them from the estimate
    if (includeTools) {
        for (const Tool &tool : m_tools) {
            total += m_tokenEstimator.estimate(tool.name);
            total += m_tokenEstimator.estimate(tool.description);
            total += m_tokenEstimator.estimateUtf8(compactJson(tool.parameters));
        }
    }
    return total;
}

bool AgentLoop::stubOldToolResults(qint64 toolBudget, int keepNewest)
{
    QVector<AgedRead> agedReads;
    const bool stubbed = stubToolResultsToBudget(&m_messages, toolBudget, keepNewest,
                                                m_tokenEstimator, m_pinnedReadCallIds,
                                                &agedReads) > 0;
    for (const AgedRead &read : agedReads)
        emit readCoverageDropped(read.path, read.ranges);
    return stubbed;
}

bool AgentLoop::dropOldToolRounds(int keepRounds)
{
    // Group by "assistant(tool_calls) + the tool results that follow"
    struct Round
    {
        int begin = 0;
        int end = 0;
        bool keep = false; // plan/todo is structured resume state and is not dropped with history
    };
    QVector<Round> groups;
    for (int i = 0; i < m_messages.size(); ++i) {
        const QJsonObject message = m_messages.at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("assistant")
            || message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            continue;
        Round round;
        round.begin = i;
        for (const QJsonValue &call : message.value(QStringLiteral("tool_calls")).toArray()) {
            if (call.toObject()
                    .value(QStringLiteral("function"))
                    .toObject()
                    .value(QStringLiteral("name"))
                    .toString()
                == QLatin1String("update_task_state"))
                round.keep = true;
        }
        int end = i;
        while (end + 1 < m_messages.size()
               && m_messages.at(end + 1).toObject().value(QStringLiteral("role")).toString()
                      == QLatin1String("tool"))
            ++end;
        round.end = end;
        groups.append(round);
        i = end;
    }

    const int oldestKept = qMax(0, groups.size() - keepRounds);
    QVector<int> removable;
    for (int g = 0; g < oldestKept; ++g) {
        if (!groups.at(g).keep)
            removable.append(g);
    }
    if (removable.isEmpty())
        return false;

    // Delete in reverse order so indexes stay valid
    for (int i = removable.size() - 1; i >= 0; --i) {
        const Round &round = groups.at(removable.at(i));
        for (int k = round.end; k >= round.begin; --k)
            m_messages.removeAt(k);
    }
    qCInfo(lcAgent, "event=context_drop_rounds round=%d dropped=%d", m_round,
           int(removable.size()));
    return true;
}

bool AgentLoop::summarizeOldHistory(int keepMessages)
{
    // The first system message carries the "history was trimmed" notice. Some compatible
    // endpoints accept only one system message, so unlike an earlier implementation no second
    // system can be inserted at index 1.
    static const QString notice =
        QStringLiteral("Earlier conversation was trimmed to fit the model context window. "
                       "Ask the user to repeat a detail if it is still needed.");

    int removed = 0;
    // Keep only the first system message; ordinary history is compacted from index 1
    while (m_messages.size() > keepMessages + 1) {
        const int index = 1;
        if (index >= m_messages.size() - 1)
            break;
        const QJsonObject message = m_messages.at(index).toObject();
        const QString role = message.value(QStringLiteral("role")).toString();
        // Tool rounds are grouped and left to the previous step; compact only ordinary user/assistant history
        if (role != QLatin1String("user") && role != QLatin1String("assistant"))
            break;
        if (!message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            break;
        m_messages.removeAt(index);
        ++removed;
    }
    if (removed == 0)
        return false;

    QJsonObject first = m_messages.isEmpty() ? QJsonObject()
                                             : m_messages.first().toObject();
    if (first.value(QStringLiteral("role")).toString() == QLatin1String("system")) {
        const QString content = first.value(QStringLiteral("content")).toString();
        if (!content.contains(notice)) {
            first.insert(QStringLiteral("content"),
                         content.isEmpty() ? notice : content + QStringLiteral("\n\n") + notice);
            m_messages.replace(0, first);
        }
    } else {
        // No system message (should not happen): prepend one, still keeping a single system
        m_messages.prepend(QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                       {QStringLiteral("content"), notice}});
    }
    qCInfo(lcAgent, "event=context_summarize round=%d removed=%d", m_round, removed);
    return true;
}

// ---- C1 rolling compaction ----

void AgentLoop::captureGoal()
{
    if (!m_goal.isEmpty())
        return;
    for (const QJsonValue &value : m_messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("user"))
            continue;
        const QString text = message.value(QStringLiteral("content")).toString().simplified();
        if (text.isEmpty())
            continue;
        m_goal = text.left(200);
        return;
    }
}

bool AgentLoop::rollingCompactionDue() const
{
    if (m_finalizing || m_summaryMode)
        return false;
    // For eval A/B comparison only: disables rolling compaction while leaving budget trimming and aging untouched.
    if (qEnvironmentVariableIsSet("HANDHAMMER_DISABLE_ROLLING_COMPACTION"))
        return false;
    int toolRounds = 0;
    for (const QJsonValue &value : m_messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("role")).toString() == QLatin1String("assistant")
            && !message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            ++toolRounds;
    }
    if (toolRounds < kCompactMinToolRounds)
        return false;

    const int gap = m_round - m_lastCompactRound;
    const qint64 budget = contextBudgetTokens(false);
    if (budget <= 0)
        return false;
    const qint64 estimated = estimateContextTokens(true);
    // Compact first under high pressure, so budget trimming does not delete history rounds down
    // below the minimum compaction size.
    if (gap >= kCompactUrgentMinRoundGap
        && estimated * 100 >= budget * kCompactUrgentContextPercent)
        return true;
    if (gap < kCompactMinRoundGap)
        return false;
    if (estimated * 100 >= budget * kCompactContextPercent)
        return true;
    return gap >= kCompactFallbackRoundGap
        && estimated * 100 >= budget * kCompactFallbackContextPercent;
}

bool AgentLoop::prepareRollingSummary(bool withSummary)
{
    if (!rollingCompactionDue())
        return false;

    struct ToolRoundSpan
    {
        int begin = 0;
        int end = 0;
    };
    QVector<ToolRoundSpan> rounds;
    for (int i = 0; i < m_messages.size(); ++i) {
        const QJsonObject message = m_messages.at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("assistant")
            || message.value(QStringLiteral("tool_calls")).toArray().isEmpty())
            continue;
        ToolRoundSpan span;
        span.begin = i;
        int end = i;
        while (end + 1 < m_messages.size()
               && m_messages.at(end + 1).toObject().value(QStringLiteral("role")).toString()
                      == QLatin1String("tool"))
            ++end;
        span.end = end;
        rounds.append(span);
        i = end;
    }
    if (rounds.size() < kCompactMinToolRounds)
        return false;
    const int keepFrom = rounds.at(qMax(0, rounds.size() - kCompactKeepToolRounds)).begin;

    // Build call_id -> tool name, reused by read pinning and the summary.
    QHash<QString, QString> namesByCallId;
    for (const ToolRoundSpan &span : rounds) {
        const QJsonObject assistant = m_messages.at(span.begin).toObject();
        for (const QJsonValue &callValue :
             assistant.value(QStringLiteral("tool_calls")).toArray()) {
            const QJsonObject call = callValue.toObject();
            namesByCallId.insert(call.value(QStringLiteral("id")).toString(),
                                 call.value(QStringLiteral("function"))
                                     .toObject()
                                     .value(QStringLiteral("name"))
                                     .toString());
        }
    }

    // Keep the latest read of each file as pinned evidence: after compaction the raw text is still
    // available for a direct patch, without keeping the whole round (which also holds many stale
    // side-branch tool results and explanations).
    // Content was stored in m_readEvidence at read time, so it survives even if the message was aged
    // into a stub.
    QSet<QString> keptCallIds;
    for (const ToolRoundSpan &span : rounds) {
        if (span.begin < keepFrom)
            continue;
        for (int k = span.begin + 1; k <= span.end; ++k)
            keptCallIds.insert(
                m_messages.at(k).toObject().value(QStringLiteral("tool_call_id")).toString());
    }
    m_pinnedEvidence.clear();
    {
        // The evidence block scales with the window: in a small window it takes at most 20% of the
        // usable budget, so pinned content cannot fill the context on its own.
        const qint64 usableTokens = contextBudgetTokens(false);
        const qint64 evidenceCap =
            qMin<qint64>(kPinnedReadTotalBytes, qMax<qint64>(4096, usableTokens * 4 / 5));
        qint64 totalBytes = 0;
        for (int i = m_readEvidenceOrder.size() - 1;
             i >= 0 && m_pinnedEvidence.size() < kCompactKeepReadPaths; --i) {
            const auto it = m_readEvidence.constFind(m_readEvidenceOrder.at(i));
            if (it == m_readEvidence.constEnd())
                continue;
            // Recent rounds are still in context, so no need to duplicate them in the evidence block.
            if (keptCallIds.contains(it->callId))
                continue;
            const qint64 bytes = it->content.size();
            if (bytes > kPinnedReadMaxBytes || totalBytes + bytes > evidenceCap)
                continue;
            totalBytes += bytes;
            m_pinnedEvidence.append(QJsonObject{
                {QStringLiteral("path"), it->path},
                {QStringLiteral("start_line"), it->startLine},
                {QStringLiteral("end_line"), it->endLine},
                {QStringLiteral("content"), it->content}});
        }
    }

    m_compactRanges.clear();
    m_compactDigestLines.clear();
    for (const ToolRoundSpan &span : rounds) {
        // The last few rounds stay verbatim; other whole rounds leave context, and pinned reads move into the evidence block.
        if (span.begin >= keepFrom)
            continue;
        m_compactRanges.append(qMakePair(span.begin, span.end));

        for (int k = span.begin + 1; k <= span.end; ++k) {
            const QJsonObject tool = m_messages.at(k).toObject();
            const QString name =
                namesByCallId.value(tool.value(QStringLiteral("tool_call_id")).toString(),
                                    QStringLiteral("tool"));
            const QJsonObject parsed =
                QJsonDocument::fromJson(tool.value(QStringLiteral("content")).toString().toUtf8())
                    .object();
            const QString outcome = compactToolOutcome(name, parsed);
            if (!outcome.isEmpty())
                m_compactDigestLines.append(QStringLiteral("- %1: %2").arg(name, outcome));
        }
    }
    if (m_compactRanges.isEmpty())
        return false;

    // Keep only the most recent lines: earlier detail is left to the semantic summary, so the
    // deterministic fallback itself stays small.
    qint64 digestTokens = 0;
    QStringList kept;
    for (int i = m_compactDigestLines.size() - 1; i >= 0; --i) {
        const qint64 tokens = m_tokenEstimator.estimate(m_compactDigestLines.at(i));
        if (kept.size() >= kCompactDigestMaxLines
            || digestTokens + tokens > kCompactStateMaxTokens)
            break;
        kept.prepend(m_compactDigestLines.at(i));
        digestTokens += tokens;
    }
    m_compactDigestLines = kept;

    m_compactTokensBefore = int(estimateContextTokens(true));
    m_compactMessagesBefore = int(m_messages.size());
    m_compactToolRounds = int(m_compactRanges.size());

    // Off the summary cycle, compact straight into the deterministic state block without spending a model request.
    if (!withSummary) {
        qCInfo(lcAgent,
               "event=rolling_compact_prepare round=%d ranges=%d digest_lines=%d "
               "tokens_before=%d messages_before=%d",
               m_round, int(m_compactRanges.size()), int(m_compactDigestLines.size()),
               m_compactTokensBefore, m_compactMessagesBefore);
        return true;
    }
    m_lastSummaryRound = m_round;

    // The summary request carries structured input only and no tools: it spawns no new tool round
    // and cannot leak into the UI.
    QString input = QStringLiteral("Task goal: %1\n\n").arg(m_goal);
    if (!m_plan.isEmpty()) {
        QStringList steps;
        for (int i = 0; i < m_plan.size(); ++i)
            steps << QStringLiteral("%1) %2").arg(i + 1).arg(m_plan.at(i).toString());
        input += QStringLiteral("Plan: ") + steps.join(QStringLiteral("; "))
            + QStringLiteral("\n\n");
    }
    if (!m_todo.isEmpty()) {
        QStringList items;
        for (const QJsonValue &value : m_todo) {
            const QJsonObject item = value.toObject();
            items << QStringLiteral("[%1] %2")
                         .arg(item.value(QStringLiteral("status")).toString(),
                              item.value(QStringLiteral("text")).toString());
        }
        input += QStringLiteral("Todo: ") + items.join(QStringLiteral("; "))
            + QStringLiteral("\n\n");
    }
    input += QStringLiteral("Compacted tool outcomes:\n")
        + (m_compactDigestLines.isEmpty() ? QStringLiteral("- (none)")
                                          : m_compactDigestLines.join(QLatin1Char('\n')));

    m_summaryMessages =
        QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                               {QStringLiteral("content"),
                                QStringLiteral("You compress an engineering agent's session log "
                                               "into a handover note for the same agent. Reply "
                                               "with at most 180 words. Preserve: the user goal, "
                                               "decisions already made, files changed, commands "
                                               "run and their results, failures and their causes, "
                                               "and what remains. Do not invent details.")}},
                   QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                               {QStringLiteral("content"), input}}};
    m_summaryMode = true;
    m_attempt = 0;
    qCInfo(lcAgent,
           "event=rolling_summary_start round=%d ranges=%d digest_lines=%d "
           "tokens_before=%d messages_before=%d",
           m_round, int(m_compactRanges.size()), int(m_compactDigestLines.size()),
           m_compactTokensBefore, m_compactMessagesBefore);
    return true;
}

bool AgentLoop::compactHistoryRolling(const QString &semanticSummary)
{
    if (m_compactRanges.isEmpty())
        return false;

    // Read results moved out of context must also drop their read coverage, otherwise a re-read
    // only returns the 「已读过」 stub.
    for (const QPair<int, int> &range : m_compactRanges) {
        for (int i = range.first + 1; i <= range.second; ++i) {
            const QJsonObject tool = m_messages.at(i).toObject();
            const QJsonObject parsed =
                QJsonDocument::fromJson(tool.value(QStringLiteral("content")).toString().toUtf8())
                    .object();
            QVector<AgedRead> reads;
            collectAgedRead(parsed, &reads);
            for (const AgedRead &read : reads)
                emit readCoverageDropped(read.path, read.ranges);
        }
    }

    for (int i = m_compactRanges.size() - 1; i >= 0; --i) {
        const QPair<int, int> &range = m_compactRanges.at(i);
        for (int k = range.second; k >= range.first; --k)
            m_messages.removeAt(k);
    }

    const qint64 tokensAfter = estimateContextTokens(true);
    const int messagesAfter = int(m_messages.size());

    // Prefer the semantic summary; without one fall back to the deterministic digest, keeping
    // failed items as far as possible.
    QStringList fallback;
    if (semanticSummary.trimmed().isEmpty()) {
        fallback = m_compactDigestLines;
    } else {
        for (const QString &line : m_compactDigestLines) {
            if (line.contains(QStringLiteral("error")) || line.contains(QStringLiteral("fail"))
                || line.contains(QStringLiteral("not applied")))
                fallback.append(line);
        }
    }
    applyTaskStateBlock(buildTaskStateBlock(semanticSummary, fallback));

    m_compactions.append(QJsonObject{
        {QStringLiteral("round"), m_round},
        {QStringLiteral("dropped_rounds"), m_compactToolRounds},
        {QStringLiteral("messages_before"), m_compactMessagesBefore},
        {QStringLiteral("messages_after"), messagesAfter},
        {QStringLiteral("tokens_before"), m_compactTokensBefore},
        {QStringLiteral("tokens_after"), static_cast<double>(tokensAfter)},
        {QStringLiteral("method"),
         semanticSummary.trimmed().isEmpty() ? QStringLiteral("deterministic")
                                             : QStringLiteral("llm")}});
    m_lastCompactRound = m_round;
    qCInfo(lcAgent,
           "event=context_rolling_compact round=%d dropped_rounds=%d messages=%d->%d "
           "tokens=%d->%lld method=%s",
           m_round, m_compactToolRounds, m_compactMessagesBefore, messagesAfter,
           m_compactTokensBefore, static_cast<long long>(tokensAfter),
           semanticSummary.trimmed().isEmpty() ? "deterministic" : "llm");

    writeRunState(QStringLiteral("running"), QStringLiteral("compact"));
    m_compactRanges.clear();
    m_compactDigestLines.clear();
    return true;
}

void AgentLoop::finishRollingSummary(const QString &text)
{
    m_summaryMode = false;
    m_summaryMessages = QJsonArray();
    compactHistoryRolling(shortened(text, 1500));
}

QString AgentLoop::buildTaskStateBlock(const QString &semanticSummary,
                                       const QStringList &digestLines) const
{
    QStringList lines;
    lines << kTaskStateBegin;
    if (!m_goal.isEmpty())
        lines << QStringLiteral("goal: ") + shortened(m_goal, 200);
    if (!m_plan.isEmpty()) {
        QStringList steps;
        for (int i = 0; i < m_plan.size(); ++i)
            steps << QStringLiteral("%1) %2").arg(i + 1).arg(shortened(m_plan.at(i).toString()));
        lines << QStringLiteral("plan: ") + steps.join(QStringLiteral("; "));
    }
    if (!m_todo.isEmpty()) {
        QStringList items;
        for (const QJsonValue &value : m_todo) {
            const QJsonObject item = value.toObject();
            items << QStringLiteral("[%1] %2")
                         .arg(item.value(QStringLiteral("status")).toString(),
                              shortened(item.value(QStringLiteral("text")).toString()));
        }
        lines << QStringLiteral("todo: ") + items.join(QStringLiteral("; "));
    }
    if (!m_changedFiles.isEmpty()) {
        QStringList items;
        for (const QJsonValue &value : m_changedFiles) {
            const QJsonObject item = value.toObject();
            items << QStringLiteral("%1 (%2, +%3/-%4)")
                         .arg(item.value(QStringLiteral("path")).toString(),
                              item.value(QStringLiteral("op")).toString())
                         .arg(item.value(QStringLiteral("added")).toInt())
                         .arg(item.value(QStringLiteral("removed")).toInt());
        }
        lines << QStringLiteral("changed: ") + items.join(QStringLiteral("; "));
    }
    if (!m_verified.isEmpty()) {
        QStringList items;
        for (const QJsonValue &value : m_verified) {
            const QJsonObject item = value.toObject();
            QString line = QStringLiteral("%1 %2 (%3)")
                               .arg(item.value(QStringLiteral("kind")).toString(),
                                    shortened(item.value(QStringLiteral("target")).toString(), 80),
                                    item.value(QStringLiteral("status")).toString());
            const QJsonArray failedTests = item.value(QStringLiteral("failed_tests")).toArray();
            if (!failedTests.isEmpty()) {
                QStringList names;
                for (const QJsonValue &name : failedTests)
                    names << name.toString();
                line += QStringLiteral(" failed_tests: ") + names.join(QStringLiteral(", "));
            }
            items << line;
        }
        lines << QStringLiteral("verified: ") + items.join(QStringLiteral("; "));
    }
    if (!m_failures.isEmpty()) {
        QStringList items;
        for (const QJsonValue &value : m_failures) {
            const QJsonObject item = value.toObject();
            items << QStringLiteral("%1 %2: %3")
                         .arg(item.value(QStringLiteral("kind")).toString(),
                              shortened(item.value(QStringLiteral("target")).toString(), 80),
                              shortened(item.value(QStringLiteral("reason")).toString(), 100));
        }
        lines << QStringLiteral("failed: ") + items.join(QStringLiteral("; "));
    }
    if (!semanticSummary.trimmed().isEmpty())
        lines << QStringLiteral("summary: ") + shortened(semanticSummary, 1200);
    if (!digestLines.isEmpty()) {
        lines << QStringLiteral("earlier tool rounds:");
        lines << digestLines;
    }
    if (!m_pinnedEvidence.isEmpty()) {
        lines << QStringLiteral("pinned file evidence (latest read per file; exact text you "
                                "may use directly for patches):");
        for (const QJsonObject &item : m_pinnedEvidence) {
            const QString path = item.value(QStringLiteral("path")).toString();
            const int start = item.value(QStringLiteral("start_line")).toInt();
            const int end = item.value(QStringLiteral("end_line")).toInt();
            QString content = item.value(QStringLiteral("content")).toString();
            content.replace(kTaskStateBegin, QString());
            content.replace(kTaskStateEnd, QString());
            lines << QStringLiteral("--- %1 (lines %2-%3) ---")
                         .arg(path)
                         .arg(start)
                         .arg(end);
            lines << content;
        }
    }
    lines << QStringLiteral("Pinned evidence above is exact; use it directly for patches. "
                            "Re-read a file before editing if you need its exact current text.");
    lines << kTaskStateEnd;
    return lines.join(QLatin1Char('\n'));
}

void AgentLoop::applyTaskStateBlock(const QString &block)
{
    int systemIndex = -1;
    for (int i = 0; i < m_messages.size(); ++i) {
        if (m_messages.at(i).toObject().value(QStringLiteral("role")).toString()
            == QLatin1String("system")) {
            systemIndex = i;
            break;
        }
    }
    if (systemIndex < 0) {
        m_messages.prepend(QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                       {QStringLiteral("content"), block}});
        return;
    }
    QJsonObject system = m_messages.at(systemIndex).toObject();
    QString content = system.value(QStringLiteral("content")).toString();
    const int begin = content.indexOf(kTaskStateBegin);
    if (begin >= 0) {
        const int end = content.indexOf(kTaskStateEnd, begin);
        content.remove(begin, end >= 0 ? end + kTaskStateEnd.size() - begin
                                       : content.size() - begin);
        content = content.trimmed();
    }
    if (!content.isEmpty())
        content += QStringLiteral("\n\n");
    content += block;
    system.insert(QStringLiteral("content"), content);
    m_messages.replace(systemIndex, system);
}

void AgentLoop::recordChangedFile(const QString &path, const QString &op, int added, int removed)
{
    if (path.trimmed().isEmpty())
        return;
    for (int i = 0; i < m_changedFiles.size(); ++i) {
        QJsonObject item = m_changedFiles.at(i).toObject();
        if (item.value(QStringLiteral("path")).toString() != path)
            continue;
        item.insert(QStringLiteral("op"), op);
        item.insert(QStringLiteral("round"), m_round);
        item.insert(QStringLiteral("added"),
                    item.value(QStringLiteral("added")).toInt() + qMax(0, added));
        item.insert(QStringLiteral("removed"),
                    item.value(QStringLiteral("removed")).toInt() + qMax(0, removed));
        m_changedFiles.replace(i, item);
        return;
    }
    m_changedFiles.append(QJsonObject{
        {QStringLiteral("path"), path},
        {QStringLiteral("op"), op},
        {QStringLiteral("round"), m_round},
        {QStringLiteral("added"), qMax(0, added)},
        {QStringLiteral("removed"), qMax(0, removed)}});
    while (m_changedFiles.size() > kCompactMaxChangedFiles)
        m_changedFiles.removeFirst();
}

void AgentLoop::recordVerification(const QString &kind, const QString &target, bool ok,
                                   int exitCode, const QString &digest,
                                   const QStringList &failedTests)
{
    const QString shortTarget = shortened(target, 80);
    QJsonObject item{
        {QStringLiteral("kind"), kind},
        {QStringLiteral("target"), shortTarget},
        {QStringLiteral("status"), ok ? QStringLiteral("pass") : QStringLiteral("fail")},
        {QStringLiteral("exit_code"), exitCode},
        {QStringLiteral("round"), m_round}};
    if (!digest.isEmpty())
        item.insert(QStringLiteral("digest"), shortened(digest, 120));
    if (!failedTests.isEmpty()) {
        QJsonArray failed;
        for (const QString &name : failedTests.mid(0, 8))
            failed.append(shortened(name, 48));
        item.insert(QStringLiteral("failed_tests"), failed);
    }

    for (int i = m_verified.size() - 1; i >= 0; --i) {
        const QJsonObject existing = m_verified.at(i).toObject();
        if (existing.value(QStringLiteral("kind")).toString() == kind
            && existing.value(QStringLiteral("target")).toString() == shortTarget) {
            m_verified.removeAt(i);
            break;
        }
    }
    m_verified.append(item);
    while (m_verified.size() > kCompactMaxVerified)
        m_verified.removeFirst();
}

void AgentLoop::recordFailure(const QString &kind, const QString &target, const QString &reason)
{
    m_failures.append(QJsonObject{
        {QStringLiteral("kind"), kind},
        {QStringLiteral("target"), shortened(target, 80)},
        {QStringLiteral("reason"), shortened(reason, 120)},
        {QStringLiteral("round"), m_round}});
    while (m_failures.size() > kCompactMaxFailures)
        m_failures.removeFirst();
}

bool AgentLoop::trimContextForBudget(bool aggressive)
{
    const qint64 budget = contextBudgetTokens(aggressive);
    qint64 total = estimateContextTokens();
    if (total <= budget)
        return false;

    bool changed = false;
    // Stage 1: stub old tool results; tool results take at most 35% of the budget (15% during overflow recovery)
    if (stubOldToolResults(budget * (aggressive ? 15 : 35) / 100, aggressive ? 1 : 2)) {
        changed = true;
        total = estimateContextTokens();
        if (total <= budget)
            return true;
    }

    // Stage 2: drop the oldest tool rounds as whole groups
    if (dropOldToolRounds(aggressive ? 1 : 2)) {
        changed = true;
        total = estimateContextTokens();
        if (total <= budget)
            return true;
    }

    // Stage 3: compress the earliest ordinary conversation into a single notice
    if (summarizeOldHistory(aggressive ? 2 : 6))
        changed = true;

    qCInfo(lcAgent,
           "event=context_budget round=%d budget_tokens=%lld estimated_tokens=%lld "
           "aggressive=%d changed=%d",
           m_round, budget, estimateContextTokens(), aggressive ? 1 : 0, changed ? 1 : 0);
    return changed;
}

// The server reported a context overflow (context_length_exceeded etc.): trim, then retry.
// These 4xx used to be treated as non-retryable, throwing the raw English text at the user.
bool AgentLoop::recoverFromContextOverflow(const QString &detail)
{
    if (m_overflowRecoveries >= kMaxOverflowRecoveries || !isContextOverflowMessage(detail))
        return false;

    // Do not retry once nothing more can be trimmed: otherwise the same 4xx repeats until the
    // retries run out. The connection is left as is and the caller reports a readable failure.
    const qint64 overflowEstimated = estimateContextTokens();
    if (!trimContextForBudget(true))
        return false;
    ++m_overflowRecoveries;

    qCWarning(lcAgent, "event=context_overflow round=%d attempt=%d recovery=%d "
                       "estimated_tokens=%lld configured_tokens=%d detail=%s",
              m_round, m_attempt, m_overflowRecoveries, overflowEstimated, m_contextTokens,
              qUtf8Printable(detail));
    emit contextOverflow(int(qMin<qint64>(overflowEstimated, 2000000000)), m_contextTokens);

    // Trimmed successfully: drop the current connection and let the shared retry entry point reissue it
    m_timeout->stop();
    m_idleTimer->stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    discardStreamedText();
    resetStreamState();
    emit status(tr("The context exceeded the model window; trimmed the earliest content and retried"));
    m_attempt = 0; // recovery does not consume transient-failure retries
    m_retry->start(0);
    return true;
}

void AgentLoop::postRound()
{
    if (!m_active || m_cancelled)
        return;

    // Belt and braces: old configs or hand-edited files may also carry a plain http URL
    const QString endpointError = TlsPolicy::endpointError(m_url);
    if (!endpointError.isEmpty()) {
        fail(endpointError);
        return;
    }
    m_tlsError.clear();

    resetStreamState();

    // Estimate system + history + tool results together before each request and trim when over
    // budget, so requests the server would obviously reject are never sent.
    if (!m_finalizing && !m_summaryMode && rollingCompactionDue()) {
        // Every kCompactSummaryRoundGap rounds use a semantic summary; the rest go to the state block.
        const bool summaryDue = m_round - m_lastSummaryRound >= kCompactSummaryRoundGap;
        if (prepareRollingSummary(summaryDue) && !summaryDue)
            compactHistoryRolling(QString());
    }

    const bool trimmed = m_summaryMode ? false : trimContextForBudget(false);

    // Round aging: independent of the window budget, keeping only the last two tool rounds verbatim.
    // Otherwise one big read is resent in full every following round, costing far more than a single
    // window's worth. The wrap-up request is not aged, to keep the summary faithful.
    // Ordered after budget trimming: under pressure, budget stubs with evidence summaries win.
    if (!m_finalizing && !m_summaryMode) {
        QVector<AgedRead> agedReads;
        const int aged = stubAgedToolResults(&m_messages, kAgeKeepToolRounds,
                                             kAgeStubMinTokens, m_tokenEstimator,
                                             m_pinnedReadCallIds, &agedReads);
        for (const AgedRead &read : agedReads)
            emit readCoverageDropped(read.path, read.ranges);
        if (aged > 0)
            qCInfo(lcAgent, "event=context_age_stub round=%d stubbed=%d", m_round, aged);

        const int compacted = compactOldAssistantText(
            &m_messages, kAgeKeepAssistantRounds, kAgeAssistantMaxChars);
        if (compacted > 0)
            qCInfo(lcAgent, "event=context_compact_assistant round=%d compacted=%d",
                  m_round, compacted);
    }

    QJsonObject body;
    body.insert(QStringLiteral("model"), m_model);
    body.insert(QStringLiteral("messages"),
                m_summaryMode ? m_summaryMessages : m_messages);
    body.insert(QStringLiteral("stream"), true);
    // Ask the server to append a usage fragment at the end of the stream, for token accounting
    body.insert(QStringLiteral("stream_options"),
                QJsonObject{{QStringLiteral("include_usage"), true}});

    // The wrap-up request carries no tools, forcing a text conclusion at the protocol level instead of more calls
    if (!m_tools.isEmpty() && !m_finalizing && !m_summaryMode) {
        QJsonArray tools;
        for (const Tool &tool : m_tools) {
            tools.append(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("function")},
                {QStringLiteral("function"),
                 QJsonObject{{QStringLiteral("name"), tool.name},
                             {QStringLiteral("description"), tool.description},
                             {QStringLiteral("parameters"), tool.parameters}}}});
        }
        body.insert(QStringLiteral("tools"), tools);
        body.insert(QStringLiteral("tool_choice"), QStringLiteral("auto"));
    }

    // Budget error is measurable: record the pre-send estimate and compare it with the server usage afterwards.
    if (m_summaryMode) {
        qint64 summaryEstimate = 0;
        for (const QJsonValue &value : m_summaryMessages)
            summaryEstimate += estimateMessageTokens(value.toObject(), m_tokenEstimator);
        m_lastEstimatedPromptTokens = summaryEstimate;
    } else {
        m_lastEstimatedPromptTokens = estimateContextTokens(!m_finalizing);
    }
    m_estimateLogged = false;

    QNetworkRequest request(m_url);
    TlsPolicy::prepareRequest(request);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "text/event-stream");
    if (!m_apiKey.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + m_apiKey.toUtf8());

    const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
    m_reply = m_network->post(request, payload);
    // Verify the certificate pin once the handshake is done but before the body is sent
    connect(m_reply, &QNetworkReply::encrypted, this, &AgentLoop::onTlsHandshake);
    connect(m_reply, &QNetworkReply::finished, this, &AgentLoop::onReplyFinished);
    connect(m_reply, &QNetworkReply::readyRead, this, &AgentLoop::onReadyRead);
    m_roundTimer.start();
    m_timeout->start(m_timeoutSec * 1000);

    qCInfo(lcAgent,
           "event=request round=%d attempt=%d stream=1 tools=%d messages=%d body_bytes=%d "
           "estimated_tokens=%lld trimmed=%d",
           m_round, m_attempt, int(m_tools.size()), int(m_messages.size()),
           int(payload.size()), static_cast<long long>(m_lastEstimatedPromptTokens),
           trimmed ? 1 : 0);
}

void AgentLoop::onTlsHandshake()
{
    if (!m_reply)
        return;

    const TlsPolicy::PinDecision decision = TlsPolicy::checkPin(
        m_reply->sslConfiguration(), m_url.host(),
        m_tlsPinHost, m_tlsPins);

    switch (decision.result) {
    case TlsPolicy::PinResult::Learned:
        // First connection / host change: pause this round and resend after the UI confirms and records it
        m_awaitingTrust = true;
        m_pendingTrustHost = decision.host;
        m_pendingTrustPin = decision.actualPin;
        m_pendingTrustCertificate = m_reply->sslConfiguration().peerCertificate();
        pauseActiveTime(); // time spent waiting for the user does not count toward total or active duration
        m_reply->abort();
        emit tlsTrustRequired(decision.host, m_pendingTrustCertificate);
        break;
    case TlsPolicy::PinResult::Mismatch: {
        const QSslCertificate certificate = m_reply->sslConfiguration().peerCertificate();
        qCWarning(lcTls) << "event=pin_mismatch phase=agent host=" << decision.host
                         << "expected=" << m_tlsPins << "actual=" << decision.actualPin;
        m_tlsError = decision.message;
        TlsPolicy::logPinEvent(QStringLiteral("mismatch"), decision.host, m_tlsPins,
                               decision.actualPin, certificate);
        // Pause this round and wait for the UI: on accept, append the new pin and resend; on reject, stop.
        m_awaitingPinUpdate = true;
        m_pendingPinHost = decision.host;
        m_pendingPinActual = decision.actualPin;
        m_pendingPinCertificate = certificate;
        pauseActiveTime(); // time spent waiting for the user does not count toward total or active duration
        // Notify synchronously first (the UI side uses a queued connection), then abort, so the
        // body is not sent while the dialog is open
        emit tlsPinMismatch(decision.host, m_tlsPins, decision.actualPin, certificate);
        m_reply->abort();
        break;
    }
    case TlsPolicy::PinResult::Unavailable:
        m_tlsError = decision.message;
        m_reply->abort();
        break;
    case TlsPolicy::PinResult::Matched:
        break;
    }
}

void AgentLoop::scheduleRetry(const QString &reason)
{
    if (!m_active || m_cancelled)
        return;

    // A summary request is not worth retrying: fall back to deterministic compaction immediately
    // rather than slowing down the main task.
    if (m_summaryMode) {
        fail(reason);
        return;
    }

    // Part of this round may already be streaming on screen; make the UI roll back that draft before retrying
    discardStreamedText();

    if (m_attempt >= kMaxRetries) {
        fail(tr("%1 (retried %2 times)").arg(reason).arg(kMaxRetries));
        return;
    }

    ++m_attempt;
    const int delayMs = kRetryBaseDelayMs * (1 << (m_attempt - 1));
    qCWarning(lcAgent, "event=retry round=%d attempt=%d delay_ms=%d reason=%s", m_round,
              m_attempt, delayMs, qUtf8Printable(reason));
    emit status(tr("Request failed (%1), retrying in %2 s (%3/%4)")
                    .arg(reason)
                    .arg(delayMs / 1000.0, 0, 'f', 1)
                    .arg(m_attempt)
                    .arg(kMaxRetries));
    m_retry->start(delayMs);
}

void AgentLoop::resetStreamState()
{
    m_sseBuffer.clear();
    m_streamText.clear();
    m_streamCalls.clear();
    m_streamFinishReason.clear();
    m_streamMode = false;
    m_streamModeKnown = false;
    m_streamSawDone = false;
    m_streamChunks = 0;
    m_streamEmittedChars = 0;
    m_degenerateCheckAt = kDegenerateCheckStep;
    m_streamBytes = 0;
    if (m_idleTimer)
        m_idleTimer->stop();
}

// Narration inside a tool round (「我先读取…」) is only process description, not the final answer.
// At round end that draft is rolled back on screen, so several rounds of narration do not pile up
// in one bubble.
void AgentLoop::retractStreamedText()
{
    retractStreamedChars(m_streamEmittedChars);
}

// Roll back only the last chars already shown this round: when blocking a whole-file rewrite, the
// explanatory text before it need not be redrawn, so the UI does not flicker and recover.
void AgentLoop::retractStreamedChars(int chars)
{
    chars = qMin(chars, m_streamEmittedChars);
    if (chars <= 0)
        return;
    m_streamEmittedChars -= chars;
    emit streamReset(chars);
}

void AgentLoop::discardStreamedText()
{
    retractStreamedText();
    m_streamText.clear();
}

bool AgentLoop::looksDegenerate(const QString &text) const
{
    const QByteArray raw = text.right(kDegenerateWindowChars).toUtf8();
    if (raw.size() < kDegenerateWindowChars) // window not filled yet, no judgement
        return false;
    // The first 4 bytes of qCompress output hold the raw length, so subtract them when comparing
    const int packed = qCompress(raw, 9).size() - 4;
    return packed * 100 < raw.size() * kDegenerateRatioPercent;
}

// Support gateways without streaming: check Content-Type first, then the first byte.
// SSE always starts with data:/event:/comment lines and plain JSON with {; if neither matches, treat it as JSON.
void AgentLoop::sniffStreamMode()
{
    if (m_streamModeKnown)
        return;
    const QByteArray contentType =
        m_reply ? m_reply->header(QNetworkRequest::ContentTypeHeader).toByteArray().toLower()
                : QByteArray();
    if (contentType.contains("event-stream")) {
        m_streamMode = true;
        m_streamModeKnown = true;
        return;
    }
    const QByteArray head = m_sseBuffer.trimmed();
    // Anything starting with { is JSON (including error bodies under a 200), checked before
    // Content-Type, so error text is not lost when a gateway labels JSON errors as text/event-stream.
    if (head.startsWith('{')) {
        m_streamMode = false;
        m_streamModeKnown = true;
        return;
    }
    if (contentType.contains("event-stream") || head.startsWith("data:")
        || head.startsWith(':') || head.startsWith("event:")) {
        m_streamMode = true;
        m_streamModeKnown = true;
    }
}

void AgentLoop::onReadyRead()
{
    if (!m_reply || !m_active)
        return;
    const QByteArray data = m_reply->readAll();
    if (data.isEmpty())
        return;
    m_sseBuffer += data;
    m_streamBytes += data.size();
    if (m_streamBytes > kMaxResponseBytes) {
        retryOversizeResponse();
        return;
    }
    sniffStreamMode();
    if (!m_streamModeKnown || !m_streamMode)
        return;

    // Streaming has started: the whole-round timeout yields to the fragment idle timeout, so large contexts are not killed
    m_timeout->stop();
    m_idleTimer->start(kStreamIdleTimeoutMs);
    processSseBuffer(false);
}

void AgentLoop::processSseBuffer(bool atEnd)
{
    while (m_active) {
        const int idx = m_sseBuffer.indexOf('\n');
        if (idx < 0)
            break;
        QByteArray line = m_sseBuffer.left(idx);
        m_sseBuffer.remove(0, idx + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        processSseLine(line);
    }
    if (atEnd && m_active && !m_sseBuffer.isEmpty()) {
        QByteArray line = m_sseBuffer;
        m_sseBuffer.clear();
        if (line.endsWith('\r'))
            line.chop(1);
        processSseLine(line);
    }
}

void AgentLoop::processSseLine(const QByteArray &line)
{
    const QByteArray trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(':'))
        return; // heartbeat/comment
    if (!trimmed.startsWith("data:"))
        return; // event:/id: and similar fields do not affect the result

    const QByteArray payload = trimmed.mid(5).trimmed();
    if (payload == "[DONE]") {
        m_streamSawDone = true;
        return;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return; // half a fragment or gateway keepalive, ignore

    const QJsonObject object = doc.object();
    if (object.contains(QStringLiteral("error"))) {
        const QString message = errorMessage(object.value(QStringLiteral("error")));
        if (isContextOverflowMessage(message)) {
            if (recoverFromContextOverflow(message))
                return;
            fail(tr("The context still exceeds the model window: attach fewer files or less selected"
                    " text, or set \"Context window\" in the model settings to the real window size"));
            return;
        }
        fail(message.isEmpty() ? tr("The API returned an unknown error") : message);
        return;
    }

    ++m_streamChunks;

    // usage usually arrives only in the final fragment with empty choices, so read it before touching choices
    const QJsonObject usage = object.value(QStringLiteral("usage")).toObject();
    if (!usage.isEmpty()) {
        const int promptTokens = usage.value(QStringLiteral("prompt_tokens")).toInt();
        const int completionTokens =
            usage.value(QStringLiteral("completion_tokens")).toInt();
        m_usagePromptTokens += promptTokens;
        m_usageCompletionTokens += completionTokens;
        m_usageTotalTokens += usage.value(QStringLiteral("total_tokens")).toInt();
        // Cache hits come both as OpenAI's nested field and as DeepSeek's flat one. DeepSeek
        // returns both with the same value, so adding them would double the hit rate; take the
        // maximum of the same data here.
        // cachedTokens must be computed first: the per-round detail below carries this round's
        // hit rate.
        const int cachedTokens = qMax(
            usage.value(QStringLiteral("prompt_tokens_details"))
                .toObject()
                .value(QStringLiteral("cached_tokens"))
                .toInt(),
            usage.value(QStringLiteral("prompt_cache_hit_tokens")).toInt());
        m_usageCachedTokens += cachedTokens;
        // Record the full context size of each round's request: total prompt_tokens only shows how
        // much was spent, while this detail shows where growth starts. Only the last usage fragment
        // of a round is kept.
        // The hit rate must also be computed per round: stubOldToolResults / compactOldAssistantText
        // rewrite the middle of the history, invalidating the server-side prefix cache from the
        // rewrite point onwards. Only the per-round cache_hit_pct drop can locate which round's
        // compaction ate the cache; the session-wide hit rate at the end cannot.
        if (promptTokens > 0 || completionTokens > 0) {
            const double cacheHitPct = promptTokens > 0
                                           ? 100.0 * static_cast<double>(cachedTokens)
                                                 / static_cast<double>(promptTokens)
                                           : 0.0;
            QJsonObject entry{{QStringLiteral("round"), m_round},
                              {QStringLiteral("prompt_tokens"), promptTokens},
                              {QStringLiteral("completion_tokens"), completionTokens},
                              {QStringLiteral("cached_tokens"), cachedTokens},
                              {QStringLiteral("cache_hit_pct"), cacheHitPct}};
            if (!m_roundUsage.isEmpty()
                && m_roundUsage.last().toObject().value(QStringLiteral("round")).toInt()
                       == m_round) {
                m_roundUsage.replace(m_roundUsage.size() - 1, entry);
            } else if (m_roundUsage.size() < 800) {
                m_roundUsage.append(entry);
            }
        }
        // Budget error is measurable: compare estimate and actual server usage once per round.
        if (promptTokens > 0 && !m_estimateLogged && m_lastEstimatedPromptTokens > 0) {
            m_estimateLogged = true;
            const double errorPercent = tokenErrorPercent(m_lastEstimatedPromptTokens,
                                                          promptTokens);
            qCInfo(lcAgent,
                   "event=token_estimate round=%d estimated_tokens=%lld actual_tokens=%d "
                   "error_pct=%.1f tokenizer=%s",
                   m_round, static_cast<long long>(m_lastEstimatedPromptTokens), promptTokens,
                   errorPercent, qUtf8Printable(m_tokenEstimator.spec().name));
        }
        // Adaptive calibration sits outside m_estimateLogged: that is a "log only once" switch,
        // but calibration must follow the real prompt_tokens every round, otherwise one anomalous
        // usage sample in the first round would skew the estimate long-term. qBound clamps the
        // per-round factor, so the estimate/actual feedback loop converges stably.
        if (promptTokens > 0 && m_lastEstimatedPromptTokens > 0
            && m_tokenEstimator.spec().isHeuristic()) {
            const double ratio = static_cast<double>(promptTokens)
                                 / static_cast<double>(m_lastEstimatedPromptTokens);
            m_tokenEstimator.setScale(qBound(0.75, m_tokenEstimator.scale() * ratio, 2.0));
        }
    }

    const QJsonArray choices = object.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty())
        return; // final fragment carrying only usage
    const QJsonObject choice = choices.first().toObject();
    const QJsonObject delta = choice.value(QStringLiteral("delta")).toObject();

    const QJsonValue content = delta.value(QStringLiteral("content"));
    if (content.isString() && !content.toString().isEmpty()) {
        const QString piece = content.toString();
        m_streamText += piece;
        // Rolling summary is an internal compaction request; its body must not stream into the user-visible answer.
        if (!m_summaryMode) {
            m_streamEmittedChars += piece.size();
            // Streaming as it arrives: on retry, discardStreamedText() tells the UI to roll back this draft
            emit chunk(piece);
        }

        // Check for degenerate output every 2K characters and abort on a hit, so the UI is not flooded with repetition
        if (m_streamText.size() >= m_degenerateCheckAt) {
            m_degenerateCheckAt = m_streamText.size() + kDegenerateCheckStep;
            if (looksDegenerate(m_streamText)) {
                qCWarning(lcAgent, "event=degenerate round=%d chars=%d", m_round,
                          int(m_streamText.size()));
                fail(tr("The model output fell into a repetition loop and this round was aborted (retry"
                        " or switch to another model)"));
                return;
            }
        }
    }

    const QJsonArray calls = delta.value(QStringLiteral("tool_calls")).toArray();
    for (int i = 0; i < calls.size(); ++i) {
        const QJsonObject part = calls.at(i).toObject();
        // Fragments are merged by index; some gateways send none, so a single call lands on 0 and
        // multiple calls are ordered by arrival
        const int index = part.contains(QStringLiteral("index"))
            ? part.value(QStringLiteral("index")).toInt()
            : (calls.size() == 1 ? 0 : i);
        StreamToolCall &call = m_streamCalls[index];

        const QString id = part.value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && call.id.isEmpty())
            call.id = id;

        const QJsonObject function = part.value(QStringLiteral("function")).toObject();
        const QString name = function.value(QStringLiteral("name")).toString();
        if (!name.isEmpty() && call.name.isEmpty())
            call.name = name;
        const QJsonValue arguments = function.value(QStringLiteral("arguments"));
        if (arguments.isString())
            call.arguments += arguments.toString().toUtf8();
        else if (arguments.isObject())
            call.arguments += QJsonDocument(arguments.toObject()).toJson(QJsonDocument::Compact);

        if (call.arguments.size() > kMaxToolCallArgumentsBytes) {
            qCWarning(lcAgent,
                      "event=tool_args_too_large round=%d attempt=%d tool=%s bytes=%d limit=%d",
                      m_round, m_attempt, qUtf8Printable(call.name),
                      static_cast<int>(call.arguments.size()), kMaxToolCallArgumentsBytes);
            fail(tr("Tool call arguments are too large (%1, over %2 KB); aborted")
                     .arg(call.name.isEmpty() ? tr("Unknown tool") : call.name)
                     .arg(kMaxToolCallArgumentsBytes / 1024));
            return;
        }
    }

    const QString finishReason = choice.value(QStringLiteral("finish_reason")).toString();
    if (!finishReason.isEmpty())
        m_streamFinishReason = finishReason;
}

void AgentLoop::finishStreamRound(int httpStatus, qint64 elapsedMs)
{
    QJsonObject message;
    message.insert(QStringLiteral("role"), QStringLiteral("assistant"));
    message.insert(QStringLiteral("content"), m_streamText);

    QJsonArray calls;
    for (auto it = m_streamCalls.constBegin(); it != m_streamCalls.constEnd(); ++it) {
        StreamToolCall call = it.value();
        if (call.id.isEmpty()) // no id in the fragment: fill in a placeholder so tool results match up
            call.id = QStringLiteral("call_%1_%2").arg(m_round).arg(it.key());
        calls.append(QJsonObject{
            {QStringLiteral("id"), call.id},
            {QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"),
             QJsonObject{{QStringLiteral("name"), call.name},
                         {QStringLiteral("arguments"), QString::fromUtf8(call.arguments)}}}});
    }
    if (!calls.isEmpty())
        message.insert(QStringLiteral("tool_calls"), calls);

    qCInfo(lcAgent,
           "event=stream_done round=%d http=%d bytes=%d chunks=%d elapsed_ms=%lld "
           "tool_calls=%d finish_reason=%s",
           m_round, httpStatus, static_cast<int>(m_streamBytes), m_streamChunks,
           static_cast<long long>(elapsedMs), int(calls.size()),
           m_streamFinishReason.isEmpty() ? "-" : m_streamFinishReason.toUtf8().constData());

    // Neither [DONE] nor finish_reason: the connection broke before the answer completed.
    // This round's content has not entered m_messages yet, so a direct retry is safe.
    if (!m_streamSawDone && m_streamFinishReason.isEmpty() && m_streamChunks > 0) {
        qCWarning(lcAgent, "event=stream_incomplete round=%d chunks=%d text_bytes=%d",
                  m_round, m_streamChunks, int(m_streamText.toUtf8().size()));
        scheduleRetry(tr("The connection was interrupted before the answer was complete"));
        return;
    }

    // Nothing received at all (no text, no calls, no [DONE], no finish_reason): treat it as an empty response
    if (calls.isEmpty() && m_streamText.isEmpty() && !m_streamSawDone
        && m_streamFinishReason.isEmpty() && m_streamChunks == 0) {
        fail(tr("The response contains no usable content"));
        return;
    }
    finalizeRound(message, m_streamFinishReason, true);
}

void AgentLoop::finalizeRound(const QJsonObject &message, const QString &finishReason,
                              bool textAlreadyEmitted)
{
    if (m_summaryMode) {
        const QString reply = message.value(QStringLiteral("content")).toString();
        m_summaryMode = false;
        finishRollingSummary(reply.trimmed().isEmpty() ? m_streamText : reply);
        sendNext();
        return;
    }

    QJsonArray calls = message.value(QStringLiteral("tool_calls")).toArray();

    // The wrap-up request has no tools; a few gateways still return leftover calls, so ignore them and finish normally
    if (!calls.isEmpty() && m_finalizing) {
        qCWarning(lcAgent, "event=final_tool_calls_ignored round=%d calls=%d", m_round,
                  int(calls.size()));
        calls = QJsonArray();
        emit status(tr("Tool calls still arrived during the wrap-up phase; ignored"));
    }

    // The model wants to call tools: after execution append the assistant message and tool results, then go to the next round
    if (!calls.isEmpty()) {
        // In-round narration is also genuine model output and stays on screen; rolling it back
        // would make text the user just saw disappear again. Tool-call leftovers are handled
        // separately by looksLikeToolCallLeak.
        m_messages.append(message);
        if (finishReason == QLatin1String("length"))
            emit status(tr("Model output was truncated; tool arguments may be incomplete"));
        m_pendingCalls = calls;
        m_nextCallIndex = 0;
        m_toolBatchActive = true;
        runNextToolCall();
        return;
    }

    const QString text = message.value(QStringLiteral("content")).toString();

    // Output was cut off by the length limit and contains whole-file rewrites: a truncated file
    // must never be applied. Discard it, ask the model to retry in chunks via apply_patch, and
    // fail clearly if the retry is truncated too.
    if (finishReason == QLatin1String("length") && hasEditProposalStart(text)) {
        discardStreamedText();
        emit responseTruncated();
        qCWarning(lcAgent, "event=edit_truncated round=%d chars=%d retries=%d", m_round,
                  int(text.size()), m_truncationRetries);
        if (m_truncationRetries == 0) {
            ++m_truncationRetries;
            m_messages.append(QJsonObject{
                {QStringLiteral("role"), QStringLiteral("user")},
                {QStringLiteral("content"),
                 QStringLiteral("Your previous reply was cut off by the output length limit, so "
                                "the incomplete file rewrite was discarded. Do not rewrite whole "
                                "files. Use apply_patch with small, unique old_text/new_text hunks "
                                "instead.")}});
            emit status(tr("The output was truncated at the length limit; the incomplete file rewrite was"
                           " discarded and the model is being asked to retry with patches"));
            sendNext();
            return;
        }
        fail(tr("The model output was truncated at the length limit and the incomplete file"
                " rewrite was discarded. Split the changes into smaller ones, or switch to a"
                " model with a higher output limit."));
        return;
    }

    // Block full rewrites of large files: a whole-file rewrite over the limit is not applied and
    // also wastes output budget. Drop only the rewrite block, keep the explanatory text, and let
    // the model retry once with apply_patch.
    if (m_fileLineResolver && hasEditProposalStart(text)) {
        QVector<EditProposalBlock> rejectedBlocks;
        QStringList rejectedPaths;
        int firstRejectedOffset = -1;
        for (const EditProposalBlock &block : editProposalBlocks(text)) {
            const QString &path = block.proposal.path;
            const int existingLines = m_fileLineResolver(path);
            if (existingLines < 0) // file does not exist: a full create is allowed
                continue;
            if (qMax(existingLines, editContentLines(block.proposal.content)) <= kMaxFullRewriteLines)
                continue;
            rejectedBlocks.append(block);
            if (!rejectedPaths.contains(path))
                rejectedPaths.append(path);
            firstRejectedOffset = firstRejectedOffset < 0
                                      ? block.startOffset
                                      : qMin(firstRejectedOffset, block.startOffset);
        }
        if (!rejectedBlocks.isEmpty()) {
            // Roll back only what was shown after the start of the first rejected block: the
            // explanatory text before it stays as is, instead of rolling everything back and
            // resending it, which would make the UI flicker.
            const QString remaining = stripEditProposalBlocks(text, rejectedBlocks);
            QString toEmit = textAlreadyEmitted && firstRejectedOffset > 0
                                 ? remaining.mid(firstRejectedOffset)
                                 : remaining;
            // Add a newline so the retried answer does not run into the previous explanation
            if (!toEmit.isEmpty() && !toEmit.endsWith(QLatin1Char('\n')))
                toEmit += QLatin1Char('\n');
            if (textAlreadyEmitted)
                retractStreamedChars(text.size() - firstRejectedOffset);
            if (!toEmit.isEmpty()) {
                m_streamEmittedChars += toEmit.size();
                emit chunk(toEmit);
            }

            qCWarning(lcAgent, "event=edit_full_rewrite_rejected round=%d files=%s retries=%d",
                      m_round, qPrintable(rejectedPaths.join(QLatin1Char(','))),
                      m_largeRewriteRetries);
            if (m_largeRewriteRetries == 0) {
                ++m_largeRewriteRetries;
                m_messages.append(QJsonObject{
                    {QStringLiteral("role"), QStringLiteral("user")},
                    {QStringLiteral("content"),
                     QStringLiteral("Your previous reply rewrote large existing file(s) in full: "
                                    "%1. That was discarded, because a full rewrite is only "
                                    "accepted for files under %2 lines. Use apply_patch for these "
                                    "files: replace small, unique old_text fragments with new_text "
                                    "instead of resending the whole file.")
                         .arg(rejectedPaths.join(QStringLiteral(", ")))
                         .arg(kMaxFullRewriteLines)}});
                emit status(tr("Blocked the whole-file rewrite of %1; asking the model to use apply_patch"
                               " instead")
                                .arg(rejectedPaths.join(QStringLiteral("、"))));
                sendNext();
                return;
            }
            fail(tr("The model insisted on rewriting the large file %1 in full, so it was discarded."
                    " Ask it to edit in chunks with apply_patch.")
                     .arg(rejectedPaths.join(QStringLiteral("、"))));
            return;
        }
    }

    // Tool calls written as body text (tool_calls missing): a leftover is not an answer. Retry
    // first, and report a clear error if that fails too, so the user does not just see some
    // puzzling text and then 「安静地结束」.
    if (looksLikeToolCallLeak(text)) {
        qCWarning(lcAgent, "event=tool_call_leak round=%d text_bytes=%d", m_round,
                  int(text.toUtf8().size()));
        scheduleRetry(tr("The model wrote a tool call as plain text; tool_calls is missing"));
        return;
    }

    if (!text.isEmpty() && !textAlreadyEmitted)
        emit chunk(text);
    else if (text.isEmpty() && m_finalizing)
        emit chunk(tr("The tool call budget is used up and the model could not produce a closing"
                      " summary. Check the tool execution log above."));

    // Add a note when finish_reason is abnormal, so the user does not just see a "quiet end"
    const QString note = finishReasonNote(finishReason);
    if (!note.isEmpty())
        emit chunk(text.isEmpty() ? note.trimmed() : note);

    qCInfo(lcAgent, "event=finish round=%d finish_reason=%s text_bytes=%d", m_round,
           finishReason.isEmpty() ? "-" : finishReason.toUtf8().constData(),
           int(text.toUtf8().size()));
    if (finishReason == QLatin1String("length"))
        emit responseTruncated();

    m_active = false;
    const bool resumable = m_suppressStagedCommit || !m_limitStopReason.isEmpty();
    writeRunState(resumable ? QStringLiteral("suspended") : QStringLiteral("finished"),
                  m_suppressStagedCommit ? m_suspendReason : m_limitStopReason);
    m_totalTimeout->stop();
    m_idleTimer->stop();
    reportUsage();
    emit finished();
}

void AgentLoop::onStreamIdle()
{
    if (!m_active || m_cancelled)
        return;
    qCWarning(lcAgent, "event=stream_stall round=%d attempt=%d idle_ms=%d", m_round, m_attempt,
              kStreamIdleTimeoutMs);
    m_timeout->stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    scheduleRetry(tr("Generation stalled for more than %1 s").arg(kStreamIdleTimeoutMs / 1000));
}

qint64 AgentLoop::pendingToolArgsBytes() const
{
    qint64 total = 0;
    for (auto it = m_streamCalls.constBegin(); it != m_streamCalls.constEnd(); ++it)
        total += it.value().arguments.size();
    return total;
}

void AgentLoop::retryOversizeResponse()
{
    qCWarning(lcAgent,
              "event=response_too_large round=%d attempt=%d bytes=%d limit=%d stream_mode=%d "
              "content_bytes=%d tool_args_bytes=%d",
              m_round, m_attempt, static_cast<int>(m_streamBytes), kMaxResponseBytes,
              m_streamModeKnown ? (m_streamMode ? 1 : 0) : -1,
              static_cast<int>(m_streamText.toUtf8().size()),
              static_cast<int>(pendingToolArgsBytes()));
    // Same as a stalled stream: wrap up the connection first, then let the shared retry/failure path finish
    m_timeout->stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    scheduleRetry(tr("The response data is too large (over %1 MB)").arg(kMaxResponseBytes / (1024 * 1024)));
}

void AgentLoop::onReplyFinished()
{
    QNetworkReply *reply = m_reply;
    if (!reply)
        return;

    m_reply = nullptr;
    reply->disconnect(this);
    reply->deleteLater();
    m_timeout->stop();
    m_idleTimer->stop();

    // User cancelled: the connection is already aborted, so no final state is reported
    if (m_cancelled)
        return;

    // First-connection confirmation pending: this abort is expected, and the round is resent after confirmation
    if (m_awaitingTrust)
        return;

    // Pin mismatch confirmation pending: likewise, the pin is appended and the round resent after confirmation
    if (m_awaitingPinUpdate)
        return;

    // Certificate pinning failed: the reason was recorded during the handshake, and retrying would
    // hit the same middle gateway again, so do not retry
    if (!m_tlsError.isEmpty()) {
        const QString message = m_tlsError;
        m_tlsError.clear();
        fail(message);
        return;
    }

    const QByteArray raw = reply->readAll();
    if (!raw.isEmpty()) {
        m_sseBuffer += raw;
        m_streamBytes += raw.size();
    }
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 elapsedMs = m_roundTimer.isValid() ? m_roundTimer.elapsed() : -1;

    if (reply->error() != QNetworkReply::NoError) {
        const QJsonDocument doc = QJsonDocument::fromJson(m_sseBuffer);
        const QString message = doc.isObject() ? errorMessage(doc.object().value(QStringLiteral("error")))
                                               : QString();
        const QString detail = message.isEmpty() ? reply->errorString() : message;
        qCWarning(lcAgent,
                  "event=request_failed round=%d attempt=%d http=%d bytes=%d elapsed_ms=%lld "
                  "error=%s",
                  m_round, m_attempt, httpStatus, static_cast<int>(m_streamBytes),
                  static_cast<long long>(elapsedMs), qUtf8Printable(detail));

        if (isRetryableFailure(reply->error(), httpStatus)) {
            scheduleRetry(detail);
            return;
        }
        // A context overflow inside a 4xx is recoverable: trim and retry, instead of throwing the raw English at the user
        if (isContextOverflowMessage(detail)) {
            if (recoverFromContextOverflow(detail))
                return;
            fail(tr("The context still exceeds the model window: attach fewer files or less selected"
                    " text, or set \"Context window\" in the model settings to the real window size"));
            return;
        }
        fail(detail);
        return;
    }
    if (m_streamBytes > kMaxResponseBytes) {
        retryOversizeResponse();
        return;
    }

    sniffStreamMode();
    if (m_streamMode) {
        processSseBuffer(true);
        if (!m_active || m_cancelled)
            return;
        finishStreamRound(httpStatus, elapsedMs);
        return;
    }

    // The gateway is not streaming (or returned a JSON error body): use the whole-body parsing path
    const QJsonDocument doc = QJsonDocument::fromJson(m_sseBuffer);
    if (!doc.isObject()) {
        fail(httpStatus > 0 ? QStringLiteral("HTTP %1").arg(httpStatus) : tr("Failed to parse the response"));
        return;
    }

    const QJsonObject object = doc.object();
    if (object.contains(QStringLiteral("error"))) {
        const QString message = errorMessage(object.value(QStringLiteral("error")));
        if (isContextOverflowMessage(message)) {
            if (recoverFromContextOverflow(message))
                return;
            fail(tr("The context still exceeds the model window: attach fewer files or less selected"
                    " text, or set \"Context window\" in the model settings to the real window size"));
            return;
        }
        fail(message.isEmpty() ? tr("The API returned an unknown error") : message);
        return;
    }

    const QJsonArray choices = object.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) {
        fail(tr("The response contains no usable content"));
        return;
    }

    const QJsonObject choice = choices.first().toObject();
    const QJsonObject message = choice.value(QStringLiteral("message")).toObject();
    const QJsonArray calls = message.value(QStringLiteral("tool_calls")).toArray();
    const QString finishReason = choice.value(QStringLiteral("finish_reason")).toString();

    qCInfo(lcAgent,
           "event=response round=%d http=%d bytes=%d elapsed_ms=%lld tool_calls=%d "
           "finish_reason=%s",
           m_round, httpStatus, static_cast<int>(m_streamBytes),
           static_cast<long long>(elapsedMs), int(calls.size()),
           finishReason.isEmpty() ? "-" : finishReason.toUtf8().constData());

    finalizeRound(message, finishReason);
}

// Execute this round's tool calls in order. Synchronous read-only tools run in parallel batches;
// async tools (e.g. running a command) stop the whole chain here and it continues when the done
// callback fires, so the UI thread never blocks.
void AgentLoop::runNextToolCall()
{
    if (!m_active || m_cancelled)
        return;

    // One pending call: the parse result and tool metadata are computed here once, so the later
    // cache/parallel/async branches no longer depend on m_tools' lifetime
    struct Plan
    {
        QString id;
        QString requested;
        QString argsError;
        QJsonValue rawArguments;
        QString executedName;
        QString cacheKey;
        QString wholeFileKey;   // read_file alias key for whole-file reuse (empty if not applicable)
        int requestedLimit = 0; // limit requested by read_file, 0 if not specified
        QString diffTargetKey;  // git_diff semantic target (path + staged), for coverage reuse
        int diffContextLines = 3;
        int diffMaxBytes = 24000;
        QString asyncGroupKey; // async concurrency group key; empty means exclusive, kept out of parallel batches
        QJsonObject normalizedArgs;
        ToolFn fn;
        AsyncToolFn asyncFn;
        bool argsValid = true;
        bool cacheable = false;
    };

    const auto cacheKeyFor = [](const QString &name, const QJsonObject &args) {
        return name + QLatin1Char('\n') + QString::fromUtf8(compactJson(args));
    };

    // Parse one tool_call: id fallback, argument JSON, tool name normalization, argument key normalization
    const auto planCall = [this, &cacheKeyFor](const QJsonObject &call, int callIndex,
                                               Plan &plan) {
        plan = Plan();
        plan.id = call.value(QStringLiteral("id")).toString();
        if (plan.id.isEmpty()) // some implementations send no id: fill a placeholder to keep the structure intact
            plan.id = QStringLiteral("call_%1_%2").arg(m_round).arg(callIndex);

        const QJsonObject function = call.value(QStringLiteral("function")).toObject();
        plan.requested = function.value(QStringLiteral("name")).toString();
        const QJsonValue argsValue = function.value(QStringLiteral("arguments"));
        plan.rawArguments = argsValue;

        // Arguments are normally a JSON string; some implementations send an object, and an empty string means none
        QJsonObject args;
        if (argsValue.isObject()) {
            args = argsValue.toObject();
        } else {
            const QString rawArgs = argsValue.toString().trimmed();
            if (!rawArgs.isEmpty()) {
                QJsonParseError parseError{};
                const QJsonDocument argsDoc =
                    QJsonDocument::fromJson(rawArgs.toUtf8(), &parseError);
                if (parseError.error != QJsonParseError::NoError || !argsDoc.isObject()) {
                    plan.argsValid = false;
                    plan.argsError = parseError.error != QJsonParseError::NoError
                        ? parseError.errorString()
                        : tr("Arguments are not a JSON object");
                    return;
                }
                args = argsDoc.object();
            }
        }

        const Tool *tool = findTool(plan.requested);
        if (!tool) {
            // The model may camel-case or uppercase tool names, so normalize before matching
            QStringList knownNames;
            for (const Tool &registered : m_tools)
                knownNames.append(registered.name);
            const QString resolved = normalizeToolName(plan.requested, knownNames);
            if (!resolved.isEmpty())
                tool = findTool(resolved);
        }
        if (!tool)
            return;

        // Normalize argument keys against the registered schema (Chinese keys, aliases, quotes all land right)
        const QJsonObject properties =
            tool->parameters.value(QStringLiteral("properties")).toObject();
        plan.normalizedArgs = normalizeArguments(args, properties);
        plan.executedName = tool->name;
        plan.fn = tool->fn;
        plan.asyncFn = tool->asyncFn;
        // The concurrency group key is computed after argument normalization: the same command is
        // split into different keys by working directory/program, so only calls that really clash
        // (same key) are kept out of the same batch.
        if (plan.asyncFn && tool->asyncGroupFn)
            plan.asyncGroupKey = tool->asyncGroupFn(plan.normalizedArgs);
        plan.cacheable = tool->cacheable && static_cast<bool>(tool->fn);
        if (plan.cacheable)
            plan.cacheKey = cacheKeyFor(tool->name, plan.normalizedArgs);
        // read_file offset/limit spelling differences (omitted vs explicit whole file) should not cause duplicate disk reads
        if (plan.executedName == QLatin1String("read_file")) {
            const int offset =
                plan.normalizedArgs.value(QStringLiteral("offset")).toInt(1);
            const QString path =
                plan.normalizedArgs.value(QStringLiteral("path")).toString().trimmed();
            // range mode returns segmented results and cannot be cached as a whole file
            const bool hasRanges = plan.normalizedArgs.value(QStringLiteral("ranges")).isArray()
                && !plan.normalizedArgs.value(QStringLiteral("ranges")).toArray().isEmpty();
            if (offset <= 1 && !path.isEmpty() && !hasRanges)
                plan.wholeFileKey = QStringLiteral("read_file\nwhole\n") + path;
            plan.requestedLimit =
                plan.normalizedArgs.value(QStringLiteral("limit")).toInt(0);
        }
        if (plan.cacheable && plan.executedName == QLatin1String("git_diff")) {
            plan.diffTargetKey = semanticTargetKey(plan.executedName, plan.normalizedArgs);
            plan.diffContextLines = qBound(
                1, plan.normalizedArgs.value(QStringLiteral("context_lines")).toInt(3), 10);
            plan.diffMaxBytes = qBound(
                1, plan.normalizedArgs.value(QStringLiteral("max_bytes")).toInt(24000), 65536);
        }
    };

    // Record the outcome and store cacheable results in this round's cache (UI thread only)
    const auto remember = [this](const Plan &plan, const QJsonObject &result, qint64 elapsedMs) {
        m_roundHadFreshResult = true;
        if (plan.cacheable && !plan.cacheKey.isEmpty()) {
            // Overly large results stay out of the cache, to bound one response's memory use
            const QByteArray encoded = compactJson(result);
            if (encoded.size() <= kMaxToolResultBytes
                && m_toolCacheBytes + encoded.size() <= kMaxToolCacheBytes) {
                CachedToolResult entry;
                entry.result = result;
                // Prefer the path from the result: tools normalize it relative to the project root,
                // so invalidation still hits the same cache entry even if the model passed an absolute path
                entry.path = changedPathOf(plan.normalizedArgs, result);
                entry.bytes = encoded.size();
                if (!plan.diffTargetKey.isEmpty() && result.value(QStringLiteral("ok")).toBool()) {
                    entry.diffTargetKey = plan.diffTargetKey;
                    entry.diffContextLines = plan.diffContextLines;
                    entry.diffPatchBytes =
                        result.value(QStringLiteral("bytes")).toInt(0);
                    entry.diffTruncated =
                        result.value(QStringLiteral("truncated")).toBool(false);
                }
                m_toolCache.insert(plan.cacheKey, entry);
                m_toolCacheBytes += encoded.size();
                // Whole-file results get an extra alias key, so either limit spelling (omitted or
                // 420) can reuse them; bytes are counted once and removed by path on invalidation
                if (!plan.wholeFileKey.isEmpty()
                    && result.value(QStringLiteral("start_line")).toInt() <= 1
                    && !result.value(QStringLiteral("truncated")).toBool()) {
                    CachedToolResult alias = entry;
                    alias.bytes = 0;
                    m_toolCache.insert(plan.wholeFileKey, alias);
                }
            }
        }
        recordToolResult(plan.id, plan.requested, plan.executedName, true, false, elapsedMs,
                         result, plan.normalizedArgs);
    };

    while (m_nextCallIndex < m_pendingCalls.size()) {
        const int callIndex = m_nextCallIndex;
        Plan plan;
        planCall(m_pendingCalls.at(callIndex).toObject(), callIndex, plan);
        ++m_nextCallIndex;

        if (!plan.argsValid) {
            // Bad arguments still need a result, otherwise the conversation breaks and the model retries in place
            recordToolResult(
                plan.id, plan.requested, QString(), false, false, -1,
                QJsonObject{{QStringLiteral("error"),
                             QStringLiteral("invalid arguments JSON: ") + plan.argsError},
                            {QStringLiteral("raw_arguments"),
                             plan.rawArguments.toString().left(512)}});
            continue;
        }

        if (plan.executedName.isEmpty()) {
            QJsonArray available;
            for (const Tool &registered : m_tools)
                available.append(registered.name);
            recordToolResult(plan.id, plan.requested, QString(), true, false, -1,
                             QJsonObject{{QStringLiteral("error"),
                                          QStringLiteral("unknown tool: ") + plan.requested},
                                         {QStringLiteral("available_tools"), available}});
            continue;
        }

        // Repeated call with the same tool + semantic arguments: while the first result is still in
        // context, reply with a short pointer, neither executing again nor resending the body. When
        // the model repeats git diff / read_file on the same code, the body keeps being resent after
        // round aging, which is the most expensive waste in long tasks.
        const auto suppressedRepeat = [this](const Plan &candidate, QString *ownerId,
                                             qint64 *ownerBytes) {
            const QString owner =
                m_repeatOwner.value(repeatKeyFor(candidate.executedName, candidate.normalizedArgs));
            qint64 bytes = 0;
            if (owner.isEmpty() || owner == candidate.id || !toolResultLive(owner, &bytes))
                return false;
            if (ownerId)
                *ownerId = owner;
            if (ownerBytes)
                *ownerBytes = bytes;
            return true;
        };
        QString repeatOwner;
        qint64 repeatOwnerBytes = 0;
        if (suppressedRepeat(plan, &repeatOwner, &repeatOwnerBytes)) {
            pinToolResult(repeatKeyFor(plan.executedName, plan.normalizedArgs), repeatOwner,
                          repeatOwnerBytes);
            QJsonObject stub{
                {QStringLiteral("repeated_call"), true},
                {QStringLiteral("unchanged"), true},
                {QStringLiteral("same_as_call_id"), repeatOwner},
                {QStringLiteral("note"),
                 QStringLiteral("identical to an earlier call in this conversation; that result "
                                "is still above and has been kept. Reuse it instead of running "
                                "this again. Change an argument if you need a different result.")}};
            const QString path = plan.normalizedArgs.value(QStringLiteral("path")).toString();
            if (!path.isEmpty())
                stub.insert(QStringLiteral("path"), path);
            recordToolResult(plan.id, plan.requested, plan.executedName, true, true, -1, stub,
                             plan.normalizedArgs);
            continue;
        }

        emit status(tr("Running tool: %1").arg(plan.requested));

        if (plan.asyncFn) {
            // Async tool batch (B3): start the async calls that follow, are also parallelizable
            // (have a group key) and do not share a key, all at once and continue when the batch is
            // done. Exclusive tools (empty key, e.g. commit_edits) or tools without a group key
            // still run alone and wait for their done callback.
            QVector<Plan> batch;
            batch.append(plan);
            QSet<QString> batchKeys;
            batchKeys.insert(repeatKeyFor(plan.executedName, plan.normalizedArgs));
            if (!plan.asyncGroupKey.isEmpty()) {
                QSet<QString> groups;
                groups.insert(plan.asyncGroupKey);
                while (batch.size() < kMaxParallelAsyncTools
                       && m_nextCallIndex < m_pendingCalls.size()) {
                    Plan next;
                    planCall(m_pendingCalls.at(m_nextCallIndex).toObject(), m_nextCallIndex, next);
                    const QString nextKey =
                        repeatKeyFor(next.executedName, next.normalizedArgs);
                    if (!next.argsValid || next.executedName.isEmpty() || !next.asyncFn
                        || next.asyncGroupKey.isEmpty() || groups.contains(next.asyncGroupKey)
                        || batchKeys.contains(nextKey)
                        || suppressedRepeat(next, nullptr, nullptr))
                        break;
                    ++m_nextCallIndex;
                    groups.insert(next.asyncGroupKey);
                    batchKeys.insert(nextKey);
                    batch.append(std::move(next));
                }
            }

            if (batch.size() == 1) {
                const Plan item = batch.first();
                QElapsedTimer toolTimer;
                toolTimer.start();
                // Guard against tool implementations calling done twice: record one result per call
                auto completed = std::make_shared<bool>(false);
                item.asyncFn(item.normalizedArgs, cancelToken(),
                             [this, completed, item, toolTimer](const QJsonObject &result) {
                    if (*completed)
                        return;
                    *completed = true;
                    if (!m_active || m_cancelled)
                        return;
                    recordToolResult(item.id, item.requested, item.executedName, true, false,
                                     toolTimer.elapsed(), result, item.normalizedArgs);
                    m_roundHadFreshResult = true;
                    // Async tools have side effects by default (e.g. running commands): the scope is
                    // unknown, so the whole cache is invalidated; implementations may mark read_only
                    // explicitly (read-only commands), which keeps the cache and avoids re-reading
                    if (!result.value(QStringLiteral("read_only")).toBool())
                        invalidateToolCache();
                    // The callback may come from a deep call stack; return to the event loop asynchronously before continuing
                    QTimer::singleShot(0, this, &AgentLoop::runNextToolCall);
                });
                return; // wait for the done callback
            }

            // Several parallelizable async calls: start them all and return to the main loop when the last one finishes.
            // Results are written back in completion order; tool_call_id keeps the message structure complete.
            emit status(tr("Running %1 asynchronous tools in parallel…").arg(batch.size()));
            auto remaining = std::make_shared<int>(batch.size());
            for (const Plan &item : batch) {
                auto toolTimer = std::make_shared<QElapsedTimer>();
                toolTimer->start();
                auto completed = std::make_shared<bool>(false);
                item.asyncFn(item.normalizedArgs, cancelToken(),
                             [this, item, toolTimer, completed, remaining](
                                 const QJsonObject &result) {
                    if (*completed)
                        return;
                    *completed = true;
                    if (!m_active || m_cancelled)
                        return;
                    recordToolResult(item.id, item.requested, item.executedName, true, false,
                                     toolTimer->elapsed(), result, item.normalizedArgs);
                    m_roundHadFreshResult = true;
                    if (!result.value(QStringLiteral("read_only")).toBool())
                        invalidateToolCache();
                    if (--(*remaining) == 0)
                        QTimer::singleShot(0, this, &AgentLoop::runNextToolCall);
                });
            }
            return; // wait for the whole batch
        }

        // Dedup within one response by "tool name + normalized arguments": the model often repeats a query
        if (plan.cacheable) {
            const auto cached = m_toolCache.constFind(plan.cacheKey);
            if (cached != m_toolCache.constEnd()) {
                QJsonObject result = cached.value().result;
                result.insert(QStringLiteral("cached"), true);
                recordToolResult(plan.id, plan.requested, plan.executedName, true, true, -1,
                                 result, plan.normalizedArgs);
                continue;
            }

            // Whole-file re-read: with offset=1/omitted and a limit covering the whole file, reuse what was already read.
            // Only caches that read to the end of the file qualify; paged reads still run with the original arguments.
            if (!plan.wholeFileKey.isEmpty()) {
                const auto whole = m_toolCache.constFind(plan.wholeFileKey);
                if (whole != m_toolCache.constEnd()) {
                    const QJsonObject &cachedResult = whole.value().result;
                    const int totalLines =
                        cachedResult.value(QStringLiteral("total_lines")).toInt();
                    if (plan.requestedLimit <= 0 || plan.requestedLimit >= totalLines) {
                        QJsonObject result = cachedResult;
                        result.insert(QStringLiteral("cached"), true);
                        recordToolResult(plan.id, plan.requested, plan.executedName, true, true,
                                         -1, result, plan.normalizedArgs);
                        continue;
                    }
                }
            }

            // git_diff coverage reuse for the same target: while path/staged has not been written,
            // a narrower request (fewer context_lines and max_bytes still fits the old full diff)
            // reuses the earlier result directly, avoiding re-running git and resending the same
            // diff just because max_bytes changed slightly.
            if (!plan.diffTargetKey.isEmpty()) {
                QString bestKey;
                int bestContext = -1;
                for (auto it = m_toolCache.constBegin(); it != m_toolCache.constEnd(); ++it) {
                    const CachedToolResult &entry = it.value();
                    if (entry.diffTargetKey != plan.diffTargetKey || entry.diffTruncated)
                        continue;
                    if (entry.diffContextLines < plan.diffContextLines)
                        continue;
                    if (entry.diffPatchBytes > plan.diffMaxBytes)
                        continue;
                    if (bestKey.isEmpty() || entry.diffContextLines < bestContext) {
                        bestKey = it.key();
                        bestContext = entry.diffContextLines;
                    }
                }
                if (!bestKey.isEmpty()) {
                    QJsonObject result = m_toolCache.constFind(bestKey).value().result;
                    result.insert(QStringLiteral("cached"), true);
                    result.insert(QStringLiteral("coverage_reused"), true);
                    if (bestContext > plan.diffContextLines) {
                        result.insert(QStringLiteral("note"),
                                      QStringLiteral("reused an earlier full diff for the same "
                                                     "path/staged scope; it has %1 context lines "
                                                     "and fits the requested max_bytes budget")
                                          .arg(bestContext));
                    }
                    recordToolResult(plan.id, plan.requested, plan.executedName, true, true, -1,
                                     result, plan.normalizedArgs);
                    continue;
                }
            }

            // Read tools update the session-level coverage table, so run them serially, never on parallel threads.
            if (statefulReadTool(plan.executedName)) {
                QElapsedTimer toolTimer;
                toolTimer.start();
                const QJsonObject result = plan.fn(plan.normalizedArgs);
                remember(plan, result, toolTimer.elapsed());
                continue;
            }

            // Read-only batching: run the following synchronous calls that are cacheable and have no
            // cache hit in one parallel batch. Stop at any call that has side effects, is async, has
            // bad arguments or hits the cache, and hand it back to the main loop in the original order.
            QVector<Plan> batch;
            batch.append(plan);
            QSet<QString> syncBatchKeys;
            syncBatchKeys.insert(repeatKeyFor(plan.executedName, plan.normalizedArgs));
            while (batch.size() < kMaxParallelReadOnlyTools
                   && m_nextCallIndex < m_pendingCalls.size()) {
                Plan next;
                planCall(m_pendingCalls.at(m_nextCallIndex).toObject(), m_nextCallIndex, next);
                const QString nextKey = repeatKeyFor(next.executedName, next.normalizedArgs);
                if (!next.argsValid || next.executedName.isEmpty() || !next.cacheable
                    || m_toolCache.contains(next.cacheKey) || syncBatchKeys.contains(nextKey)
                    || suppressedRepeat(next, nullptr, nullptr))
                    break;
                ++m_nextCallIndex;
                syncBatchKeys.insert(nextKey);
                batch.append(std::move(next));
            }

            if (batch.size() == 1) {
                QElapsedTimer toolTimer;
                toolTimer.start();
                const QJsonObject result = batch.first().fn(batch.first().normalizedArgs);
                remember(batch.first(), result, toolTimer.elapsed());
                continue;
            }

            emit status(tr("Running %1 read-only tools in parallel…").arg(batch.size()));
            QVector<ReadOnlyJob> jobs;
            jobs.reserve(batch.size());
            for (const Plan &item : batch) {
                const ToolFn fn = item.fn;
                const QJsonObject args = item.normalizedArgs;
                jobs.append(ReadOnlyJob{[fn, args]() { return fn(args); }});
            }

            QPointer<AgentLoop> self(this);
            auto *watcher = new QFutureWatcher<ReadOnlyOutcome>(this);
            connect(watcher, &QFutureWatcher<ReadOnlyOutcome>::finished, this,
                    [this, self, watcher, batch, remember]() {
                watcher->deleteLater();
                if (!self || !m_active || m_cancelled)
                    return;
                const auto outcomes = watcher->future().results();
                for (int i = 0; i < batch.size() && i < outcomes.size(); ++i)
                    remember(batch.at(i), outcomes.at(i).result, outcomes.at(i).elapsedMs);
                QTimer::singleShot(0, this, &AgentLoop::runNextToolCall);
            });
            watcher->setFuture(QtConcurrent::mapped(jobs, &runReadOnlyJob));
            return; // continue after the batch completes
        }

        // Synchronous tool with side effects: run serially, invalidating only the affected paths' cache
        QElapsedTimer toolTimer;
        toolTimer.start();
        const QJsonObject result = plan.fn(plan.normalizedArgs);
        recordToolResult(plan.id, plan.requested, plan.executedName, true, false,
                         toolTimer.elapsed(), result, plan.normalizedArgs);
        m_roundHadFreshResult = true;
        invalidateToolCache(changedPathOf(plan.normalizedArgs, result));
    }

    finishToolRound();
}

void AgentLoop::finishToolRound()
{
    if (!m_active || m_cancelled)
        return;

    m_pendingCalls = QJsonArray();
    m_nextCallIndex = 0;
    m_toolBatchActive = false;

    // Several consecutive rounds of fully cached tool calls mean the model is going in circles
    // (re-reading the same files). One convergence nudge is cheaper than burning the hard limit and
    // does not discard work already done.
    if (!m_roundHadFreshResult) {
        if (++m_redundantRounds >= kRedundantRoundLimit && !m_convergeRequested) {
            m_convergeRequested = true;
            m_messages.append(QJsonObject{
                {QStringLiteral("role"), QStringLiteral("user")},
                {QStringLiteral("content"),
                 QStringLiteral("No progress notice: your recent tool calls all returned cached "
                                "results, so no new information was produced. Stop repeating the "
                                "same reads/searches. Use the results you already have and either "
                                "make the remaining edit or write the final answer now.")}});
            qCInfo(lcAgent, "event=no_progress round=%d streak=%d", m_round, m_redundantRounds);
            emit status(tr("Several rounds of tool calls made no progress; asking the model to answer from"
                           " the results so far"));
        }
    } else {
        m_redundantRounds = 0;
    }
    m_roundHadFreshResult = false;

    if (m_repeatNoticePending && !m_convergeRequested) {
        m_convergeRequested = true;
        m_messages.append(QJsonObject{
            {QStringLiteral("role"), QStringLiteral("user")},
            {QStringLiteral("content"),
             QStringLiteral("Repeat notice: you are reading the same file repeatedly or "
                            "repeating the same failing call, and no new information is being "
                            "produced. Stop repeating. Use the results you already have and "
                            "either make the remaining edit or write the final answer now.")}});
        qCInfo(lcAgent, "event=repeat_no_progress round=%d", m_round);
        emit status(tr("Repeated reads or repeated failures detected; asking the model to answer from"
                       " the results so far"));
    }
    m_repeatNoticePending = false;

    // Tool batch boundary reached: wrap up with the suspension semantics from A.4, without cutting mid-call.
    // It follows the same wrap-up path as hitting the limit directly: staged patches are kept but not committed.
    if (m_finalizePending) {
        m_finalizePending = false;
        const QString reason = m_finalizeReason;
        m_finalizeReason.clear();
        m_suppressStagedCommit = true;
        suspend(reason);
        requestFinalAnswer(reason);
        return;
    }

    // Context trimming is performed uniformly in postRound() against the model window budget
    emit status(tr("Waiting for the model…"));
    sendNext();
}

void AgentLoop::unpinRead(const QString &path, const QString &callId)
{
    if (!m_pinnedReadCallIds.contains(callId))
        return;
    const qint64 bytes = m_pinnedReadBytesById.take(callId);
    m_pinnedReadCallIds.remove(callId);
    QStringList &ids = m_pinnedReadIdsByPath[path];
    ids.removeAll(callId);
    m_pinnedReadTotalBytes -= bytes;
    m_pinnedReadBytesByPath[path] -= bytes;
    if (ids.isEmpty()) {
        m_pinnedReadIdsByPath.remove(path);
        m_pinnedReadBytesByPath.remove(path);
        m_pinnedReadPathOrder.removeAll(path);
    } else if (m_pinnedReadBytesByPath.value(path) < 0) {
        m_pinnedReadBytesByPath[path] = 0;
    }
    if (m_pinnedReadTotalBytes < 0)
        m_pinnedReadTotalBytes = 0;
}

void AgentLoop::pinToolResult(const QString &group, const QString &callId, qint64 bytes)
{
    if (group.isEmpty() || callId.isEmpty())
        return;
    if (bytes <= 0 || bytes > kPinnedReadMaxBytes)
        return; // a single oversized segment is not pinned, so one result cannot eat the whole allowance
    if (m_pinnedReadCallIds.contains(callId))
        return;

    if (!m_pinnedReadPathOrder.contains(group))
        m_pinnedReadPathOrder.append(group);
    m_pinnedReadIdsByPath[group].append(callId);
    m_pinnedReadCallIds.insert(callId);
    m_pinnedReadBytesById.insert(callId, bytes);
    m_pinnedReadBytesByPath[group] += bytes;
    m_pinnedReadTotalBytes += bytes;

    // Per-group allowance: evict that group's oldest segment.
    while (m_pinnedReadBytesByPath.value(group) > kPinnedReadMaxBytes) {
        const QStringList current = m_pinnedReadIdsByPath.value(group);
        if (current.isEmpty())
            break;
        unpinRead(group, current.first());
    }

    // Global allowance: starting from the oldest pinned group, evict its oldest segment.
    while (m_pinnedReadTotalBytes > kPinnedReadTotalBytes
           && !m_pinnedReadPathOrder.isEmpty()) {
        const QString oldestGroup = m_pinnedReadPathOrder.first();
        const QStringList oldestIds = m_pinnedReadIdsByPath.value(oldestGroup);
        if (oldestIds.isEmpty()) {
            m_pinnedReadIdsByPath.remove(oldestGroup);
            m_pinnedReadBytesByPath.remove(oldestGroup);
            m_pinnedReadPathOrder.removeFirst();
            continue;
        }
        unpinRead(oldestGroup, oldestIds.first());
    }
    qCInfo(lcAgent, "event=pin_result group=%s bytes=%lld pinned=%d total_bytes=%lld",
           qUtf8Printable(group.left(80)), static_cast<long long>(bytes),
           int(m_pinnedReadCallIds.size()),
           static_cast<long long>(m_pinnedReadTotalBytes));
}

bool AgentLoop::toolResultLive(const QString &callId, qint64 *bytes) const
{
    if (callId.isEmpty())
        return false;
    for (const QJsonValue &value : m_messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("tool"))
            continue;
        if (message.value(QStringLiteral("tool_call_id")).toString() != callId)
            continue;
        const QString content = message.value(QStringLiteral("content")).toString();
        if (content.isEmpty())
            return false;
        const QJsonObject parsed = QJsonDocument::fromJson(content.toUtf8()).object();
        if (parsed.value(QStringLiteral("older_result")).toBool()
            || parsed.value(QStringLiteral("truncated")).toBool())
            return false;
        if (bytes)
            *bytes = content.toUtf8().size();
        return true;
    }
    return false;
}

void AgentLoop::noteReadForPinning(const QString &callId, const QJsonObject &result)
{
    if (callId.isEmpty())
        return;
    const QString path = result.value(QStringLiteral("path")).toString();
    if (path.isEmpty())
        return;
    const QString source = result.value(QStringLiteral("source")).toString();
    if (!(source.isEmpty() || source == QLatin1String("disk")))
        return;
    if (result.value(QStringLiteral("pending")).toBool()
        || result.value(QStringLiteral("unchanged")).toBool()
        || result.value(QStringLiteral("older_result")).toBool()
        || result.value(QStringLiteral("truncated")).toBool())
        return;

    const int reads = ++m_readCallCounts[path];
    rememberReadEvidence(callId, result);
    if (reads < 2)
        return; // a first read ages normally; only repeated reads deserve the resident allowance

    // Pin repeated reads so the latest body of the same file is not aged into a stub.
    // Source text for compaction does not depend on this: prepareRollingSummary uses m_readEvidence.
    pinToolResult(path, callId,
                  QJsonDocument(result).toJson(QJsonDocument::Compact).size());
}

void AgentLoop::rememberReadEvidence(const QString &callId, const QJsonObject &result)
{
    const QString path = result.value(QStringLiteral("path")).toString();
    const QString content = result.value(QStringLiteral("content")).toString();
    if (path.isEmpty() || content.isEmpty() || content.size() > kPinnedReadMaxBytes)
        return;

    ReadEvidence evidence;
    evidence.path = path;
    evidence.callId = callId;
    evidence.startLine = result.value(QStringLiteral("start_line")).toInt();
    evidence.endLine = result.value(QStringLiteral("end_line")).toInt();
    evidence.content = content;

    const auto existing = m_readEvidence.find(path);
    if (existing != m_readEvidence.end()) {
        m_readEvidenceBytes -= existing->content.size();
        m_readEvidenceOrder.removeAll(path);
    }
    m_readEvidence.insert(path, evidence);
    m_readEvidenceOrder.append(path);
    m_readEvidenceBytes += content.size();

    // The global cap evicts by least recently updated file, so the evidence block cannot grow forever.
    while (m_readEvidenceBytes > kPinnedReadTotalBytes && !m_readEvidenceOrder.isEmpty()) {
        const QString oldest = m_readEvidenceOrder.takeFirst();
        const auto it = m_readEvidence.find(oldest);
        if (it == m_readEvidence.end())
            continue;
        m_readEvidenceBytes -= it->content.size();
        m_readEvidence.erase(it);
    }
}

void AgentLoop::recordToolResult(const QString &callId, const QString &requestedName,
                                 const QString &executedName, bool argsValid, bool cacheHit,
                                 qint64 elapsedMs, const QJsonObject &result,
                                 const QJsonObject &args)
{
    bool truncated = false;
    const QString content = encodeToolResult(result, &truncated);
    ++m_toolCallCount;
    m_messages.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")},
                                  {QStringLiteral("tool_call_id"), callId},
                                  {QStringLiteral("content"), content}});

    const int resultBytes = content.toUtf8().size();
    const QString resultError =
        errorMessage(result.value(QStringLiteral("error"))).simplified();

    // Repeated-research statistics: the same semantic arguments submitted again within one
    // response. Suppressible read-only calls are blocked by runNextToolCall; commands that cannot
    // be suppressed still run and are only measured here, for the run report.
    if (argsValid && resultError.isEmpty()
        && !result.value(QStringLiteral("repeated_call")).toBool()) {
        const QString callKey = repeatKeyFor(executedName, args);
        if (m_seenCallRounds.contains(callKey)) {
            ++m_duplicateCalls;
            m_duplicateBytes += resultBytes;
        } else {
            m_seenCallRounds.insert(callKey, m_round);
        }
        if (executedName == QLatin1String("run_command"))
            m_commandBytes += resultBytes;
    }

    // Semantic duplicate statistics: even if arguments are slightly tweaked (max_bytes/context_lines/limit
    // etc.), the same target or overlapping read_file line ranges still count as repeated research.
    if (argsValid && resultError.isEmpty()) {
        if (executedName == QLatin1String("read_file")) {
            QString path = result.value(QStringLiteral("path")).toString().trimmed();
            if (path.isEmpty())
                path = args.value(QStringLiteral("path")).toString().trimmed();
            if (!path.isEmpty()) {
                path = QDir::fromNativeSeparators(QDir::cleanPath(path));
                const QVector<QPair<int, int>> wanted = requestedReadRanges(args);
                QVector<QPair<int, int>> &seen = m_seenReadRanges[path];
                qint64 overlapLines = 0;
                for (const QPair<int, int> &want : wanted) {
                    for (const QPair<int, int> &range : seen) {
                        const int first = qMax(want.first, range.first);
                        const int last = qMin(want.second, range.second);
                        if (first <= last)
                            overlapLines += last - first + 1;
                    }
                }
                if (overlapLines > 0) {
                    ++m_repeatedTargetCalls;
                    m_repeatedTargetBytes += resultBytes;
                    m_overlapReadBytes += resultBytes;
                }
                QVector<QPair<int, int>> merged = seen;
                merged.append(wanted);
                seen = mergeReadRanges(std::move(merged));
            }
        } else {
            const QString targetKey = semanticTargetKey(executedName, args);
            if (!targetKey.isEmpty()) {
                if (m_seenTargetRounds.contains(targetKey)) {
                    ++m_repeatedTargetCalls;
                    m_repeatedTargetBytes += resultBytes;
                } else {
                    m_seenTargetRounds.insert(targetKey, m_round);
                }
            }
        }
    }

    // Suppressing identical calls: when a read-only result repeats within this response, later
    // calls neither execute nor resend the body; runNextToolCall simply returns a short pointer to
    // the first result. The latest body is registered here, pinned on its second appearance, so
    // from the third time on there is a resident result to point at.
    if (argsValid && resultError.isEmpty()
        && !result.value(QStringLiteral("repeated_call")).toBool()
        && repeatableTool(executedName, result)) {
        const QString repeatKey = repeatKeyFor(executedName, args);
        if (m_seenRepeatKeys.contains(repeatKey))
            pinToolResult(repeatKey, callId, resultBytes);
        m_seenRepeatKeys.insert(repeatKey);
        m_repeatOwner.insert(repeatKey, callId);
    }
    if (executedName == QLatin1String("read_file") && argsValid && resultError.isEmpty())
        noteReadForPinning(callId, result);
    // Command tools signal failure via exit_code/timed_out with no top-level error; normalize that
    // to ok here while keeping the original fields, otherwise non-zero exits and timeouts show up
    // as success in the trace.
    const QJsonValue exitCode = result.value(QStringLiteral("exit_code"));
    const bool hasExitCode = exitCode.isDouble();
    const bool timedOut = result.value(QStringLiteral("timed_out")).toBool();
    bool commandOk = true;
    if (hasExitCode) {
        const int code = exitCode.toInt(-1);
        const bool reportedOk = result.value(QStringLiteral("ok")).toBool(code == 0);
        commandOk = code == 0 && !timedOut && reportedOk;
    }
    // C1: fold tool results into structured task state that survives rolling compaction.
    if (argsValid) {
        const QString resultPath = result.value(QStringLiteral("path")).toString();
        const auto recordPatch = [this, &result, &resultError, &resultPath](const QString &op) {
            const bool applied = result.value(QStringLiteral("applied")).toBool();
            if (resultError.isEmpty() && applied) {
                recordChangedFile(resultPath, op,
                                  result.value(QStringLiteral("added_lines")).toInt(),
                                  result.value(QStringLiteral("removed_lines")).toInt());
            } else {
                recordFailure(QStringLiteral("patch"), resultPath,
                              resultError.isEmpty() ? QStringLiteral("not applied") : resultError);
            }
        };
        if (executedName == QLatin1String("apply_patch"))
            recordPatch(QStringLiteral("modify"));
        else if (executedName == QLatin1String("create_file"))
            recordPatch(QStringLiteral("add"));
        else if (executedName == QLatin1String("delete_file"))
            recordPatch(QStringLiteral("delete"));

        if (executedName == QLatin1String("run_command")
            || executedName == QLatin1String("run_build")
            || executedName == QLatin1String("run_tests")
            || executedName == QLatin1String("diagnostics")) {
            const bool skipped = result.value(QStringLiteral("no_tests")).toBool();
            if (!skipped) {
                QString target = args.value(QStringLiteral("command")).toString();
                if (target.isEmpty())
                    target = args.value(QStringLiteral("path")).toString();
                if (target.isEmpty())
                    target = executedName;
                const bool ok = resultError.isEmpty() && commandOk;
                const QString digest = ok ? QString() : agedResultDigest(result);
                const QStringList failedTests = ok ? QStringList() : failedTestNames(result);
                recordVerification(executedName, target, ok,
                                   hasExitCode ? exitCode.toInt() : -1, digest, failedTests);
                if (!ok)
                    recordFailure(executedName, target,
                                  resultError.isEmpty() ? digest : resultError);
            }
        }
    }

    // Promote existing execution data into a signal the UI uses to show the collapsible tool trace
    QJsonObject event{
        {QStringLiteral("tool"), requestedName},
        {QStringLiteral("executed"), executedName},
        {QStringLiteral("args"), summarizeToolArgs(args)},
        {QStringLiteral("args_ok"), argsValid},
        {QStringLiteral("ok"), argsValid && resultError.isEmpty() && commandOk},
        {QStringLiteral("cached"), cacheHit},
        {QStringLiteral("truncated"), truncated},
        {QStringLiteral("result_bytes"), resultBytes},
        {QStringLiteral("elapsed_ms"), elapsedMs},
        // For review: elapsed_ms alone cannot reconstruct ordering, so add wall-clock time and round
        {QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("round"), m_round},
    };
    if (hasExitCode)
        event.insert(QStringLiteral("exit_code"), exitCode.toInt());
    // run_tests returns ok=false + no_tests with 0 tests: the UI tells 「未发现测试」 apart from failure that way
    if (result.value(QStringLiteral("no_tests")).toBool())
        event.insert(QStringLiteral("no_tests"), true);
    if (result.contains(QStringLiteral("build_dir")))
        event.insert(QStringLiteral("build_dir"),
                     result.value(QStringLiteral("build_dir")).toString());
    if (result.contains(QStringLiteral("timed_out")))
        event.insert(QStringLiteral("timed_out"), timedOut);
    if (!resultError.isEmpty())
        event.insert(QStringLiteral("error"), resultError.left(160));
    if (executedName == QLatin1String("apply_patch")
        || executedName == QLatin1String("create_file")
        || executedName == QLatin1String("delete_file")) {
        event.insert(QStringLiteral("path"), result.value(QStringLiteral("path")).toString());
    }
    // commit_edits writes several files at once: emit the file name array too, so the UI can build
    // the 「提交 N 个文件」 summary (replayed across restarts)
    if (executedName == QLatin1String("commit_edits")) {
        const QJsonValue files = result.value(QStringLiteral("files"));
        if (files.isArray())
            event.insert(QStringLiteral("files"), files);
    }
    // Discarding staged edits emits the file list too, for the UI's 「丢弃 N 个暂存文件」 summary
    if (executedName == QLatin1String("discard_staged_edits")) {
        const QJsonValue files = result.value(QStringLiteral("discarded"));
        if (files.isArray())
            event.insert(QStringLiteral("files"), files);
    }
    for (const char *key : {"added_lines", "removed_lines"}) {
        const QJsonValue value = result.value(QLatin1String(key));
        if (value.isDouble())
            event.insert(QLatin1String(key), value);
    }
    // For review: the summary keeps a single field, losing key arguments such as
    // offset/limit/directory/workdir/regex, so add a compact full copy of the arguments (bounded):
    // enough to spot argument misuse without noticeably bloating the session file.
    if (!args.isEmpty())
        event.insert(QStringLiteral("args_json"), boundedCompactJson(args, kMaxTraceArgsChars));
    // Failures and empty results keep some raw text: otherwise a later review cannot tell a broken
    // tool from wrong arguments or a genuine no-match.
    // Command tools keep head and tail output even on success, so 「测试通过 / 构建通过」 can be verified later.
    const bool commandLike = executedName == QLatin1String("run_command")
        || executedName == QLatin1String("run_build")
        || executedName == QLatin1String("run_tests");
    if (commandLike && result.contains(QStringLiteral("exit_code"))) {
        event.insert(QStringLiteral("result_excerpt"),
                     commandResultExcerpt(result, kMaxTraceExcerptChars));
    } else if (commandLike || !argsValid || !resultError.isEmpty() || !commandOk
               || looksEmptyResult(result)) {
        event.insert(QStringLiteral("result_excerpt"),
                     boundedCompactJson(result, kMaxTraceExcerptChars));
    } else if (executedName == QLatin1String("read_file") && argsValid) {
        // A successful read_file never kept raw text before, so a review could not see what the model actually read.
        // Record only the path, line range and first line: enough to locate the evidence without bloating the session file.
        QJsonObject excerpt{
            {QStringLiteral("path"), result.value(QStringLiteral("path"))},
            {QStringLiteral("start_line"), result.value(QStringLiteral("start_line"))},
            {QStringLiteral("end_line"), result.value(QStringLiteral("end_line"))},
        };
        const QJsonArray segments = result.value(QStringLiteral("segments")).toArray();
        if (!segments.isEmpty()) {
            QJsonArray ranges;
            for (const QJsonValue &value : segments) {
                const QJsonObject segment = value.toObject();
                ranges.append(QJsonArray{segment.value(QStringLiteral("start_line")),
                                         segment.value(QStringLiteral("end_line"))});
            }
            excerpt.insert(QStringLiteral("ranges"), ranges);
        }
        const QString content = result.value(QStringLiteral("content")).toString();
        if (!content.isEmpty())
            excerpt.insert(QStringLiteral("first_line"),
                           content.section(QLatin1Char('\n'), 0, 0).left(160));
        event.insert(QStringLiteral("result_excerpt"),
                     boundedCompactJson(excerpt, kMaxTraceExcerptChars));
    }
    // Whether the command was auto-approved or user-confirmed: a review separates out time spent 「等待人工确认」
    const QString approval = result.value(QStringLiteral("approval")).toString();
    if (!approval.isEmpty())
        event.insert(QStringLiteral("approval"), approval);
    emit toolEvent(event);

    // Duplicate detection independent of cache hits: with slightly changed arguments the
    // "all-cached round" test never fires. Reading the same whole file 3 times, or failing the same
    // call twice with the same error, makes the model converge.
    if (!m_convergeRequested) {
        const bool failed =
            !argsValid || !resultError.isEmpty() || (hasExitCode && !commandOk);
        if (failed) {
            const QString key = QStringLiteral("fail\n") + executedName + QLatin1Char('\n')
                + summarizeToolArgs(args);
            if (++m_repeatCounts[key] >= 2)
                m_repeatNoticePending = true;
        } else if (executedName == QLatin1String("read_file")) {
            const QString path = result.value(QStringLiteral("path")).toString();
            const int start = result.value(QStringLiteral("start_line")).toInt();
            const int end = result.value(QStringLiteral("end_line")).toInt();
            // range results have no top-level start/end, only segments; a range read cannot count as
            // a whole-file read, otherwise three different ranges of one file would falsely trigger
            // the 「重复读取」 convergence.
            const bool rangesRead = result.contains(QStringLiteral("segments"));
            if (!rangesRead && start <= 1 && !result.value(QStringLiteral("truncated")).toBool()) {
                const QString key = QStringLiteral("read_whole\n") + path;
                if (++m_repeatCounts[key] >= 3)
                    m_repeatNoticePending = true;
            }
            // Overlapping windows: offset/limit change every time, so neither the cache nor the
            // "whole-file re-read" test catches them.
            // Accumulate read lines per file; over 3x the file length (or 3000 lines) counts as
            // flipping through the same file repeatedly.
            // range mode has no top-level start/end, so sum the segments instead.
            qint64 lines = qMax(0, end - start + 1);
            const QJsonArray segments = result.value(QStringLiteral("segments")).toArray();
            for (const QJsonValue &value : segments) {
                const QJsonObject segment = value.toObject();
                const qint64 segStart = segment.value(QStringLiteral("start_line")).toInt();
                const qint64 segEnd = segment.value(QStringLiteral("end_line")).toInt();
                lines += qMax<qint64>(0, segEnd - segStart + 1);
            }
            const int total = result.value(QStringLiteral("total_lines")).toInt();
            if (!path.isEmpty() && lines > 0) {
                const qint64 seen = (m_readLineTotals[path] += lines);
                if ((total > 0 && seen >= qint64(total) * 3) || seen >= 3000)
                    m_repeatNoticePending = true;
            }
        }
    }

    // Cross-response evidence summary: record only file reads/outline queries that really came from
    // disk. Staged content and unsaved editor content do not match the on-disk mtime and would
    // mislead the next response; writes even less so.
    const bool fileRead = executedName == QLatin1String("read_file")
        || executedName == QLatin1String("file_outline");
    if (fileRead && argsValid && resultError.isEmpty()) {
        QString evidencePath = result.value(QStringLiteral("path")).toString();
        if (evidencePath.isEmpty())
            evidencePath = result.value(QStringLiteral("file")).toString();
        const QString source = result.value(QStringLiteral("source")).toString();
        const bool fromDisk = source.isEmpty() || source == QLatin1String("disk");
        if (!evidencePath.isEmpty() && fromDisk) {
            const QJsonValue totalLines = result.value(QStringLiteral("total_lines"));
            const QJsonArray segments = result.value(QStringLiteral("segments")).toArray();
            if (!segments.isEmpty()) {
                // range mode: register each segment separately so the exact line ranges can be reused on resume.
                for (const QJsonValue &value : segments) {
                    const QJsonObject segment = value.toObject();
                    emit evidenceObserved(QJsonObject{
                        {QStringLiteral("path"), evidencePath},
                        {QStringLiteral("tool"), executedName},
                        {QStringLiteral("start_line"),
                         segment.value(QStringLiteral("start_line"))},
                        {QStringLiteral("end_line"), segment.value(QStringLiteral("end_line"))},
                        {QStringLiteral("total_lines"), totalLines},
                    });
                }
            } else {
                emit evidenceObserved(QJsonObject{
                    {QStringLiteral("path"), evidencePath},
                    {QStringLiteral("tool"), executedName},
                    {QStringLiteral("start_line"), result.value(QStringLiteral("start_line"))},
                    {QStringLiteral("end_line"), result.value(QStringLiteral("end_line"))},
                    {QStringLiteral("total_lines"), totalLines},
                });
            }
        }
    }

    const QByteArray executedUtf8 = executedName.toUtf8();
    qCInfo(lcAgent,
           "event=tool round=%d name=%s executed=%s args_ok=%d cached=%d result_bytes=%d "
           "truncated=%d elapsed_ms=%lld",
           m_round, qUtf8Printable(requestedName),
           executedName.isEmpty() ? "-" : executedUtf8.constData(), argsValid ? 1 : 0,
           cacheHit ? 1 : 0, resultBytes, truncated ? 1 : 0,
           static_cast<long long>(elapsedMs));
}

void AgentLoop::onTimeout()
{
    if (!m_active || m_cancelled)
        return;
    if (m_finalizing) {
        // The wrap-up request itself timed out: keep the body and staged edits shown, do not fail the response
        m_suppressStagedCommit = true;
        finishWithNote(tr("The wrap-up answer timed out (over %1 seconds); the current result was kept.").arg(m_timeoutSec));
        return;
    }
    fail(tr("Tool call timed out (no reply within %1 seconds)").arg(m_timeoutSec));
}

void AgentLoop::onTotalTimeout()
{
    if (!m_active || m_cancelled)
        return;

    if (m_finalizePending) {
        // The batch never ends: wrap up as a fallback, so a hung tool cannot stall the long-running task
        m_suppressStagedCommit = true;
        finishWithNote(tr("Tools were still running when the active-time limit was reached; wrapped up and"
                          " kept the current result."));
        return;
    }

    const QString reason = tr("The cumulative active-time limit has been reached (%1 minutes)").arg(m_totalTimeoutMs / 60000);
    if (m_finalizing) {
        m_suppressStagedCommit = true;
        finishWithNote(tr("The active-time limit was reached and no wrap-up note could be generated; the"
                          " current result was kept."));
        return;
    }
    qCWarning(lcAgent, "event=total_timeout round=%d", m_round);

    // Do not cut mid-call while a tool batch is running: wait for the batch to end, then wrap up
    if (m_toolBatchActive) {
        m_finalizePending = true;
        m_finalizeReason = reason;
        // Give the batch a wrap-up grace period; hitting the limit again forces the wrap-up
        m_totalTimeout->start(60 * 1000);
        return;
    }

    // Waiting for the model's reply: drop the in-flight request first, then get a conclusion via the wrap-up request
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_timeout->stop();
    m_idleTimer->stop();
    m_retry->stop();
    resetStreamState();
    m_suppressStagedCommit = true;
    suspend(reason);
    requestFinalAnswer(reason);
}

void AgentLoop::fail(const QString &message)
{
    if (m_cancelled)
        return;
    // A failed semantic summary must not derail the main task: fall back to deterministic compaction and continue
    if (m_summaryMode) {
        m_summaryMode = false;
        m_summaryMessages = QJsonArray();
        qCWarning(lcAgent, "event=rolling_summary_failed round=%d reason=%s", m_round,
                  qUtf8Printable(message));
        compactHistoryRolling(QString());
        sendNext();
        return;
    }
    // A failed end state keeps no partial draft; the UI rolls it back uniformly
    discardStreamedText();
    m_cancelled = true;
    m_active = false;
    m_budgetPending = false;
    m_budgetReason.clear();
    m_timeout->stop();
    m_idleTimer->stop();
    m_totalTimeout->stop();
    m_retry->stop();
    resetStreamState();
    m_pendingCalls = QJsonArray();
    m_nextCallIndex = 0;
    fireCancel();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    writeRunState(QStringLiteral("failed"), message);
    qCWarning(lcAgent, "event=failed round=%d attempt=%d reason=%s", m_round, m_attempt,
              qUtf8Printable(message));
    reportUsage();
    emit failed(message);
}

void AgentLoop::reportUsage()
{
    // Active time counts only real work; wall-clock time includes waiting for the user, and the gap is the suspend time
    const qint64 activeMs = activeElapsedMs();
    const qint64 wallMs = m_runTimer.isValid() ? m_runTimer.elapsed() : -1;
    qCInfo(lcAgent,
           "event=usage prompt_tokens=%d completion_tokens=%d total_tokens=%d tools=%d "
           "rounds=%d active_ms=%lld wall_ms=%lld cached_tokens=%d cache_hit_pct=%.1f",
           m_usagePromptTokens, m_usageCompletionTokens, m_usageTotalTokens, m_toolCallCount,
           m_round, static_cast<long long>(activeMs), static_cast<long long>(wallMs),
           m_usageCachedTokens,
           m_usagePromptTokens > 0 ? 100.0 * m_usageCachedTokens / m_usagePromptTokens : 0.0);
    emit usage(m_usagePromptTokens, m_usageCompletionTokens, m_usageTotalTokens,
               m_toolCallCount, activeMs, wallMs, m_round);
}
