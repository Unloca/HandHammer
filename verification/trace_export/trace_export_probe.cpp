// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P2-7 专项探针：验证会话轨迹导出的统计口径与 JSON / Markdown 结构。
//   1. trace 消息解析：坏 JSON 只计入 invalid_traces，不进入任何工具统计；
//   2. 工具调用 / 失败 / 缓存 / 总耗时与轮次汇总；
//   3. 慢工具排序与 p50 中位数；
//   4. toJson 可被 QJsonDocument 解析，events 保留原始对象；
//   5. toMarkdown 的章节结构、空会话占位与明细字段。

#include "AiSessionStore.h"
#include "TraceExport.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QTime>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const QString &what)
{
    if (condition) {
        ++g_passed;
        qInfo().noquote() << "[PASS]" << what;
        return;
    }
    ++g_failed;
    qCritical().noquote() << "[FAIL]" << what;
}

// 构造一条 toolEvent：字段与 AgentLoop 实际发出的事件保持一致。
QJsonObject makeEvent(const QString &name, int round, qint64 elapsedMs, bool ok,
                      bool cached, const QString &ts)
{
    QJsonObject event{
        {QStringLiteral("tool"), name},
        {QStringLiteral("executed"), name},
        {QStringLiteral("args"), name + QStringLiteral(" 调用")},
        {QStringLiteral("ok"), ok},
        {QStringLiteral("cached"), cached},
        {QStringLiteral("elapsed_ms"), elapsedMs},
        {QStringLiteral("ts"), ts},
        {QStringLiteral("round"), round},
    };
    if (!cached)
        event.insert(QStringLiteral("args_json"),
                     QStringLiteral("{\"tool\":\"%1\",\"round\":%2}").arg(name).arg(round));
    if (!ok)
        event.insert(QStringLiteral("error"), QStringLiteral("模拟失败"));
    return event;
}

AiSessionMessage traceMessage(const QJsonObject &event)
{
    AiSessionMessage message;
    message.role = QStringLiteral("trace");
    message.text =
        QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact));
    return message;
}

AiSessionMessage textMessage(const QString &role, const QString &text)
{
    AiSessionMessage message;
    message.role = role;
    message.text = text;
    return message;
}

