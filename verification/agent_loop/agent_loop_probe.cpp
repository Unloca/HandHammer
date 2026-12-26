// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// AgentLoop 工具循环的 mock 验证：直接驱动 AgentLoop 对接本地 mock 服务，
// 覆盖非法参数 JSON、工具结果缓存命中、length 截断重试、预算裁剪打桩与轮龄老化打桩。
// 「暂存 / 同轮提交」那一段挂真实 provider 工具集，见 staged_tools_probe.cpp。
//
// 用法：agent_loop_probe <端口>
#include "AgentLoop.h"
#include "CommandRunner.h"
#include "IndexBuilder.h"
#include "OpenAiCompatProvider.h"
#include "TaskStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <functional>

// staged_tools_probe.cpp：返回失败项数
int runStagedToolScenarios(const QString &baseUrl);

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

struct RunResult
{
    QStringList chunks;
    QStringList statuses;
    QString error;
    bool finished = false;
    bool reset = false;
    int toolCalls = -1; // usage 信号里的工具次数
    qint64 activeMs = -1;
    qint64 wallMs = -1;
    int rounds = -1;
};

static QJsonObject echoSchema()
{
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"),
         QJsonObject{{QStringLiteral("text"), QJsonObject{{QStringLiteral("type"),
                                                           QStringLiteral("string")}}}}},
    };
}

static RunResult runScenario(const QString &baseUrl, const QString &scenario,
                             const std::function<void(AgentLoop &)> &setup, int waitMs = 20000)
{
    AgentLoop loop;
    loop.setEndpoint(QUrl(baseUrl + QLatin1Char('/') + scenario
                          + QStringLiteral("/v1/chat/completions")),
                     QStringLiteral("test-key"), QStringLiteral("mock-model"));
    loop.setMessages(QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                            {QStringLiteral("content"),
                                             QStringLiteral("test system prompt")}}});
    loop.setRequestTimeout(10);
    loop.setMaxRounds(12);
    setup(loop);

    RunResult result;
    QEventLoop eventLoop;
    QObject::connect(&loop, &AgentLoop::chunk, &eventLoop,
                     [&result](const QString &text) { result.chunks << text; });
    QObject::connect(&loop, &AgentLoop::status, &eventLoop,
                     [&result](const QString &text) { result.statuses << text; });
    QObject::connect(&loop, &AgentLoop::streamReset, &eventLoop,
                     [&result](int) { result.reset = true; });
    QObject::connect(&loop, &AgentLoop::usage, &eventLoop,
                     [&result](int, int, int, int tools, qint64 activeMs, qint64 wallMs,
                               int rounds) {
                         result.toolCalls = tools;
                         result.activeMs = activeMs;
                         result.wallMs = wallMs;
                         result.rounds = rounds;
                     });
    QObject::connect(&loop, &AgentLoop::finished, &eventLoop, [&result, &eventLoop]() {
        result.finished = true;
        eventLoop.quit();
    });
    QObject::connect(&loop, &AgentLoop::failed, &eventLoop,
                     [&result, &eventLoop](const QString &message) {
                         result.error = message;
                         eventLoop.quit();
                     });
    QTimer::singleShot(waitMs, &eventLoop, &QEventLoop::quit);

    loop.start();
    eventLoop.exec();
    return result;
}

// 场景：到点挂起并落盘，再从快照恢复续跑。
// mock 侧只有同时看到原任务与续跑指令才返回 RESUME_OK。
static void checkResumeScenario(const QString &baseUrl)
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        check(false, QStringLiteral("挂起恢复：无法创建临时目录"));
        return;
    }

    AgentLoop loop;
    loop.setEndpoint(QUrl(baseUrl + QStringLiteral("/tool-resume/v1/chat/completions")),
                     QStringLiteral("test-key"), QStringLiteral("mock-model"));
    loop.setMessages(QJsonArray{
        QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                    {QStringLiteral("content"), QStringLiteral("test system prompt")}},
        QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                    {QStringLiteral("content"), QStringLiteral("RESUME_BASE_PROMPT")}}});
    loop.setRequestTimeout(10);
    loop.setMaxRounds(12);
    loop.setTotalTimeoutMs(300);
    RunStore store(dir.path());
    loop.setRunStore(&store);
    loop.setProviderId(QStringLiteral("openai"));

    auto connectRun = [&loop](RunResult &result, QEventLoop &eventLoop, int waitMs) {
        QObject::connect(&loop, &AgentLoop::chunk, &eventLoop,
                         [&result](const QString &text) { result.chunks << text; });
        QObject::connect(&loop, &AgentLoop::finished, &eventLoop, [&result, &eventLoop]() {
            result.finished = true;
            eventLoop.quit();
        });
        QObject::connect(&loop, &AgentLoop::failed, &eventLoop,
                         [&result, &eventLoop](const QString &message) {
                             result.error = message;
                             eventLoop.quit();
                         });
        QTimer::singleShot(waitMs, &eventLoop, &QEventLoop::quit);
    };

    RunResult first;
    {
        QEventLoop eventLoop;
        connectRun(first, eventLoop, 15000);
        loop.start();
        eventLoop.exec();
    }
    check(first.finished && first.error.isEmpty(),
          QStringLiteral("挂起恢复：首次运行按超时收尾"));

    RunStore reader(dir.path());
    RunRecord record;
    QString error;
    const bool loaded = reader.load(loop.runId(), &record, &error);
    check(loaded, QStringLiteral("挂起恢复：读取 run 快照（%1）").arg(error));
    check(record.status == QLatin1String("suspended"),
          QStringLiteral("挂起恢复：快照状态为 suspended（= %1）").arg(record.status));
    check(record.providerId == QLatin1String("openai"),
          QStringLiteral("挂起恢复：快照记录来源后端（= %1）").arg(record.providerId));
    check(record.reason.contains(QStringLiteral("active-time")),
          QStringLiteral("挂起恢复：快照保留挂起原因"));
    check(!record.history.isEmpty(), QStringLiteral("挂起恢复：快照保留历史"));

    loop.setTotalTimeoutMs(30000);
    RunResult second;
    {
        QEventLoop eventLoop;
        connectRun(second, eventLoop, 15000);
        const bool resumed = loop.resumeFrom(record);
        check(resumed, QStringLiteral("挂起恢复：resumeFrom 接受快照"));
        eventLoop.exec();
    }
    check(second.finished && second.error.isEmpty(),
          QStringLiteral("挂起恢复：续跑正常结束"));
    check(second.chunks.join(QString()) == QLatin1String("RESUME_OK"),
          QStringLiteral("挂起恢复：历史与续跑指令都在请求里（= %1）")
              .arg(second.chunks.join(QString())));
}

