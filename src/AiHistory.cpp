// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiHistory.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>

namespace {

// Hard cap on a single tool's args/result before it enters history: the trace has already
// been truncated once, and this is a second guard so an abnormally large event cannot blow up
// the whole history.
constexpr int kMaxToolArgsChars = 1200;
constexpr int kMaxToolResultChars = 2000;
constexpr int kTruncateMarkerChars = 32;

QString compactJson(const QJsonObject &object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

// Tool-call fragments are not conversation content: replaying them to the model invites it to
// keep emitting the same markers. Same check as AgentLoop::looksLikeToolCallLeak, but without
// introducing an AgentLoop dependency here.
bool looksLikeToolCallLeak(const QString &text)
{
    if (text.isEmpty())
        return false;
    static const QRegularExpression marker(
        QStringLiteral(R"(to=functions\.[A-Za-z0-9_]+|</?tool_calls?\b)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dsmlMarker(
        QStringLiteral(R"(</?[|｜]{2}DSML[|｜]{2})"), QRegularExpression::CaseInsensitiveOption);
    return marker.match(text.right(240)).hasMatch() || dsmlMarker.match(text).hasMatch();
}

QJsonObject parseJsonObject(const QString &text)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    return doc.object();
}

// Turn a trace message (toolEvent compact JSON) back into a structured tool call.
// Sessions from older versions or without tracing have no trace messages, so the caller
// falls back to the meta summary.
bool parseTraceMessage(const QString &raw, AiHistoryToolCall *call)
{
    const QJsonObject event = parseJsonObject(raw);
    if (event.isEmpty())
        return false;

    call->name = event.value(QStringLiteral("tool")).toString();
    call->executed = event.value(QStringLiteral("executed")).toString();
    if (call->name.isEmpty())
        call->name = call->executed;
    if (call->name.isEmpty())
        call->name = QStringLiteral("unknown");
    call->ok = event.value(QStringLiteral("ok")).toBool(true);
    call->cached = event.value(QStringLiteral("cached")).toBool(false);
    call->elapsedMs = static_cast<qint64>(event.value(QStringLiteral("elapsed_ms")).toDouble(-1));

    const QJsonValue args = event.value(QStringLiteral("args"));
    if (args.isObject()) {
        call->args = args.toObject();
    } else {
        const QString argsJson = event.value(QStringLiteral("args_json")).toString();
        call->args = parseJsonObject(argsJson);
        if (call->args.isEmpty() && !argsJson.isEmpty()) {
            QString summary = argsJson;
            if (summary.size() > kMaxToolArgsChars)
                summary = summary.left(kMaxToolArgsChars) + QStringLiteral("…(截断)");
            call->args = QJsonObject{{QStringLiteral("summary"), summary}};
        }
    }

    const QJsonValue result = event.value(QStringLiteral("result"));
    if (result.isObject()) {
        call->result = result.toObject();
    } else {
        QString excerpt = event.value(QStringLiteral("result_excerpt")).toString();
        if (excerpt.size() > kMaxToolResultChars)
            excerpt = excerpt.left(kMaxToolResultChars) + QStringLiteral("…(截断)");
        const QJsonObject parsed = parseJsonObject(excerpt);
        call->result = parsed.isEmpty() ? QJsonObject{{QStringLiteral("excerpt"), excerpt}} : parsed;
    }

    // Truncate args/results once more against the hard cap; keep the start of the original
    // text so the model can at least see the intent of the call.
    const QString argsText = compactJson(call->args);
    if (argsText.size() > kMaxToolArgsChars) {
        call->args = QJsonObject{
            {QStringLiteral("summary"), argsText.left(kMaxToolArgsChars) + QStringLiteral("…(截断)")}};
    }
    const QString resultText = compactJson(call->result);
    if (resultText.size() > kMaxToolResultChars) {
        call->result = QJsonObject{{QStringLiteral("excerpt"),
                                    resultText.left(kMaxToolResultChars) + QStringLiteral("…(截断)")}};
    }
    return true;
}

qint64 toolTokens(const AiHistoryToolCall &call, const TokenEstimator &estimator)
{
    return estimator.estimate(call.name) + estimator.estimate(call.executed)
           + estimator.estimate(compactJson(call.args))
           + estimator.estimate(compactJson(call.result));
}

// Second-level budget: keep only the tool calls that fit, preferring the newest; older calls
// are dropped outright.
void trimHistoryTools(QVector<AiHistoryEntry> &entries, qint64 maxToolTokens,
                      const TokenEstimator &estimator)
{
    if (maxToolTokens <= 0)
        return;
    qint64 remaining = maxToolTokens;
    for (int i = entries.size() - 1; i >= 0; --i) {
        AiHistoryEntry &entry = entries[i];
        QVector<AiHistoryToolCall> kept;
        kept.reserve(entry.tools.size());
        for (int j = entry.tools.size() - 1; j >= 0; --j) {
            const AiHistoryToolCall &call = entry.tools.at(j);
            const qint64 cost = toolTokens(call, estimator);
            if (cost > remaining) {
                // With little budget left, keep a truncated result instead of dropping the whole call
                if (remaining >= 64) {
                    AiHistoryToolCall shortened = call;
                    const QString resultText = compactJson(call.result);
                    const int keepChars = qMax(64, int(remaining) * 4 - kTruncateMarkerChars);
                    shortened.result = QJsonObject{
                        {QStringLiteral("excerpt"),
                         resultText.left(keepChars) + QStringLiteral("…(按预算截断)")}};
                    const qint64 shortenedCost = toolTokens(shortened, estimator);
                    if (shortenedCost <= remaining) {
                        kept.append(shortened);
                        remaining -= shortenedCost;
                        continue;
                    }
                }
                break; // older tools can only be larger, so stop here
            }
            kept.append(call);
            remaining -= cost;
        }
        std::reverse(kept.begin(), kept.end());
        entry.tools = kept;
    }
}

} // namespace

QVector<AiHistoryEntry> buildAiHistory(const QVector<AiSessionMessage> &messages, int maxMessages,
                                       int maxTextChars, qint64 maxToolTokens,
                                       const TokenizerSpec &tokenizer)
{
    QVector<AiHistoryEntry> all;
    all.reserve(messages.size());
    for (const AiSessionMessage &message : messages) {
        if (message.role == QLatin1String("trace")) {
            // Attach the trace to the latest assistant; if there is nothing to attach to (e.g.
            // the session was trimmed), create an empty-body answer
            AiHistoryToolCall call;
            if (!parseTraceMessage(message.text, &call))
                continue;
            if (all.isEmpty() || all.last().role != QLatin1String("assistant"))
                all.append(AiHistoryEntry{QStringLiteral("assistant"), QString(), QString(), {}});
            all.last().tools.append(call);
            continue;
        }
        if (message.role != QLatin1String("user") && message.role != QLatin1String("assistant"))
            continue;

        const QString text = message.text.trimmed();
        // Tool-call fragments are not conversation content: replaying them to the model invites
        // it to keep emitting the same markers
        if (message.role == QLatin1String("assistant") && !text.isEmpty()
            && looksLikeToolCallLeak(text))
            continue;

        AiHistoryEntry entry;
        entry.role = message.role;
        entry.text = text;
        if (entry.role == QLatin1String("assistant"))
            entry.meta = message.meta.trimmed();
        if (entry.role == QLatin1String("assistant") && text.isEmpty()
            && entry.meta.isEmpty())
            continue; // an empty answer with neither body nor summary is not replayed
        all.append(entry);
    }

    // Message-level budget: take entries from newest to oldest, truncating the current one and
    // stopping once the text exceeds the budget.
    QVector<AiHistoryEntry> result;
    result.reserve(qMin(maxMessages, all.size()));
    int budget = qMax(0, maxTextChars);
    for (int i = all.size() - 1; i >= 0; --i) {
        if (result.size() >= maxMessages || budget <= 0)
            break;
        AiHistoryEntry entry = all.at(i);
        if (entry.text.isEmpty() && entry.tools.isEmpty() && entry.meta.isEmpty())
            continue;
        if (entry.text.size() > budget) {
            entry.text.truncate(budget);
            entry.text += QStringLiteral("\n…(已截断)");
            budget = 0;
        } else {
            budget -= entry.text.size();
        }
        result.append(entry);
    }
    std::reverse(result.begin(), result.end());

    // Second-level budget for tool payloads: trim only the messages finally kept, so no budget
    // is wasted on messages already dropped.
    TokenEstimator estimator;
    estimator.setSpec(tokenizer);
    trimHistoryTools(result, maxToolTokens, estimator);
    return result;
}

QString historyToolCallLine(const AiHistoryToolCall &call)
{
    QString line = call.executed.isEmpty() ? call.name : call.executed;
    line += QStringLiteral("(") + compactJson(call.args) + QStringLiteral(")");
    line += call.ok ? QStringLiteral(" → ok") : QStringLiteral(" → failed");
    if (call.cached)
        line += QStringLiteral(" [cached]");
    if (call.elapsedMs >= 0)
        line += QStringLiteral(" %1ms").arg(call.elapsedMs);
    line += QStringLiteral(": ") + compactJson(call.result);
    if (line.size() > 500)
        line = line.left(500) + QStringLiteral("…(截断)");
    return line;
}

QString historyToolCallId(int entryIndex, int toolIndex)
{
    return QStringLiteral("call_%1_%2").arg(entryIndex).arg(toolIndex);
}
