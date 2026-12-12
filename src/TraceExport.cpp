// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TraceExport.h"

#include "AiSessionStore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QVector>
#include <QtMath>

#include <algorithm>

namespace {

// Per-round summary: QMap keys are naturally ordered by round, so no extra sorting.
struct RoundAggregate
{
    qint64 toolCalls = 0;
    qint64 failedCalls = 0;
    qint64 elapsedMs = 0;
};

// Per-tool summary; elapsed keeps every raw duration so the median can be computed.
struct ToolAggregate
{
    QString name;
    qint64 count = 0;
    qint64 failed = 0;
    qint64 cached = 0;
    qint64 totalMs = 0;
    qint64 maxMs = 0;
    QVector<qint64> elapsed;
};

// Matches the UI: prefer the tool actually executed, fall back to the requested name.
QString toolName(const QJsonObject &event)
{
    QString name = event.value(QStringLiteral("executed")).toString();
    if (name.isEmpty())
        name = event.value(QStringLiteral("tool")).toString();
    if (name.isEmpty())
        name = QCoreApplication::translate("TraceExport","(unknown)");
    return name;
}

// elapsed_ms may be a number or a string, so go through toVariant.
// Negative values (missing/unknown duration) count as 0 so they do not skew totals or medians.
qint64 eventElapsed(const QJsonObject &event)
{
    const qint64 value =
        event.value(QStringLiteral("elapsed_ms")).toVariant().toLongLong();
    return value > 0 ? value : 0;
}

// Old sessions have no round field: they all count as round 0, producing a single round entry.
int eventRound(const QJsonObject &event)
{
    return event.value(QStringLiteral("round")).toInt(0);
}

// Median: odd count takes the middle value; even count averages the two middle values,
// rounded to whole milliseconds.
qint64 medianMs(QVector<qint64> values)
{
    if (values.isEmpty())
        return 0;
    std::sort(values.begin(), values.end());
    const int size = static_cast<int>(values.size());
    if (size % 2 == 1)
        return values.at(size / 2);
    const qint64 low = values.at(size / 2 - 1);
    const qint64 high = values.at(size / 2);
    return qRound((low + high) / 2.0);
}

// Markdown-safe text: truncate by character count first, then flatten newlines to spaces
// and escape pipes, so trace arguments cannot break a table or list item.
QString markdownSafe(const QString &text, int maxChars)
{
    QString value = text;
    if (maxChars > 0 && value.size() > maxChars)
        value = value.left(maxChars) + QStringLiteral("…");
    value.replace(QLatin1Char('\r'), QLatin1Char(' '));
    value.replace(QLatin1Char('\n'), QLatin1Char(' '));
    value.replace(QStringLiteral("|"), QStringLiteral("\\|"));
    return value;
}

QString firstNonEmpty(const QString &preferred, const QString &fallback)
{
    return preferred.isEmpty() ? fallback : preferred;
}

QString dateText(const QString &iso)
{
    return iso.isEmpty() ? QStringLiteral("-") : iso;
}

} // namespace