// 计划 / 待办：工具只更新 run 快照，挂起后从快照恢复时把未完成项注入续跑提示。
static void checkTaskStateScenario(const QString &baseUrl)
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        check(false, QStringLiteral("计划待办：无法创建临时目录"));
        return;
    }

    AgentLoop loop;
    loop.setEndpoint(QUrl(baseUrl + QStringLiteral("/tool-task-state/v1/chat/completions")),
                     QStringLiteral("test-key"), QStringLiteral("mock-model"));
    loop.setMessages(QJsonArray{
        QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                    {QStringLiteral("content"), QStringLiteral("test system prompt")}},
        QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                    {QStringLiteral("content"), QStringLiteral("TASK_STATE_BASE")}}});
    loop.setRequestTimeout(10);
    loop.setMaxRounds(12);
    loop.setTotalTimeoutMs(2000);
    loop.registerTaskStateTool();
    RunStore store(dir.path());
    loop.setRunStore(&store);
    loop.setProviderId(QStringLiteral("openai"));

    RunResult first;
    RunResult second;
    RunResult *current = &first;
    QEventLoop eventLoop;
    QObject::connect(&loop, &AgentLoop::chunk, &eventLoop,
                     [&current](const QString &text) { current->chunks << text; });
    QObject::connect(&loop, &AgentLoop::finished, &eventLoop, [&current, &eventLoop]() {
        current->finished = true;
        eventLoop.quit();
    });
    QObject::connect(&loop, &AgentLoop::failed, &eventLoop,
                     [&current, &eventLoop](const QString &message) {
                         current->error = message;
                         eventLoop.quit();
                     });
    auto waitFinished = [&eventLoop](int waitMs) {
        QTimer::singleShot(waitMs, &eventLoop, &QEventLoop::quit);
        eventLoop.exec();
    };

    loop.start();
    waitFinished(15000);
    check(first.finished && first.error.isEmpty(),
          QStringLiteral("计划待办：首次运行按超时收尾（%1）").arg(first.error));

    const QString originalRunId = loop.runId();
    RunRecord record;
    QString error;
    check(store.load(originalRunId, &record, &error),
          QStringLiteral("计划待办：读取挂起快照（%1）").arg(error));
    check(record.status == QLatin1String("suspended"),
          QStringLiteral("计划待办：快照状态为 suspended（= %1）").arg(record.status));
    check(!record.taskId.isEmpty(), QStringLiteral("计划待办：快照记录了 task_id"));
    check(record.plan.size() == 2, QStringLiteral("计划待办：计划项落盘（= %1 条）")
                                       .arg(record.plan.size()));
    check(record.todo.size() == 3, QStringLiteral("计划待办：待办项落盘（= %1 条）")
                                       .arg(record.todo.size()));

    QStringList statuses;
    for (const QJsonValue &value : record.todo)
        statuses << value.toObject().value(QStringLiteral("status")).toString();
    check(statuses == QStringList{QStringLiteral("done"), QStringLiteral("doing"),
                                  QStringLiteral("pending")},
          QStringLiteral("计划待办：待办状态落盘（= %1）").arg(statuses.join(QStringLiteral(","))));

    // kill 后只用快照恢复：新 run 沿用 task_id，续跑提示里出现未完成项。
    current = &second;
    loop.setTotalTimeoutMs(30000);
    check(loop.resumeFrom(record), QStringLiteral("计划待办：resumeFrom 接受快照"));
    waitFinished(15000);
    check(second.finished && second.error.isEmpty(),
          QStringLiteral("计划待办：续跑正常结束（%1）").arg(second.error));
    check(second.chunks.join(QString()) == QLatin1String("TASK_STATE_RESUME_OK"),
          QStringLiteral("计划待办：续跑提示带回了计划与未完成项（= %1）")
              .arg(second.chunks.join(QString())));

    RunRecord resumed;
    check(store.load(loop.runId(), &resumed, &error),
          QStringLiteral("计划待办：读取续跑快照（%1）").arg(error));
    check(resumed.taskId == record.taskId,
          QStringLiteral("计划待办：续跑沿用同一 task_id（= %1）").arg(resumed.taskId));
    check(resumed.plan.size() == 2 && resumed.todo.size() == 3,
          QStringLiteral("计划待办：续跑快照保留计划/待办（= %1/%2）")
              .arg(resumed.plan.size()).arg(resumed.todo.size()));

    const QFileInfoList entries = QDir(dir.path()).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    check(entries.size() == 1
              && entries.first().fileName() == QLatin1String(".handhammer"),
          QStringLiteral("计划待办：工具调用只写运行快照，不改工作区（= %1）")
              .arg(entries.size()));
}

// 能力声明：共享编排层只按声明分支，避免某个后端的优化默认施加到另一个上。
static void checkProviderCapabilities()
{
    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;

    config.enableTools = false;
    provider.setConfig(config);
    const AiCapabilities plain = provider.capabilities();
    check(plain.checkpoint == AiCapabilities::Checkpoint::PerRequest,
          QStringLiteral("能力声明：非工具模式由 Controller 每请求建点"));
    check(!plain.inProcessTools && !plain.writesWorkspace,
          QStringLiteral("能力声明：非工具模式不在本进程写工作区"));
    check(plain.suspendResume && plain.usageReport && plain.structuredHistory,
          QStringLiteral("能力声明：自研循环上报用量并支持快照恢复"));

    config.enableTools = true;
    config.allowEdits = true;
    provider.setConfig(config);
    const AiCapabilities tools = provider.capabilities();
    check(tools.inProcessTools && tools.writesWorkspace,
          QStringLiteral("能力声明：工具模式在本进程执行工具且可能写盘"));
    check(tools.checkpoint == AiCapabilities::Checkpoint::SelfManaged,
          QStringLiteral("能力声明：工具模式的检查点由 Provider 自管"));

    config.allowEdits = false;
    config.allowCommands = false;
    provider.setConfig(config);
    check(!provider.capabilities().writesWorkspace,
          QStringLiteral("能力声明：只读工具模式不需要工作区检查点"));
}

// 任务累计落盘：按天滚动、跨 run 保存、额度推导与非法 id 拒绝。
static void checkTaskStore()
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        check(false, QStringLiteral("任务库：无法创建临时目录"));
        return;
    }

    TaskStore store(dir.path());
    TaskRecord record;
    QString error;
    check(store.loadOrStart(QStringLiteral("task-1"), QStringLiteral("session-1"), &record,
                            &error),
          QStringLiteral("任务库：首次读取初始化记录（%1）").arg(error));
    check(record.taskId == QLatin1String("task-1")
              && record.windowDate == QDate::currentDate(),
          QStringLiteral("任务库：新记录使用当前日期窗口"));

    record.promptTokens = 1200;
    record.completionTokens = 300;
    record.rounds = 4;
    record.activeMs = 9000;
    record.runs = 2;
    check(store.save(record, &error), QStringLiteral("任务库：保存累计（%1）").arg(error));

    TaskRecord loaded;
    check(store.load(QStringLiteral("task-1"), &loaded, &error)
              && loaded.promptTokens == 1200 && loaded.completionTokens == 300
              && loaded.rounds == 4 && loaded.activeMs == 9000,
          QStringLiteral("任务库：读回累计值（%1）").arg(error));

    loaded.windowDate = QDate::currentDate().addDays(-1);
    loaded.extraPromptTokens = 500;
    check(TaskStore::rollWindow(&loaded),
          QStringLiteral("任务库：跨天时检测到需要滚动"));
    check(loaded.promptTokens == 0 && loaded.rounds == 0 && loaded.activeMs == 0
              && loaded.extraPromptTokens == 0,
          QStringLiteral("任务库：跨天清零累计与追加额度"));

    const TaskLimits base = TaskLimits::forModel(400000, 128);
    check(base.promptTokens == 4000000 && base.rounds == 512,
          QStringLiteral("任务库：额度按单轮上限推导（输入 %1 / 轮数 %2）")
              .arg(base.promptTokens)
              .arg(base.rounds));
    TaskRecord extra;
    extra.extraPromptTokens = 1000000;
    extra.extraRounds = 128;
    const TaskLimits extended = TaskLimits::forRecord(extra, base);
    check(extended.promptTokens == base.promptTokens + 1000000
              && extended.rounds == base.rounds + 128,
          QStringLiteral("任务库：追加额度叠加到当日额度"));

    check(store.filePath(QStringLiteral("../escape")).isEmpty(),
          QStringLiteral("任务库：非法 task_id 被拒绝"));
}