// 找到指定名称的工具汇总，未找到时返回空对象。
QJsonObject toolByName(const QJsonArray &tools, const QString &name)
{
    for (const QJsonValue &value : tools) {
        const QJsonObject tool = value.toObject();
        if (tool.value(QStringLiteral("name")).toString() == name)
            return tool;
    }
    return QJsonObject();
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    // 5 条有效 trace + 1 条坏 JSON。时间 10/30/20 用于验证 p50=20；
    // 第二个 read_file 标记失败，使失败数达到 2（另一个是 run_build），
    // 而坏 JSON 只进 invalid_traces，不计入 tool_calls。
    const QJsonObject read1 = makeEvent(QStringLiteral("read_file"), 1, 10, true, false,
                                        QStringLiteral("2026-01-02T03:04:05"));
    const QJsonObject read2 = makeEvent(QStringLiteral("read_file"), 1, 30, false, false,
                                        QStringLiteral("2026-01-02T03:04:06"));
    const QJsonObject build = makeEvent(QStringLiteral("run_build"), 2, 500, false, false,
                                        QStringLiteral("2026-01-02T03:04:07"));
    const QJsonObject patch = makeEvent(QStringLiteral("apply_patch"), 2, 5, true, true,
                                        QStringLiteral("2026-01-02T03:04:08"));
    const QJsonObject read3 = makeEvent(QStringLiteral("read_file"), 3, 20, true, false,
                                        QStringLiteral("2026-01-02T03:04:09"));

    AiSession session;
    session.id = QStringLiteral("sess-trace-1");
    session.title = QStringLiteral("轨迹导出测试");
    session.created = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5));
    session.updated = QDateTime(QDate(2026, 1, 2), QTime(4, 5, 6));
    session.promptTokens = 1200;
    session.completionTokens = 800;
    session.cost = 0.0123;
    session.costKnown = true;

    session.messages
        << textMessage(QStringLiteral("user"), QStringLiteral("第一个问题"))
        << textMessage(QStringLiteral("assistant"), QStringLiteral("第一个回答"))
        << textMessage(QStringLiteral("user"), QStringLiteral("第二个问题"))
        << textMessage(QStringLiteral("assistant"), QStringLiteral("第二个回答"))
        << textMessage(QStringLiteral("notice"), QStringLiteral("Information"))
        << traceMessage(read1) << traceMessage(read2) << traceMessage(build)
        << traceMessage(patch) << traceMessage(read3)
        << textMessage(QStringLiteral("trace"), QStringLiteral("{ 坏 JSON"));

    const QJsonObject trace = TraceExport::buildSessionTrace(session);
    const QJsonObject sessionObject = trace.value(QStringLiteral("session")).toObject();
    const QJsonObject usage = trace.value(QStringLiteral("usage")).toObject();
    const QJsonObject stats = trace.value(QStringLiteral("stats")).toObject();
    const QJsonArray rounds = trace.value(QStringLiteral("rounds")).toArray();
    const QJsonArray tools = trace.value(QStringLiteral("tools")).toArray();
    const QJsonArray events = trace.value(QStringLiteral("events")).toArray();

    // 1. 会话与用量
    check(sessionObject.value(QStringLiteral("id")).toString() == QLatin1String("sess-trace-1"),
          QStringLiteral("session.id 正确"));
    check(sessionObject.value(QStringLiteral("title")).toString()
              == QStringLiteral("轨迹导出测试"),
          QStringLiteral("session.title 取 displayTitle"));
    check(sessionObject.value(QStringLiteral("draft")).toBool() == false,
          QStringLiteral("session.draft 固定为 false"));
    check(usage.value(QStringLiteral("prompt_tokens")).toInt() == 1200,
          QStringLiteral("usage.prompt_tokens == 1200"));
    check(usage.value(QStringLiteral("completion_tokens")).toInt() == 800,
          QStringLiteral("usage.completion_tokens == 800"));
    check(usage.value(QStringLiteral("total_tokens")).toInt() == 2000,
          QStringLiteral("usage.total_tokens == 2000"));
    check(qFuzzyCompare(usage.value(QStringLiteral("cost")).toDouble(), 0.0123),
          QStringLiteral("usage.cost 保留原值"));
    check(usage.value(QStringLiteral("cost_known")).toBool(),
          QStringLiteral("usage.cost_known == true"));

    // 2. 消息与 trace 计数
    check(stats.value(QStringLiteral("messages")).toInt() == 11,
          QStringLiteral("stats.messages == 11"));
    check(stats.value(QStringLiteral("user_messages")).toInt() == 2,
          QStringLiteral("stats.user_messages == 2"));
    check(stats.value(QStringLiteral("assistant_messages")).toInt() == 2,
          QStringLiteral("stats.assistant_messages == 2"));
    check(stats.value(QStringLiteral("trace_messages")).toInt() == 6,
          QStringLiteral("stats.trace_messages == 6"));
    check(stats.value(QStringLiteral("invalid_traces")).toInt() == 1,
          QStringLiteral("stats.invalid_traces == 1"));

    // 3. 工具统计口径
    check(stats.value(QStringLiteral("tool_calls")).toInt() == 5,
          QStringLiteral("stats.tool_calls == 5（坏 JSON 不计入）"));
    check(stats.value(QStringLiteral("failed_calls")).toInt() == 2,
          QStringLiteral("stats.failed_calls == 2"));
    check(stats.value(QStringLiteral("cached_calls")).toInt() == 1,
          QStringLiteral("stats.cached_calls == 1"));
    check(stats.value(QStringLiteral("total_tool_ms")).toInt() == 565,
          QStringLiteral("stats.total_tool_ms == 565"));
    check(stats.value(QStringLiteral("rounds")).toInt() == 3,
          QStringLiteral("stats.rounds == 3"));
    check(events.size() == 5, QStringLiteral("events 只含 5 条有效事件"));

    // 4. 轮次升序与逐轮累加
    check(rounds.size() == 3, QStringLiteral("rounds 数组 3 条"));
    bool ascending = true;
    for (int i = 1; i < rounds.size(); ++i) {
        if (rounds.at(i).toObject().value(QStringLiteral("round")).toInt()
            <= rounds.at(i - 1).toObject().value(QStringLiteral("round")).toInt()) {
            ascending = false;
        }
    }
    check(ascending, QStringLiteral("rounds 按轮次升序"));
    const QJsonObject round1 = rounds.at(0).toObject();
    const QJsonObject round2 = rounds.at(1).toObject();
    const QJsonObject round3 = rounds.at(2).toObject();
    check(round1.value(QStringLiteral("round")).toInt() == 1
              && round1.value(QStringLiteral("tool_calls")).toInt() == 2
              && round1.value(QStringLiteral("failed_calls")).toInt() == 1
              && round1.value(QStringLiteral("elapsed_ms")).toInt() == 40,
          QStringLiteral("第 1 轮 2 次 / 1 失败 / 40ms"));
    check(round2.value(QStringLiteral("round")).toInt() == 2
              && round2.value(QStringLiteral("tool_calls")).toInt() == 2
              && round2.value(QStringLiteral("failed_calls")).toInt() == 1
              && round2.value(QStringLiteral("elapsed_ms")).toInt() == 505,
          QStringLiteral("第 2 轮 2 次 / 1 失败 / 505ms"));
    check(round3.value(QStringLiteral("round")).toInt() == 3
              && round3.value(QStringLiteral("tool_calls")).toInt() == 1
              && round3.value(QStringLiteral("failed_calls")).toInt() == 0
              && round3.value(QStringLiteral("elapsed_ms")).toInt() == 20,
          QStringLiteral("第 3 轮 1 次 / 0 失败 / 20ms"));

    // 5. 慢工具排序与中位数
    check(tools.size() == 3, QStringLiteral("tools 数组 3 条"));
    check(tools.at(0).toObject().value(QStringLiteral("name")).toString()
              == QLatin1String("run_build"),
          QStringLiteral("tools 第一条为最慢的 run_build"));
    check(tools.at(0).toObject().value(QStringLiteral("total_ms")).toInt() == 500,
          QStringLiteral("run_build 总耗时 500ms"));
    const QJsonObject readFile = toolByName(tools, QStringLiteral("read_file"));
    check(readFile.value(QStringLiteral("count")).toInt() == 3,
          QStringLiteral("read_file 调用 3 次"));
    check(readFile.value(QStringLiteral("failed")).toInt() == 1,
          QStringLiteral("read_file 失败 1 次"));
    check(readFile.value(QStringLiteral("cached")).toInt() == 0,
          QStringLiteral("read_file 缓存 0 次"));
    check(readFile.value(QStringLiteral("total_ms")).toInt() == 60,
          QStringLiteral("read_file 总耗时 60ms"));
    check(readFile.value(QStringLiteral("max_ms")).toInt() == 30,
          QStringLiteral("read_file 最大 30ms"));
    check(readFile.value(QStringLiteral("p50_ms")).toInt() == 20,
          QStringLiteral("read_file p50 == 20ms"));
    const QJsonObject applyPatch = toolByName(tools, QStringLiteral("apply_patch"));
    check(applyPatch.value(QStringLiteral("cached")).toInt() == 1,
          QStringLiteral("apply_patch 缓存命中 1 次"));

    // 6. events 保留原始对象（字段与顺序都不改）
    check(events.at(0).toObject() == read1, QStringLiteral("events[0] 与原始事件完全一致"));
    check(events.at(4).toObject() == read3, QStringLiteral("events[4] 保持会话顺序"));

    // 7. toJson 可解析
    const QString json = TraceExport::toJson(session);
    QJsonParseError error{};
    const QJsonDocument parsed = QJsonDocument::fromJson(json.toUtf8(), &error);
    check(error.error == QJsonParseError::NoError && parsed.isObject(),
          QStringLiteral("toJson 输出可被 QJsonDocument 解析"));
    const QJsonObject parsedRoot = parsed.object();
    check(parsedRoot.value(QStringLiteral("stats")).toObject()
              .value(QStringLiteral("tool_calls")).toInt() == 5,
          QStringLiteral("toJson 中的 stats.tool_calls == 5"));
    check(parsedRoot.contains(QStringLiteral("session"))
              && parsedRoot.contains(QStringLiteral("usage"))
              && parsedRoot.contains(QStringLiteral("rounds"))
              && parsedRoot.contains(QStringLiteral("tools"))
              && parsedRoot.contains(QStringLiteral("events")),
          QStringLiteral("toJson 含全部顶层字段"));
    const QString compact = TraceExport::toJson(session, false);
    check(compact.size() < json.size() && !compact.contains(QLatin1Char('\n')),
          QStringLiteral("pretty=false 输出紧凑单行"));

    // 8. toMarkdown 结构
    const QString markdown = TraceExport::toMarkdown(session);
    check(markdown.contains(QStringLiteral("# Session trace: 轨迹导出测试")),
          QStringLiteral("Markdown 标题含会话名"));
    check(markdown.contains(QStringLiteral("## Usage")),
          QStringLiteral("Markdown 含「用量」章节"));
    check(markdown.contains(QStringLiteral("## Tool statistics")),
          QStringLiteral("Markdown 含「工具统计」章节"));
    check(markdown.contains(QStringLiteral("## Per round")),
          QStringLiteral("Markdown 含「逐轮」章节"));
    check(markdown.contains(QStringLiteral("## Trace details")),
          QStringLiteral("Markdown 含「轨迹明细」章节"));
    check(markdown.contains(QStringLiteral("read_file")),
          QStringLiteral("Markdown 明细含 read_file"));
    check(markdown.contains(QStringLiteral("Failed")) && markdown.contains(QStringLiteral("Cache")),
          QStringLiteral("Markdown 明细含失败/缓存状态"));

    // 9. 空会话占位
    AiSession empty;
    const QString emptyMarkdown = TraceExport::toMarkdown(empty);
    check(emptyMarkdown.contains(QStringLiteral("# Session trace"))
              && emptyMarkdown.contains(QStringLiteral("(no messages)")),
          QStringLiteral("空会话输出「# 会话轨迹」+「（无消息）」"));

    qInfo().noquote() << QStringLiteral("trace_export_probe: %1/%2 checks passed")
                             .arg(g_passed)
                             .arg(g_passed + g_failed);
    return g_failed == 0 ? 0 : 1;
}