namespace TraceExport {

QJsonObject buildSessionTrace(const AiSession &session)
{
    qint64 userMessages = 0;
    qint64 assistantMessages = 0;
    qint64 traceMessages = 0;
    qint64 invalidTraces = 0;
    qint64 toolCalls = 0;
    qint64 failedCalls = 0;
    qint64 cachedCalls = 0;
    qint64 totalToolMs = 0;

    QJsonArray events;
    QMap<int, RoundAggregate> rounds; // keyed by round; iteration order is ascending
    QVector<ToolAggregate> toolList;
    QHash<QString, int> toolIndex; // tool name -> index in toolList

    for (const AiSessionMessage &message : session.messages) {
        if (message.role == QLatin1String("user")) {
            ++userMessages;
            continue;
        }
        if (message.role == QLatin1String("assistant")) {
            ++assistantMessages;
            continue;
        }
        if (message.role != QLatin1String("trace"))
            continue;
        ++traceMessages;

        // Only traces that parse into a JSON object count as a valid event; bad JSON goes
        // into invalid_traces and is excluded from all tool statistics.
        const QJsonDocument document = QJsonDocument::fromJson(message.text.toUtf8());
        if (!document.isObject()) {
            ++invalidTraces;
            continue;
        }

        const QJsonObject event = document.object();
        events.append(event); // keep the original object unmodified for machine analysis

        const bool ok = event.value(QStringLiteral("ok")).toBool(true);
        const bool cached = event.value(QStringLiteral("cached")).toBool();
        const qint64 elapsed = eventElapsed(event);
        const QString name = toolName(event);

        ++toolCalls;
        totalToolMs += elapsed;
        if (!ok)
            ++failedCalls;
        if (cached)
            ++cachedCalls;

        RoundAggregate &round = rounds[eventRound(event)];
        ++round.toolCalls;
        round.elapsedMs += elapsed;
        if (!ok)
            ++round.failedCalls;

        int index = toolIndex.value(name, -1);
        if (index < 0) {
            index = static_cast<int>(toolList.size());
            toolIndex.insert(name, index);
            toolList.append(ToolAggregate{name});
        }
        ToolAggregate &tool = toolList[index];
        ++tool.count;
        tool.totalMs += elapsed;
        tool.maxMs = qMax(tool.maxMs, elapsed);
        tool.elapsed.append(elapsed);
        if (!ok)
            ++tool.failed;
        if (cached)
            ++tool.cached;
    }

    // Slowest tools first: sort by total time descending, then count, then name, so the
    // output stays stable.
    std::sort(toolList.begin(), toolList.end(),
              [](const ToolAggregate &left, const ToolAggregate &right) {
                  if (left.totalMs != right.totalMs)
                      return left.totalMs > right.totalMs;
                  if (left.count != right.count)
                      return left.count > right.count;
                  return left.name < right.name;
              });

    QJsonArray roundArray;
    for (auto it = rounds.cbegin(); it != rounds.cend(); ++it) {
        roundArray.append(QJsonObject{
            {QStringLiteral("round"), it.key()},
            {QStringLiteral("tool_calls"), it.value().toolCalls},
            {QStringLiteral("failed_calls"), it.value().failedCalls},
            {QStringLiteral("elapsed_ms"), it.value().elapsedMs},
        });
    }

    QJsonArray toolArray;
    const int toolLimit = qMin(static_cast<int>(toolList.size()), 20);
    for (int i = 0; i < toolLimit; ++i) {
        const ToolAggregate &tool = toolList.at(i);
        toolArray.append(QJsonObject{
            {QStringLiteral("name"), tool.name},
            {QStringLiteral("count"), tool.count},
            {QStringLiteral("failed"), tool.failed},
            {QStringLiteral("cached"), tool.cached},
            {QStringLiteral("total_ms"), tool.totalMs},
            {QStringLiteral("max_ms"), tool.maxMs},
            {QStringLiteral("p50_ms"), medianMs(tool.elapsed)},
        });
    }

    const QJsonObject sessionObject{
        {QStringLiteral("id"), session.id},
        {QStringLiteral("title"), session.displayTitle()},
        {QStringLiteral("created"),
         session.created.isValid() ? session.created.toString(Qt::ISODate) : QString()},
        {QStringLiteral("updated"),
         session.updated.isValid() ? session.updated.toString(Qt::ISODate) : QString()},
        // A draft is temporary input-box content, not part of the trace, so it is always exported as false.
        {QStringLiteral("draft"), false},
    };

    const QJsonObject usageObject{
        {QStringLiteral("prompt_tokens"), session.promptTokens},
        {QStringLiteral("completion_tokens"), session.completionTokens},
        {QStringLiteral("total_tokens"), session.promptTokens + session.completionTokens},
        {QStringLiteral("cost"), session.cost},
        {QStringLiteral("cost_known"), session.costKnown},
    };

    const QJsonObject statsObject{
        {QStringLiteral("messages"), static_cast<int>(session.messages.size())},
        {QStringLiteral("user_messages"), userMessages},
        {QStringLiteral("assistant_messages"), assistantMessages},
        {QStringLiteral("trace_messages"), traceMessages},
        {QStringLiteral("invalid_traces"), invalidTraces},
        {QStringLiteral("tool_calls"), toolCalls},
        {QStringLiteral("failed_calls"), failedCalls},
        {QStringLiteral("cached_calls"), cachedCalls},
        {QStringLiteral("total_tool_ms"), totalToolMs},
        {QStringLiteral("rounds"), static_cast<int>(rounds.size())},
    };

    return QJsonObject{
        {QStringLiteral("session"), sessionObject},
        {QStringLiteral("usage"), usageObject},
        {QStringLiteral("stats"), statsObject},
        {QStringLiteral("rounds"), roundArray},
        {QStringLiteral("tools"), toolArray},
        {QStringLiteral("events"), events},
    };
}

QString toJson(const AiSession &session, bool pretty)
{
    const QJsonDocument document(buildSessionTrace(session));
    return QString::fromUtf8(document.toJson(pretty ? QJsonDocument::Indented
                                                    : QJsonDocument::Compact));
}

QString toMarkdown(const AiSession &session)
{
    if (session.messages.isEmpty())
        return QCoreApplication::translate("TraceExport","# Session trace\n\n(no messages)\n");

    // Render straight from the summary so Markdown and JSON never disagree.
    const QJsonObject trace = buildSessionTrace(session);
    const QJsonObject sessionObject = trace.value(QStringLiteral("session")).toObject();
    const QJsonObject usage = trace.value(QStringLiteral("usage")).toObject();
    const QJsonObject stats = trace.value(QStringLiteral("stats")).toObject();
    const QJsonArray rounds = trace.value(QStringLiteral("rounds")).toArray();
    const QJsonArray tools = trace.value(QStringLiteral("tools")).toArray();
    const QJsonArray events = trace.value(QStringLiteral("events")).toArray();

    auto number = [](const QJsonObject &object, const char *key) {
        return object.value(QLatin1String(key)).toVariant().toLongLong();
    };

    QString title = sessionObject.value(QStringLiteral("title")).toString();
    if (title.trimmed().isEmpty())
        title = QCoreApplication::translate("TraceExport","(untitled)");

    QStringList lines;
    lines << QCoreApplication::translate("TraceExport","# Session trace: %1")
                 .arg(markdownSafe(title, 120));
    lines << QString();
    lines << QCoreApplication::translate("TraceExport","- Session ID: %1")
                 .arg(firstNonEmpty(sessionObject.value(QStringLiteral("id")).toString(),
                                    QStringLiteral("-")));
    lines << QCoreApplication::translate("TraceExport","- Created: %1")
                 .arg(dateText(sessionObject.value(QStringLiteral("created")).toString()));
    lines << QCoreApplication::translate("TraceExport","- Updated: %1")
                 .arg(dateText(sessionObject.value(QStringLiteral("updated")).toString()));
    lines << QCoreApplication::translate("TraceExport","- Messages: %1")
                 .arg(number(stats, "messages"));
    lines << QCoreApplication::translate("TraceExport","- Tool calls: %1")
                 .arg(number(stats, "tool_calls"));
    lines << QCoreApplication::translate("TraceExport","- Failed: %1")
                 .arg(number(stats, "failed_calls"));
    lines << QCoreApplication::translate("TraceExport","- Cache hits: %1")
                 .arg(number(stats, "cached_calls"));

    lines << QString();
    lines << QCoreApplication::translate("TraceExport","## Usage");
    lines << QString();
    lines << QStringLiteral("- prompt tokens：%1").arg(number(usage, "prompt_tokens"));
    lines << QStringLiteral("- completion tokens：%1").arg(number(usage, "completion_tokens"));
    lines << QStringLiteral("- total tokens：%1").arg(number(usage, "total_tokens"));
    const QString cost = usage.value(QStringLiteral("cost_known")).toBool()
                             ? QString::number(usage.value(QStringLiteral("cost")).toDouble(), 'f', 6)
                             : QCoreApplication::translate("TraceExport","Unknown");
    lines << QCoreApplication::translate("TraceExport","- Cost: %1").arg(cost);

    lines << QString();
    lines << QCoreApplication::translate("TraceExport","## Tool statistics (top 10 by total time)");
    lines << QString();
    if (tools.isEmpty()) {
        lines << QCoreApplication::translate("TraceExport","(no tool calls)");
    } else {
        lines << QCoreApplication::translate(
                     "TraceExport","| Name | Count | Failed | Cache | Total | Max | Median |");
        lines << QStringLiteral("| --- | --- | --- | --- | --- | --- | --- |");
        const int limit = qMin(static_cast<int>(tools.size()), 10);
        for (int i = 0; i < limit; ++i) {
            const QJsonObject tool = tools.at(i).toObject();
            lines << QStringLiteral("| %1 | %2 | %3 | %4 | %5 ms | %6 ms | %7 ms |")
                         .arg(markdownSafe(tool.value(QStringLiteral("name")).toString(), 80))
                         .arg(number(tool, "count"))
                         .arg(number(tool, "failed"))
                         .arg(number(tool, "cached"))
                         .arg(number(tool, "total_ms"))
                         .arg(number(tool, "max_ms"))
                         .arg(number(tool, "p50_ms"));
        }
    }

    lines << QString();
    lines << QCoreApplication::translate("TraceExport","## Per round");
    lines << QString();
    if (rounds.isEmpty()) {
        lines << QCoreApplication::translate("TraceExport","(no tool calls)");
    } else {
        lines << QCoreApplication::translate("TraceExport","| Round | Tools | Failed | Elapsed |");
        lines << QStringLiteral("| --- | --- | --- | --- |");
        for (const QJsonValue &value : rounds) {
            const QJsonObject round = value.toObject();
            lines << QCoreApplication::translate("TraceExport","| Round %1 | %2 | %3 | %4 ms |")
                         .arg(number(round, "round"))
                         .arg(number(round, "tool_calls"))
                         .arg(number(round, "failed_calls"))
                         .arg(number(round, "elapsed_ms"));
        }
    }

    lines << QString();
    lines << QCoreApplication::translate("TraceExport","## Trace details");
    lines << QString();
    if (events.isEmpty()) {
        lines << QCoreApplication::translate("TraceExport","(no tool calls)");
    } else {
        for (const QJsonValue &value : events) {
            const QJsonObject event = value.toObject();
            const bool ok = event.value(QStringLiteral("ok")).toBool(true);
            const bool cached = event.value(QStringLiteral("cached")).toBool();
            const QString status =
                !ok ? QCoreApplication::translate("TraceExport","Failed")
                    : (cached ? QCoreApplication::translate("TraceExport","Cache")
                              : QCoreApplication::translate("TraceExport","OK"));
            // Prefer the full args_json; when missing, fall back to the one-line args summary.
            const QString args = firstNonEmpty(
                event.value(QStringLiteral("args_json")).toString(),
                event.value(QStringLiteral("args")).toString());
            const QString result = event.value(QStringLiteral("result_excerpt")).toString();
            const QString ts = event.value(QStringLiteral("ts")).toString();
            lines << QCoreApplication::translate(
                         "TraceExport","- [%1] round %2 %3 (%4, %5ms) args: %6 result: %7")
                         .arg(markdownSafe(ts.isEmpty() ? QStringLiteral("-") : ts, 40))
                         .arg(eventRound(event))
                         .arg(markdownSafe(toolName(event), 60))
                         .arg(status)
                         .arg(eventElapsed(event))
                         .arg(markdownSafe(args.isEmpty() ? QStringLiteral("-") : args, 200))
                         .arg(markdownSafe(result.isEmpty() ? QStringLiteral("-") : result, 300));
        }
    }

    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

} // namespace TraceExport