// 回归（P3）：libclang 遇到缺失头文件会提前终止；C/C++ 文件必须再跑一遍逐行规则，
// 否则 file_outline / find_definition 会对这类文件返回空结果。
static void checkIndexFallback()
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        check(false, QStringLiteral("索引兜底：无法创建临时目录"));
        return;
    }
    QFile file(dir.path() + QStringLiteral("/broken.cpp"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        check(false, QStringLiteral("索引兜底：无法写入临时文件"));
        return;
    }
    file.write("#include <handhammer_probe_missing_header.h>\n"
               "class FallbackProbe { public: void run(); };\n"
               "int fallbackProbeValue = 0;\n");
    file.close();

    QString error;
    const QVector<KeywordRecord> records =
        IndexBuilder::indexOneFile(dir.path(), QStringLiteral("broken.cpp"), QStringList(), &error);
    bool hasClass = false;
    bool hasVariable = false;
    for (const KeywordRecord &record : records) {
        if (record.name == QLatin1String("FallbackProbe"))
            hasClass = true;
        else if (record.name == QLatin1String("fallbackProbeValue"))
            hasVariable = true;
    }
    check(hasClass && hasVariable,
          QStringLiteral("索引兜底：缺头文件时仍提取到 C++ 符号（%1 条）").arg(records.size()));
}

// 预算续期：轮数到点后用户选择「继续」，总时长重新给满，运行不应被时间闸门打断。
// mock 每轮拖 250ms：前三轮约 750ms 接近 1s 总时长；续期若不重置总时长，
// 第四轮就会到点、改走收尾请求（BUDGET_FINALIZED）。
static void checkBudgetExtensionScenario(const QString &baseUrl)
{
    int budgetPrompts = 0;
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-budget"),
        [&budgetPrompts](AgentLoop &loop) {
            loop.setMaxRounds(3);
            loop.setTotalTimeoutMs(1200);
            loop.registerTool(QStringLiteral("noop"), QStringLiteral("noop"), echoSchema(),
                              [](const QJsonObject &) { return QJsonObject{}; });
            QObject::connect(&loop, &AgentLoop::budgetLimitReached, &loop,
                             [&budgetPrompts, &loop](const QString &, int, qint64, int, int) {
                                 ++budgetPrompts;
                                 QTimer::singleShot(0, &loop,
                                                    [&loop]() { loop.resolveBudget(true); });
                             });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("预算续期：请求正常结束（%1）").arg(r.error));
    check(budgetPrompts == 1,
          QStringLiteral("预算续期：轮数到点只弹一次确认（= %1）").arg(budgetPrompts));
    check(r.chunks.join(QString()) == QLatin1String("BUDGET_OK"),
          QStringLiteral("预算续期：追加后继续执行并正常收尾（= %1）")
              .arg(r.chunks.join(QString())));
    check(r.rounds >= 5,
          QStringLiteral("预算续期：追加轮数后跑过原上限（= %1 轮）").arg(r.rounds));
}

// 预算续期没有硬上限：超过推荐追加次数后仍必须由用户决定，程序不能自行收尾。
// 每轮上报 1M prompt tokens，连续触顶 5 次（超过推荐的 3 次），仍应继续跑到模型给出最终回答。
static void checkBudgetNoHardCapScenario(const QString &baseUrl)
{
    int budgetPrompts = 0;
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-budget-extend"),
        [&budgetPrompts](AgentLoop &loop) {
            loop.setMaxRounds(100);
            loop.setMaxPromptTokens(1000);
            loop.setTotalTimeoutMs(30000);
            loop.registerTool(QStringLiteral("noop"), QStringLiteral("noop"), echoSchema(),
                              [](const QJsonObject &) { return QJsonObject{}; });
            QObject::connect(&loop, &AgentLoop::budgetLimitReached, &loop,
                             [&budgetPrompts, &loop](const QString &, int, qint64, int, int) {
                                 ++budgetPrompts;
                                 QTimer::singleShot(0, &loop,
                                                    [&loop]() { loop.resolveBudget(true); });
                             });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("预算无硬上限：请求正常结束（%1）").arg(r.error));
    check(budgetPrompts > 3,
          QStringLiteral("预算无硬上限：超过推荐次数后仍继续询问（= %1 次）").arg(budgetPrompts));
    check(r.chunks.join(QString()) == QLatin1String("BUDGET_EXT_OK"),
          QStringLiteral("预算无硬上限：用户继续后正常收尾（= %1）")
              .arg(r.chunks.join(QString())));
}

// 任务级预算：当日轮数额度跨 run 累计。任务额度设为 1 轮后，首轮工具调用结束
// 就应触发任务闸门，而不是等单次回答默认的 128 轮。
static void checkTaskBudgetGateScenario(const QString &baseUrl)
{
    int budgetPrompts = 0;
    QString reason;
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-valid"),
        [&budgetPrompts, &reason](AgentLoop &loop) {
            AgentLoop::TaskBudget budget;
            budget.usedRounds = 0;
            budget.maxRounds = 1;
            loop.setTaskBudget(budget);
            QObject::connect(
                &loop, &AgentLoop::budgetLimitReached, &loop,
                [&budgetPrompts, &reason, &loop](const QString &why, int, qint64, int, int) {
                    ++budgetPrompts;
                    reason = why;
                    QTimer::singleShot(0, &loop, [&loop]() { loop.resolveBudget(false); });
                });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("任务预算：请求正常结束（%1）").arg(r.error));
    check(budgetPrompts == 1,
          QStringLiteral("任务预算：轮数额度到点只弹一次确认（= %1）").arg(budgetPrompts));
    check(reason.contains(QStringLiteral("daily")),
          QStringLiteral("任务预算：确认原因是任务级额度（= %1）").arg(reason));
}

