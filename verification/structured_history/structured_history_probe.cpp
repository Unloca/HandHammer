// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P2-2 结构化 tool 消息专项探针：
// 验证 trace 消息还原为结构化工具调用、预算裁剪保留最新调用，
// 且 PromptBuilder 输出 assistant tool_calls + role=tool 的标准消息序列。

#include "AiHistory.h"
#include "AiProvider.h"
#include "PromptBuilder.h"
#include "TokenBudget.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>

namespace {

int g_passed = 0;
int g_total = 0;

void check(bool condition, const QString &label)
{
    ++g_total;
    if (condition)
        ++g_passed;
    std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", qUtf8Printable(label));
}

QString compact(const QJsonObject &object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString traceText(const QString &tool, const QJsonObject &args, const QJsonObject &result,
                  bool ok = true, bool cached = false, int round = 1)
{
    const QJsonObject event{
        {QStringLiteral("tool"), tool},
        {QStringLiteral("executed"), tool},
        {QStringLiteral("round"), round},
        {QStringLiteral("args_json"), compact(args)},
        {QStringLiteral("result_excerpt"), compact(result)},
        {QStringLiteral("ok"), ok},
        {QStringLiteral("cached"), cached},
        {QStringLiteral("elapsed_ms"), 12}};
    return compact(event);
}

qint64 toolTokens(const AiHistoryToolCall &call)
{
    TokenEstimator estimator;
    return estimator.estimate(call.name) + estimator.estimate(call.executed)
           + estimator.estimate(compact(call.args)) + estimator.estimate(compact(call.result));
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // ---- 场景 1：trace 消息结构化回放 ----
    QVector<AiSessionMessage> messages;
    messages.append({QStringLiteral("user"), QStringLiteral("读取并修改 a.cpp"), QString()});
    messages.append({QStringLiteral("assistant"), QStringLiteral("先读一下。"),
                     QStringLiteral("read_file a.cpp")});
    messages.append({QStringLiteral("trace"),
                     traceText(QStringLiteral("read_file"),
                               QJsonObject{{QStringLiteral("path"), QStringLiteral("a.cpp")}},
                               QJsonObject{{QStringLiteral("content"), QStringLiteral("int main(){}")}})});
    messages.append({QStringLiteral("assistant"), QString(), QStringLiteral("apply_patch 1 个文件")});
    messages.append(
        {QStringLiteral("trace"),
         traceText(QStringLiteral("apply_patch"),
                   QJsonObject{{QStringLiteral("path"), QStringLiteral("a.cpp")},
                               {QStringLiteral("old_text"), QStringLiteral("main")},
                               {QStringLiteral("new_text"), QStringLiteral("run")}},
                   QJsonObject{{QStringLiteral("applied"), true}},
                   false, false, 2)});
    messages.append({QStringLiteral("assistant"), QStringLiteral("完成修改。"), QString()});

    const auto history = buildAiHistory(messages, 20, 32 * 1024, 6000);
    check(history.size() == 4, QStringLiteral("历史条目数 = 4（user + 3 条 assistant）"));
    check(history.value(0).role == QLatin1String("user"), QStringLiteral("第一条是 user"));
    check(history.value(1).tools.size() == 1
              && history.value(1).tools.first().args.value(QStringLiteral("path")).toString()
                     == QLatin1String("a.cpp"),
          QStringLiteral("read_file 的原始参数被保留"));
    check(history.value(1).tools.first().result.value(QStringLiteral("content")).toString()
              == QLatin1String("int main(){}"),
          QStringLiteral("read_file 的原始结果被保留"));
    check(history.value(2).tools.size() == 1
              && history.value(2).tools.first().result.value(QStringLiteral("applied")).toBool(),
          QStringLiteral("apply_patch 结果挂到第二条 assistant"));
    check(history.value(2).text.isEmpty(), QStringLiteral("纯工具回答允许空正文"));

    // ---- 场景 2：预算裁剪保留最新工具 ----
    QVector<AiSessionMessage> bulky;
    QString bigContent(1800, QLatin1Char('x'));
    for (int i = 0; i < 6; ++i) {
        bulky.append({QStringLiteral("user"), QStringLiteral("u%1").arg(i), QString()});
        bulky.append({QStringLiteral("assistant"), QStringLiteral("a%1").arg(i), QString()});
        bulky.append({QStringLiteral("trace"),
                      traceText(QStringLiteral("read_file"),
                                QJsonObject{{QStringLiteral("path"), QStringLiteral("f%1").arg(i)}},
                                QJsonObject{{QStringLiteral("content"), bigContent}},
                                true, false, i + 1)});
    }
    constexpr qint64 kToolBudget = 600;
    const auto trimmed = buildAiHistory(bulky, 20, 64 * 1024, kToolBudget);
    qint64 totalTokens = 0;
    int keptTools = 0;
    for (const AiHistoryEntry &entry : trimmed) {
        for (const AiHistoryToolCall &call : entry.tools) {
            totalTokens += toolTokens(call);
            ++keptTools;
        }
    }
    check(totalTokens <= kToolBudget,
          QStringLiteral("工具负载不超过预算（%1 <= %2）").arg(totalTokens).arg(kToolBudget));
    check(keptTools >= 1 && keptTools < 6, QStringLiteral("只保留部分旧工具调用（保留 %1 条）")
                                                   .arg(keptTools));
    const QString lastPath =
        trimmed.last().tools.isEmpty()
            ? QString()
            : trimmed.last().tools.last().args.value(QStringLiteral("path")).toString();
    check(lastPath == QLatin1String("f5") || lastPath.isEmpty(),
          QStringLiteral("预算裁剪不破坏最新工具（或预算极小时整体省略）"));

    // ---- 场景 3：PromptBuilder 输出标准 tool_calls ----
    AiRequest request;
    request.prompt = QStringLiteral("Continue");
    request.history = history;
    PromptBuilder::Options options;
    options.systemPrompt = QStringLiteral("base");
    options.enableTools = true;
    const QJsonArray promptMessages = PromptBuilder(options).buildMessages(request);

    bool foundCalls = false;
    bool linkedTool = false;
    for (int i = 0; i < promptMessages.size(); ++i) {
        const QJsonObject message = promptMessages.at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("assistant"))
            continue;
        const QJsonArray calls = message.value(QStringLiteral("tool_calls")).toArray();
        if (calls.isEmpty())
            continue;
        foundCalls = true;
        const QJsonObject call = calls.first().toObject();
        const QString id = call.value(QStringLiteral("id")).toString();
        check(call.value(QStringLiteral("type")).toString() == QLatin1String("function"),
              QStringLiteral("tool_calls 使用 function 类型"));
        check(call.value(QStringLiteral("function"))
                  .toObject()
                  .value(QStringLiteral("arguments"))
                  .toString()
                  .contains(QStringLiteral("a.cpp")),
              QStringLiteral("tool_calls 保留原始参数 JSON"));
        for (int j = i + 1; j < promptMessages.size(); ++j) {
            const QJsonObject next = promptMessages.at(j).toObject();
            if (next.value(QStringLiteral("role")).toString() == QLatin1String("tool")
                && next.value(QStringLiteral("tool_call_id")).toString() == id) {
                linkedTool = true;
                break;
            }
            if (next.value(QStringLiteral("role")).toString() != QLatin1String("tool"))
                break;
        }
    }
    check(foundCalls, QStringLiteral("assistant 消息带 tool_calls"));
    check(linkedTool, QStringLiteral("紧随其后的 role=tool 消息 id 匹配"));

    // ---- 场景 4：稳定 id ----
    check(historyToolCallId(0, 0) == QLatin1String("call_0_0")
              && historyToolCallId(3, 2) == QLatin1String("call_3_2"),
          QStringLiteral("tool_call_id 由历史位置稳定生成"));

    // ---- 场景 5：无轨迹时回放 meta 摘要 ----
    QVector<AiSessionMessage> legacy;
    legacy.append({QStringLiteral("user"), QStringLiteral("hi"), QString()});
    legacy.append({QStringLiteral("assistant"), QString(), QStringLiteral("run_build 成功")});
    const auto legacyHistory = buildAiHistory(legacy, 20, 4096, 1000);
    // meta 作为结构化字段保留，渲染时由 PromptBuilder 回放成「[该回答已执行的操作]」前缀
    AiRequest legacyRequest;
    legacyRequest.history = legacyHistory;
    PromptBuilder::Options legacyOptions;
    legacyOptions.systemPrompt = QStringLiteral("base");
    const QJsonArray legacyMessages = PromptBuilder(legacyOptions).buildMessages(legacyRequest);
    QString legacyRendered;
    for (const QJsonValue &value : legacyMessages)
        legacyRendered += value.toObject().value(QStringLiteral("content")).toString();
    check(legacyHistory.size() == 2
              && legacyHistory.last().meta == QStringLiteral("run_build 成功")
              && legacyRendered.contains(QStringLiteral("[该回答已执行的操作]"))
              && legacyRendered.contains(QStringLiteral("run_build 成功")),
          QStringLiteral("旧会话的 meta 摘要仍会回放"));

    // ---- 场景 6：工具调用残片不回放 ----
    QVector<AiSessionMessage> leak;
    leak.append({QStringLiteral("assistant"), QStringLiteral("我先看看。to=functions.read_file"),
                 QString()});
    const auto leakHistory = buildAiHistory(leak, 20, 4096, 1000);
    check(leakHistory.isEmpty(), QStringLiteral("工具调用残片被丢弃"));

    std::printf("\nstructured_history_probe: %d/%d checks passed\n", g_passed, g_total);
    return g_passed == g_total ? 0 : 1;
}