// 审批等待不计时：异步工具模拟确认框挂起 700ms（远超 300ms 总时长），
// 期间活跃计时与总时长都应暂停，结束后照常收尾而不是到点失败。
static void checkApprovalPauseScenario(const QString &baseUrl)
{
    constexpr int kHoldMs = 700;
    bool held = false;
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-approval"),
        [&held](AgentLoop &loop) {
            loop.setTotalTimeoutMs(300);
            loop.registerAsyncTool(
                QStringLiteral("hold_approval"), QStringLiteral("approval hold"), echoSchema(),
                [&held, &loop](const QJsonObject &, AgentLoop::CancelToken,
                               std::function<void(const QJsonObject &)> done) {
                    held = true;
                    loop.pauseForApproval();
                    QTimer::singleShot(kHoldMs, &loop, [&loop, done]() {
                        loop.resumeAfterApproval();
                        done(QJsonObject{{QStringLiteral("approved"), true}});
                    });
                });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("审批不计时：请求正常结束（%1）").arg(r.error));
    check(held, QStringLiteral("审批不计时：模拟确认框确实挂起过"));
    check(r.chunks.join(QString()) == QLatin1String("APPROVAL_OK"),
          QStringLiteral("审批不计时：未被时间闸门打断（= %1）").arg(r.chunks.join(QString())));
    check(r.wallMs - r.activeMs >= kHoldMs - 100,
          QStringLiteral("审批不计时：等待时间只计入墙钟（active %1 ms / wall %2 ms）")
              .arg(r.activeMs)
              .arg(r.wallMs));
}

// 长工具不击穿：单个异步工具跑 700ms，远超 300ms 总时长。
// 到点应在工具批次边界挂起并保留工具结果，而不是中途失败。
static void checkLongToolScenario(const QString &baseUrl)
{
    constexpr int kToolMs = 700;
    bool executed = false;
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-long-tool"),
        [&executed](AgentLoop &loop) {
            loop.setTotalTimeoutMs(300);
            loop.registerAsyncTool(
                QStringLiteral("long_build"), QStringLiteral("long running build"), echoSchema(),
                [&executed, &loop](const QJsonObject &, AgentLoop::CancelToken,
                                   std::function<void(const QJsonObject &)> done) {
                    executed = true;
                    QTimer::singleShot(kToolMs, &loop, [done]() {
                        done(QJsonObject{{QStringLiteral("exit_code"), 0},
                                         {QStringLiteral("stdout"), QStringLiteral("BUILD_DONE")}});
                    });
                });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("长工具不击穿：请求正常结束（%1）").arg(r.error));
    check(executed, QStringLiteral("长工具不击穿：长工具确实执行了"));
    const QString joined = r.chunks.join(QString());
    check(joined.contains(QLatin1String("LONG_TOOL_OK")),
          QStringLiteral("长工具不击穿：批次边界挂起且构建结果保留（= %1）")
              .arg(joined.trimmed()));
    check(joined.contains(QStringLiteral("automatic wrap-up")),
          QStringLiteral("长工具不击穿：走的是收尾说明而不是中途失败"));
    check(r.toolCalls == 1,
          QStringLiteral("长工具不击穿：usage 记一次工具调用（= %1）").arg(r.toolCalls));
}

// P1-1：轮数阶梯收敛提示。软上限 12 轮（硬上限 20）时，第 12 轮请求里
// 应出现「Efficiency checkpoint」，mock 看到后才返回 NUDGE_OK。
static void checkConvergenceNudgeScenario(const QString &baseUrl)
{
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-nudge"),
        [](AgentLoop &loop) {
            loop.setMaxRounds(20);
            loop.registerTool(QStringLiteral("noop"), QStringLiteral("noop"), echoSchema(),
                              [](const QJsonObject &) { return QJsonObject{}; });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("收敛阶梯：请求正常结束（%1）").arg(r.error));
    check(r.chunks.join(QString()) == QLatin1String("NUDGE_OK"),
          QStringLiteral("收敛阶梯：第 12 轮注入了轮数提示（= %1）").arg(r.chunks.join(QString())));
    check(r.rounds == 12, QStringLiteral("收敛阶梯：提示后立即收尾（= %1 轮）").arg(r.rounds));
}

// P1-2：助手长叙述按轮龄压缩。第 9 轮起，较早的工具轮正文应被截断，
// 最近 6 条正文保持原样。
static void checkAssistantCompactionScenario(const QString &baseUrl)
{
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-compact-assistant"),
        [](AgentLoop &loop) {
            loop.setMaxRounds(20);
            loop.registerTool(QStringLiteral("noop"), QStringLiteral("noop"), echoSchema(),
                              [](const QJsonObject &) { return QJsonObject{}; });
        },
        30000);
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("助手压缩：请求正常结束（%1）").arg(r.error));
    check(r.chunks.join(QString()).contains(QLatin1String("COMPACT_OK")),
          QStringLiteral("助手压缩：旧叙述已截断且最近叙述保留（= %1）").arg(r.chunks.join(QString())));
    check(r.rounds == 9, QStringLiteral("助手压缩：第 9 轮请求触发压缩（= %1 轮）").arg(r.rounds));
}

// P1-3：轮龄老化桩的摘要取「首行 … 末行 + 行数」，而不是只看文件头。
static void checkAgedDigestScenario(const QString &baseUrl)
{
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-age-digest"),
        [](AgentLoop &loop) {
            loop.setContextTokens(200000);
            loop.registerTool(
                QStringLiteral("big"), QStringLiteral("large blob"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &) {
                    return QJsonObject{{QStringLiteral("content"),
                                        QStringLiteral("AGE_HEAD_TOKEN\n")
                                            + QString(6000, QLatin1Char('x'))
                                            + QStringLiteral("\nAGE_TAIL_TOKEN")}};
                },
                /*cacheable=*/false);
        });
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("老化摘要：请求正常结束（%1）").arg(r.error));
    check(r.chunks.join(QString()) == QLatin1String("DIGEST_OK"),
          QStringLiteral("老化摘要：桩里保留了首行与末行（= %1）").arg(r.chunks.join(QString())));
}

// C1：滚动压缩后目标/摘要仍在，且语义摘要请求本身不带工具。
static void checkRollingCompactionScenario(const QString &baseUrl)
{
    const RunResult r = runScenario(
        baseUrl, QStringLiteral("tool-c1-compact"),
        [](AgentLoop &loop) {
            loop.setContextTokens(4000);
            loop.setMaxRounds(20);
            loop.setMessages(QJsonArray{
                QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                            {QStringLiteral("content"), QStringLiteral("test system prompt")}},
                QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                            {QStringLiteral("content"), QStringLiteral("C1_GOAL_PROMPT")}}});
            loop.registerTool(
                QStringLiteral("blob"), QStringLiteral("returns a large blob"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &) {
                    return QJsonObject{
                        {QStringLiteral("path"), QStringLiteral("data.txt")},
                        {QStringLiteral("content"),
                         QStringLiteral("C1_BLOB_") + QString(2500, QLatin1Char('x'))}};
                },
                /*cacheable=*/false);
            loop.registerTool(
                QStringLiteral("run_command"), QStringLiteral("runs a command"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &) {
                    return QJsonObject{
                        {QStringLiteral("content"),
                         QStringLiteral("The following tests FAILED:\n"
                                        "\t4 - task_gcd (Failed)\n"
                                        "\t5 - task_binary_search (Failed)")},
                        {QStringLiteral("exit_code"), 1},
                        {QStringLiteral("ok"), false}};
                },
                /*cacheable=*/false);
        },
        30000);
    const QString text = r.chunks.join(QString());
    check(r.finished && r.error.isEmpty(),
          QStringLiteral("滚动压缩：请求正常结束（%1）").arg(r.error));
    check(text.contains(QLatin1String("C1_STATE_OK")),
          QStringLiteral("滚动压缩：状态块保留目标+摘要，摘要请求不带工具（= %1）").arg(text));
}

// P1-3/P2-1：重复调用与命令输出成本落到 run 快照，供运行报告使用。
static void checkDuplicateStatsScenario(const QString &baseUrl)
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        check(false, QStringLiteral("重复统计：无法创建临时目录"));
        return;
    }

    AgentLoop loop;
    loop.setEndpoint(QUrl(baseUrl + QStringLiteral("/tool-dup/v1/chat/completions")),
                     QStringLiteral("test-key"), QStringLiteral("mock-model"));
    loop.setMessages(QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                            {QStringLiteral("content"),
                                             QStringLiteral("test system prompt")}}});
    loop.setRequestTimeout(10);
    loop.setMaxRounds(12);
    loop.registerTool(QStringLiteral("echo"), QStringLiteral("echo back"), echoSchema(),
                      [](const QJsonObject &args) {
                          return QJsonObject{{QStringLiteral("echoed"),
                                              args.value(QStringLiteral("text")).toString()}};
                      },
                      /*cacheable=*/true);
    RunStore store(dir.path());
    loop.setRunStore(&store);
    loop.setProviderId(QStringLiteral("openai"));

    RunResult result;
    QEventLoop eventLoop;
    QObject::connect(&loop, &AgentLoop::chunk, &eventLoop,
                     [&result](const QString &text) { result.chunks << text; });
    QObject::connect(&loop, &AgentLoop::finished, &eventLoop, [&result, &eventLoop]() {
        result.finished = true;
        eventLoop.quit();
    });
    QObject::connect(&loop, &AgentLoop::failed, &eventLoop,
                     [&result, &eventLoop](const QString &message) {
                         result.error = message;
                         eventLoop.quit();
                     });
    QTimer::singleShot(20000, &eventLoop, &QEventLoop::quit);
    loop.start();
    eventLoop.exec();

    check(result.finished && result.error.isEmpty(),
          QStringLiteral("重复统计：请求正常结束（%1）").arg(result.error));
    RunRecord record;
    QString error;
    check(store.load(loop.runId(), &record, &error),
          QStringLiteral("重复统计：读取 run 快照（%1）").arg(error));
    check(record.duplicateCalls == 1,
          QStringLiteral("重复统计：相同调用记 1 次重复（= %1）").arg(record.duplicateCalls));
    check(record.duplicateBytes > 0,
          QStringLiteral("重复统计：重复结果字节已累计（= %1）").arg(record.duplicateBytes));
    check(record.externalWrites == 0 && record.privilegedCalls == 0,
          QStringLiteral("成本指标：无外部改盘/确认时默认为 0"));

    // P2-1：新增成本字段必须能随快照往返，旧快照缺失时按 0 兼容。
    RunRecord roundtrip;
    roundtrip.runId = QStringLiteral("metrics_roundtrip");
    roundtrip.externalWrites = 3;
    roundtrip.privilegedCalls = 2;
    roundtrip.repeatedTargetCalls = 4;
    roundtrip.repeatedTargetBytes = 8192;
    roundtrip.overlapReadBytes = 2048;
    check(store.save(roundtrip, &error),
          QStringLiteral("成本指标：写入往返快照（%1）").arg(error));
    RunRecord loaded;
    check(store.load(roundtrip.runId, &loaded, &error),
          QStringLiteral("成本指标：读取往返快照（%1）").arg(error));
    check(loaded.externalWrites == 3 && loaded.privilegedCalls == 2,
          QStringLiteral("成本指标：external_writes/privileged_calls 往返一致（= %1 / %2）")
              .arg(loaded.externalWrites)
              .arg(loaded.privilegedCalls));
    check(loaded.repeatedTargetCalls == 4 && loaded.repeatedTargetBytes == 8192
              && loaded.overlapReadBytes == 2048,
          QStringLiteral("成本指标：语义重复字段往返一致（= %1 / %2 / %3）")
              .arg(loaded.repeatedTargetCalls)
              .arg(loaded.repeatedTargetBytes)
              .arg(loaded.overlapReadBytes));
}

// P2-3：诊断性非零退出按工具语义解释，真实失败保持为空（仍计入错误）。
static void checkExitCodeInterpretation()
{
    const auto interpret = [](const char *program, const char *command, int code) {
        return CommandRunner::interpretExitCode(QString::fromLatin1(program),
                                                QString::fromLatin1(command), code);
    };
    check(interpret("git", "git diff --no-index a b", 1)
              .contains(QLatin1String("differences")),
          QStringLiteral("退出码：git diff 1 = 有差异"));
    check(interpret("git", "git status --short", 1)
              .contains(QLatin1String("pending changes")),
          QStringLiteral("退出码：git status 1 = 有待提交改动"));
    check(interpret("/usr/bin/git", "git show HEAD", 1)
              .contains(QLatin1String("differences")),
          QStringLiteral("退出码：绝对路径 git show 1 同样识别"));
    check(interpret("grep", "grep -n foo src/x.cpp", 1)
              == QLatin1String("no matches found"),
          QStringLiteral("退出码：grep 1 = 无匹配"));
    check(interpret("rg", "rg foo", 1) == QLatin1String("no matches found"),
          QStringLiteral("退出码：rg 1 = 无匹配"));
    check(interpret("diff", "diff a b", 1) == QLatin1String("files differ"),
          QStringLiteral("退出码：diff 1 = 文件不同"));
    check(interpret("ls", "ls missing", 2)
              == QLatin1String("path is missing or not accessible"),
          QStringLiteral("退出码：ls 2 = 路径不存在"));
    check(interpret("test", "test -f x", 1) == QLatin1String("condition is false"),
          QStringLiteral("退出码：test 1 = 条件为假"));
    check(interpret("git", "git diff", 0).isEmpty(),
          QStringLiteral("退出码：0 不解释"));
    check(interpret("cmake", "cmake --build build", 1).isEmpty(),
          QStringLiteral("退出码：构建失败保持真实错误"));
    check(interpret("git", "git diff", 2).isEmpty(),
          QStringLiteral("退出码：git 2 不当作诊断性"));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const int port = argc > 1 ? QString::fromLocal8Bit(argv[1]).toInt() : 8898;
    const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(port);

    QTextStream out(stdout);
    out << QStringLiteral("AgentLoop 工具循环 mock 验证\n");
    out.flush();

    // 纯函数用例：不依赖 mock 服务，先跑，失败时后面的场景仍会继续。
    checkExitCodeInterpretation();

    // 场景 1：正常工具调用闭环
    {
        std::atomic<int> executions{0};
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-valid"),
                                        [&executions](AgentLoop &loop) {
            loop.registerTool(QStringLiteral("echo"), QStringLiteral("echo back"),
                              echoSchema(),
                              [&executions](const QJsonObject &args) {
                                  ++executions;
                                  return QJsonObject{{QStringLiteral("echoed"),
                                                      args.value(QStringLiteral("text"))
                                                          .toString()}};
                              },
                              /*cacheable=*/true);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("正常闭环：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("TOOL_OK"),
              QStringLiteral("正常闭环：最终正文正确（= %1）").arg(r.chunks.join(QString())));
        check(executions.load() == 1,
              QStringLiteral("正常闭环：工具执行 1 次（= %1）").arg(executions.load()));
        check(r.toolCalls == 1, QStringLiteral("正常闭环：usage 统计工具 1 次（= %1）").arg(r.toolCalls));
        check(r.activeMs >= 0 && r.wallMs >= r.activeMs,
              QStringLiteral("正常闭环：活跃/墙钟耗时都有效（= %1 / %2 ms）")
                  .arg(r.activeMs).arg(r.wallMs));
        check(r.rounds == 2, QStringLiteral("正常闭环：轮数统计 2 轮（= %1）").arg(r.rounds));
    }

    // 场景 2：工具参数不是合法 JSON
    {
        std::atomic<int> executions{0};
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-invalid"),
                                        [&executions](AgentLoop &loop) {
            loop.registerTool(QStringLiteral("echo"), QStringLiteral("echo back"),
                              echoSchema(),
                              [&executions](const QJsonObject &) {
                                  ++executions;
                                  return QJsonObject{{QStringLiteral("ok"), true}};
                              },
                              /*cacheable=*/true);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("非法参数：请求没有失败"));
        check(r.chunks.join(QString()) == QLatin1String("INVALID_HANDLED"),
              QStringLiteral("非法参数：错误结果回给了模型（= %1）").arg(r.chunks.join(QString())));
        check(executions.load() == 0,
              QStringLiteral("非法参数：工具未被执行（= %1）").arg(executions.load()));
        check(r.toolCalls == 1, QStringLiteral("非法参数：usage 仍记 1 次（= %1）").arg(r.toolCalls));
    }

    // 场景 3：跨轮重复调用命中缓存
    {
        std::atomic<int> executions{0};
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-cache"),
                                        [&executions](AgentLoop &loop) {
            loop.registerTool(QStringLiteral("echo"), QStringLiteral("echo back"),
                              echoSchema(),
                              [&executions](const QJsonObject &args) {
                                  ++executions;
                                  return QJsonObject{{QStringLiteral("echoed"),
                                                      args.value(QStringLiteral("text"))
                                                          .toString()}};
                              },
                              /*cacheable=*/true);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("缓存命中：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("CACHE_OK"),
              QStringLiteral("缓存命中：最终正文正确（= %1）").arg(r.chunks.join(QString())));
        check(executions.load() == 1,
              QStringLiteral("缓存命中：工具只执行 1 次（= %1）").arg(executions.load()));
        check(r.toolCalls == 2, QStringLiteral("缓存命中：usage 记 2 次调用（= %1）").arg(r.toolCalls));
    }

    // 场景 4：finish_reason=length 且含半截整文件改写
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-length"),
                                        [](AgentLoop &) {});
        check(r.finished && r.error.isEmpty(), QStringLiteral("length 截断：重试后正常结束"));
        check(r.chunks.join(QString()).contains(QLatin1String("TRUNC_RECOVERED")),
              QStringLiteral("length 截断：重试正文已输出"));
        check(r.reset, QStringLiteral("length 截断：已回退半截草稿（streamReset）"));
        bool sawTruncationStatus = false;
        for (const QString &status : r.statuses) {
            if (status.contains(QStringLiteral("truncated")))
                sawTruncationStatus = true;
        }
        check(sawTruncationStatus, QStringLiteral("length 截断：给出了明确的截断提示"));
    }

    // 场景 5：上下文预算紧张时旧工具结果被打桩
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-ctx"),
                                        [](AgentLoop &loop) {
            loop.setContextTokens(4096);
            loop.registerTool(
                QStringLiteral("big"), QStringLiteral("return a large blob"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &args) {
                    const int size = args.value(QStringLiteral("size")).toInt(200);
                    return QJsonObject{{QStringLiteral("blob"),
                                        QString(size, QLatin1Char('x'))}};
                },
                /*cacheable=*/false);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("上下文打桩：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("CTX_STUBBED"),
              QStringLiteral("上下文打桩：请求体里出现了旧结果桩（= %1）")
                  .arg(r.chunks.join(QString())));
    }

    // 场景 5b：窗口充裕时，旧工具结果也会按轮龄打桩
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-age"),
                                        [](AgentLoop &loop) {
            loop.setContextTokens(200000); // 远大于总上下文：预算裁剪不会触发
            loop.registerTool(
                QStringLiteral("big"), QStringLiteral("return a large blob"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &args) {
                    const int size = args.value(QStringLiteral("size")).toInt(200);
                    // 带 truncated 的正文（分页读/按行截断）也必须能按轮龄老化：
                    // 之前按 truncated 跳过，导致 35KB 的读结果在之后每轮被完整重发。
                    return QJsonObject{{QStringLiteral("blob"),
                                        QString(size, QLatin1Char('x'))},
                                       {QStringLiteral("truncated"), true}};
                },
                /*cacheable=*/false);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("轮龄打桩：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("AGE_STUBBED"),
              QStringLiteral("轮龄打桩：窗口充裕时旧结果仍被替换（= %1）")
                  .arg(r.chunks.join(QString())));
    }

    // 场景 5c：read_file 结果被轮龄老化时，必须同步上报被丢弃的行区间，
    // 供上层移除读覆盖；否则模型再读同一页只会拿到「已读过」短桩。
    {
        QStringList agedPaths;
        QJsonArray agedRanges;
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-age-read"),
                                        [&](AgentLoop &loop) {
            loop.setContextTokens(200000);
            QObject::connect(&loop, &AgentLoop::readCoverageDropped, &loop,
                             [&agedPaths, &agedRanges](const QString &path,
                                                       const QJsonArray &ranges) {
                                 agedPaths << path;
                                 agedRanges = ranges;
                             });
            loop.registerTool(
                QStringLiteral("read_file"), QStringLiteral("read a file"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &) {
                    return QJsonObject{
                        {QStringLiteral("path"), QStringLiteral("data.txt")},
                        {QStringLiteral("total_lines"), 400},
                        {QStringLiteral("truncated"), false},
                        {QStringLiteral("source"), QStringLiteral("disk")},
                        {QStringLiteral("pending"), false},
                        {QStringLiteral("start_line"), 1},
                        {QStringLiteral("end_line"), 400},
                        {QStringLiteral("content"), QString(6000, QLatin1Char('x'))}};
                },
                /*cacheable=*/false);
        });
        check(r.finished && r.error.isEmpty(),
              QStringLiteral("读覆盖老化：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("AGE_READ_STUBBED"),
              QStringLiteral("读覆盖老化：旧读结果被替换（= %1）")
                  .arg(r.chunks.join(QString())));
        check(agedPaths.contains(QStringLiteral("data.txt")),
              QStringLiteral("读覆盖老化：上报被丢弃的文件（= %1 个）")
                  .arg(agedPaths.size()));
        const QJsonArray expectedRange =
            agedRanges.isEmpty() ? QJsonArray() : agedRanges.at(0).toArray();
        check(expectedRange.size() == 2 && expectedRange.at(0).toInt() == 1
                  && expectedRange.at(1).toInt() == 400,
              QStringLiteral("读覆盖老化：上报正确的行区间"));
    }

    // 场景 5d：同一路径第二次读取后钉住最新正文，后续轮龄老化不得把它移除。
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-pin-read"),
                                        [](AgentLoop &loop) {
            loop.setContextTokens(200000);
            loop.registerTool(
                QStringLiteral("read_file"), QStringLiteral("read a file"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &) {
                    return QJsonObject{
                        {QStringLiteral("path"), QStringLiteral("data.txt")},
                        {QStringLiteral("total_lines"), 400},
                        {QStringLiteral("truncated"), false},
                        {QStringLiteral("source"), QStringLiteral("disk")},
                        {QStringLiteral("pending"), false},
                        {QStringLiteral("start_line"), 1},
                        {QStringLiteral("end_line"), 400},
                        {QStringLiteral("content"), QString(6000, QLatin1Char('r'))}};
                },
                /*cacheable=*/false);
            loop.registerTool(
                QStringLiteral("big"), QStringLiteral("large filler result"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"), QJsonObject()}},
                [](const QJsonObject &) {
                    return QJsonObject{
                        {QStringLiteral("content"), QString(6000, QLatin1Char('b'))}};
                },
                /*cacheable=*/false);
        });
        check(r.finished && r.error.isEmpty(),
              QStringLiteral("重复读取钉住：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("PIN_OK"),
              QStringLiteral("重复读取钉住：第二次读取的正文未被老化（= %1）")
                  .arg(r.chunks.join(QString())));
    }

    // 场景 6：历史超预算压成一条说明，不能出现第二条 system
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-trim"),
                                        [](AgentLoop &loop) {
            loop.setContextTokens(4096); // 最小窗口，强制走到第 3 级裁剪
            const QString filler(1000, QLatin1Char('h'));
            QJsonArray messages{QJsonObject{
                {QStringLiteral("role"), QStringLiteral("system")},
                {QStringLiteral("content"), QStringLiteral("test system prompt")}}};
            for (int i = 0; i < 12; ++i) {
                messages.append(QJsonObject{
                    {QStringLiteral("role"), QStringLiteral("user")},
                    {QStringLiteral("content"),
                     QStringLiteral("question %1 ").arg(i) + filler}});
                messages.append(QJsonObject{
                    {QStringLiteral("role"), QStringLiteral("assistant")},
                    {QStringLiteral("content"),
                     QStringLiteral("answer %1 ").arg(i) + filler}});
            }
            loop.setMessages(messages);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("裁剪说明：请求正常结束"));
        check(r.chunks.join(QString()) == QLatin1String("TRIM_OK"),
              QStringLiteral("裁剪说明：只有一条 system 且带裁剪说明（= %1）")
                  .arg(r.chunks.join(QString())));
    }

    // 场景 7：模型把工具调用写成 DSML 正文，必须识别为残片并重试
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-dsml"),
                                        [](AgentLoop &) {});
        check(r.finished && r.error.isEmpty(), QStringLiteral("DSML 残片：重试后正常结束"));
        check(r.chunks.join(QString()).contains(QLatin1String("DSML_RECOVERED")),
              QStringLiteral("DSML 残片：最终正文已输出（= %1）").arg(r.chunks.join(QString())));
        check(r.reset, QStringLiteral("DSML 残片：残片已回退（streamReset）"));
        bool sawLeakStatus = false;
        for (const QString &status : r.statuses) {
            if (status.contains(QStringLiteral("tool_calls is missing")))
                sawLeakStatus = true;
        }
        check(sawLeakStatus, QStringLiteral("DSML 残片：给出了工具调用缺失提示"));
    }

    // 场景 8：工具名别称 exec_command 归一到 run_command
    {
        std::atomic<int> executions{0};
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-alias"),
                                        [&executions](AgentLoop &loop) {
            loop.registerTool(QStringLiteral("run_command"), QStringLiteral("run a command"),
                              QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                          {QStringLiteral("properties"),
                                           QJsonObject{{QStringLiteral("command"),
                                                        QJsonObject{{QStringLiteral("type"),
                                                                     QStringLiteral("string")}}}}}},
                              [&executions](const QJsonObject &) {
                                  ++executions;
                                  return QJsonObject{{QStringLiteral("ok"), true}};
                              },
                              /*cacheable=*/false);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("工具别称：请求正常结束"));
        check(executions.load() == 1,
              QStringLiteral("工具别称：exec_command 执行了 run_command（= %1）")
                  .arg(executions.load()));
        check(r.chunks.join(QString()).contains(QLatin1String("ALIAS_OK")),
              QStringLiteral("工具别称：最终正文正确（= %1）").arg(r.chunks.join(QString())));
    }

    // 场景 9：不同 offset 的重叠读取累计超阈值后必须注入收敛提示
    {
        const RunResult r = runScenario(baseUrl, QStringLiteral("tool-overlap-read"),
                                        [](AgentLoop &loop) {
            loop.registerTool(
                QStringLiteral("read_file"), QStringLiteral("read a file"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                            {QStringLiteral("properties"),
                             QJsonObject{{QStringLiteral("offset"),
                                          QJsonObject{{QStringLiteral("type"),
                                                       QStringLiteral("integer")}}},
                                         {QStringLiteral("limit"),
                                          QJsonObject{{QStringLiteral("type"),
                                                       QStringLiteral("integer")}}}}}},
                [](const QJsonObject &args) {
                    const int offset = args.value(QStringLiteral("offset")).toInt(1);
                    const int limit = args.value(QStringLiteral("limit")).toInt(20);
                    return QJsonObject{
                        {QStringLiteral("path"), QStringLiteral("data.txt")},
                        {QStringLiteral("start_line"), offset},
                        {QStringLiteral("end_line"), offset + limit - 1},
                        {QStringLiteral("total_lines"), 40},
                        {QStringLiteral("content"),
                         QString(limit, QLatin1Char('x')) + QLatin1Char('\n')},
                    };
                },
                /*cacheable=*/true);
        });
        check(r.finished && r.error.isEmpty(), QStringLiteral("重叠读取：请求正常结束"));
        check(r.chunks.join(QString()).contains(QLatin1String("OVERLAP_OK")),
              QStringLiteral("重叠读取：累计行数超阈值后注入了收敛提示（= %1）")
                  .arg(r.chunks.join(QString())));
    }

    // 场景 10：异步工具并发分组（P1-7）。
    // 异步工具都在界面线程启动，用「启动时间差 + 并发峰值 + 耗时」判断分组效果：
    //   - 跨组并行：两条调用几乎同时启动，并发峰值为 2；
    //   - 同组串行：分组键相同，第二条要等第一条完成才启动，峰值为 1；
    //   - 独占串行：无分组键的工具不参与并发批，后续调用也只能等它结束。
    constexpr int kAsyncDelayMs = 150;
    const auto checkAsyncScenarios = [baseUrl]() {
        struct Observation
        {
            QElapsedTimer clock;
            int executions = 0;
            int active = 0;
            int maxActive = 0;
            qint64 start[2] = {-1, -1};
            qint64 end[2] = {-1, -1};
        };

        const auto makeFn = [](Observation &obs) {
            return [&obs](const QJsonObject &args, AgentLoop::CancelToken,
                          std::function<void(const QJsonObject &)> done) {
                const QString tag = args.value(QStringLiteral("tag")).toString();
                const int slot = (tag == QLatin1String("b")) ? 1 : 0;
                obs.start[slot] = obs.clock.elapsed();
                ++obs.executions;
                ++obs.active;
                obs.maxActive = qMax(obs.maxActive, obs.active);
                QTimer::singleShot(kAsyncDelayMs, [&obs, slot, tag, done]() {
                    --obs.active;
                    obs.end[slot] = obs.clock.elapsed();
                    done(QJsonObject{{QStringLiteral("tag"), tag}});
                });
            };
        };
        const auto slowSchema = [] {
            return QJsonObject{
                {QStringLiteral("type"), QStringLiteral("object")},
                {QStringLiteral("properties"),
                 QJsonObject{
                     {QStringLiteral("tag"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                     {QStringLiteral("group"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}}}};
        };

        // 10.1 跨组并行
        {
            Observation obs;
            obs.clock.start();
            const RunResult r = runScenario(
                baseUrl, QStringLiteral("tool-async-parallel"),
                [&obs, &makeFn, &slowSchema](AgentLoop &loop) {
                    loop.registerAsyncTool(
                        QStringLiteral("slow"), QStringLiteral("async delay"),
                        slowSchema(), makeFn(obs),
                        [](const QJsonObject &args) {
                            return args.value(QStringLiteral("group")).toString();
                        });
                });
            bool sawParallelStatus = false;
            for (const QString &status : r.statuses) {
                if (status.contains(QStringLiteral("in parallel"))
                    && status.contains(QStringLiteral("2")))
                    sawParallelStatus = true;
            }
            const qint64 startGap = qAbs(obs.start[1] - obs.start[0]);
            const qint64 span = qMax(obs.end[0], obs.end[1]) - qMin(obs.start[0], obs.start[1]);
            check(r.finished && r.error.isEmpty(), QStringLiteral("跨组并行：请求正常结束"));
            check(obs.executions == 2, QStringLiteral("跨组并行：两条调用都执行（= %1）")
                                           .arg(obs.executions));
            check(obs.maxActive == 2, QStringLiteral("跨组并行：并发峰值 2（= %1）")
                                          .arg(obs.maxActive));
            check(startGap >= 0 && startGap < kAsyncDelayMs / 2,
                  QStringLiteral("跨组并行：几乎同时启动（间隔 %1 ms）").arg(startGap));
            check(span >= 0 && span < 2 * kAsyncDelayMs,
                  QStringLiteral("跨组并行：总耗时短于串行（%1 ms < %2 ms）")
                      .arg(span).arg(2 * kAsyncDelayMs));
            check(sawParallelStatus, QStringLiteral("跨组并行：给出了并行执行状态提示"));
        }

        // 10.2 同组串行
        {
            Observation obs;
            obs.clock.start();
            const RunResult r = runScenario(
                baseUrl, QStringLiteral("tool-async-same-group"),
                [&obs, &makeFn, &slowSchema](AgentLoop &loop) {
                    loop.registerAsyncTool(
                        QStringLiteral("slow"), QStringLiteral("async delay"),
                        slowSchema(), makeFn(obs),
                        [](const QJsonObject &args) {
                            return args.value(QStringLiteral("group")).toString();
                        });
                });
            bool sawParallelStatus = false;
            for (const QString &status : r.statuses) {
                if (status.contains(QStringLiteral("in parallel")))
                    sawParallelStatus = true;
            }
            const qint64 startGap = obs.start[1] - obs.start[0];
            check(r.finished && r.error.isEmpty(), QStringLiteral("同组串行：请求正常结束"));
            check(obs.executions == 2, QStringLiteral("同组串行：两条调用都执行（= %1）")
                                           .arg(obs.executions));
            check(obs.maxActive == 1, QStringLiteral("同组串行：并发峰值 1（= %1）")
                                          .arg(obs.maxActive));
            check(startGap >= kAsyncDelayMs / 2,
                  QStringLiteral("同组串行：后一条等前一条结束才启动（间隔 %1 ms）")
                      .arg(startGap));
            check(!sawParallelStatus, QStringLiteral("同组串行：没有并行执行状态提示"));
        }

        // 10.3 独占串行（独占工具后跟可并行工具，也不得并批）
        {
            Observation obs;
            obs.clock.start();
            const RunResult r = runScenario(
                baseUrl, QStringLiteral("tool-async-exclusive"),
                [&obs, &makeFn, &slowSchema](AgentLoop &loop) {
                    // 不传 groupFn：该工具独占，不参与并发批
                    loop.registerAsyncTool(QStringLiteral("exclusive"),
                                           QStringLiteral("exclusive async"),
                                           slowSchema(), makeFn(obs));
                    loop.registerAsyncTool(
                        QStringLiteral("slow"), QStringLiteral("async delay"),
                        slowSchema(), makeFn(obs),
                        [](const QJsonObject &args) {
                            return args.value(QStringLiteral("group")).toString();
                        });
                });
            bool sawParallelStatus = false;
            for (const QString &status : r.statuses) {
                if (status.contains(QStringLiteral("in parallel")))
                    sawParallelStatus = true;
            }
            const qint64 startGap = obs.start[1] - obs.start[0];
            check(r.finished && r.error.isEmpty(), QStringLiteral("独占串行：请求正常结束"));
            check(obs.executions == 2, QStringLiteral("独占串行：两条调用都执行（= %1）")
                                           .arg(obs.executions));
            check(obs.maxActive == 1, QStringLiteral("独占串行：并发峰值 1（= %1）")
                                          .arg(obs.maxActive));
            check(startGap >= kAsyncDelayMs / 2,
                  QStringLiteral("独占串行：后一条等前一条结束才启动（间隔 %1 ms）")
                      .arg(startGap));
            check(!sawParallelStatus, QStringLiteral("独占串行：没有并行执行状态提示"));
        }
    };

    checkAsyncScenarios();

    // 总时长到点：在请求在途时中断并走收尾，不能把整次回答判失败
    {
        const RunResult r = runScenario(
            baseUrl, QStringLiteral("tool-total-timeout"),
            [](AgentLoop &loop) { loop.setTotalTimeoutMs(250); }, 15000);
        const QString joined = r.chunks.join(QString());
        check(r.finished && r.error.isEmpty(),
              QStringLiteral("总时长到点：优雅收尾而非失败（%1）").arg(r.error));
        check(joined.contains(QLatin1String("TOTAL_TIMEOUT_DONE")),
              QStringLiteral("总时长到点：收尾回答仍写入正文"));
        check(joined.contains(QStringLiteral("Run budget reached")),
              QStringLiteral("总时长到点：正文有可见边界说明"));
    }

    checkResumeScenario(baseUrl);
    checkTaskStateScenario(baseUrl);
    checkProviderCapabilities();
    checkTaskStore();

    checkBudgetExtensionScenario(baseUrl);
    checkBudgetNoHardCapScenario(baseUrl);
    checkTaskBudgetGateScenario(baseUrl);
    checkApprovalPauseScenario(baseUrl);
    checkLongToolScenario(baseUrl);
    checkConvergenceNudgeScenario(baseUrl);
    checkAssistantCompactionScenario(baseUrl);
    checkAgedDigestScenario(baseUrl);
    checkRollingCompactionScenario(baseUrl);
    checkDuplicateStatsScenario(baseUrl);

    checkIndexFallback();

    gFailures += runStagedToolScenarios(baseUrl);

    out << (gFailures == 0 ? QStringLiteral("全部通过\n")
                           : QStringLiteral("失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
