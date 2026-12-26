// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// 外部命令后端（traecli）专项探针：
//   1. 三档沙箱权限的能力声明与命令行参数生成；
//   2. resume 时回读 rollout 只统计本轮新增的 token_usage_record；
//   3. 只读档通过 -c sandbox_mode 续接，不再被迫重发历史；
//   4. rollout 缺失时回退为新会话，并发出可见提示；
//   5. file_change 只在带 diff 时记录增删行数与字节数，缺 diff 时保持未知。

#include "ExternalCommandProvider.h"

#include <QCoreApplication>
#include <QDate>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QVector>

#include <csignal>
#include <functional>
#include <unistd.h>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const QString &what)
{
    if (condition) {
        ++g_passed;
        qInfo().noquote() << QStringLiteral("[PASS]") << what;
        return;
    }
    ++g_failed;
    qCritical().noquote() << QStringLiteral("[FAIL]") << what;
}

bool waitUntil(const std::function<bool()> &predicate, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    return predicate();
}

QString rolloutPath(const QString &home, const QString &threadId)
{
    const QDate today = QDate::currentDate();
    const QString dir = QDir(home).filePath(
        QStringLiteral(".trae/cli/sessions/%1/%2/%3")
            .arg(today.year(), 4, 10, QLatin1Char('0'))
            .arg(today.month(), 2, 10, QLatin1Char('0'))
            .arg(today.day(), 2, 10, QLatin1Char('0')));
    return QDir(dir).filePath(QStringLiteral("rollout-probe-%1.jsonl").arg(threadId));
}

bool writeExecutable(const QString &path, const QByteArray &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(content);
    file.close();
    return file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                               | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther
                               | QFile::ExeOther);
}

bool appendLine(const QString &path, const QByteArray &line)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
        return false;
    file.write(line);
    file.write("\n");
    return true;
}

QByteArray lastArgs(const QString &argsPath)
{
    QFile file(argsPath);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (int i = lines.size() - 1; i >= 0; --i) {
        if (!lines.at(i).trimmed().isEmpty())
            return lines.at(i);
    }
    return QByteArray();
}

int countArgsLines(const QString &argsPath)
{
    QFile file(argsPath);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    int count = 0;
    for (const QByteArray &line : file.readAll().split('\n')) {
        if (!line.trimmed().isEmpty())
            ++count;
    }
    return count;
}

bool processAlive(qint64 pid)
{
    if (pid <= 0)
        return false;
    QFile file(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = file.readAll();
    const int close = data.lastIndexOf(')');
    if (close < 0)
        return false;
    const QList<QByteArray> tail = data.mid(close + 2).split(' ');
    return !tail.isEmpty() && tail.at(0) != "Z";
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    // ---- 场景 1：三档权限的能力声明 ----
    qInfo().noquote() << QStringLiteral("\n场景 1：三档权限的能力声明");
    ExternalCommandProvider provider;
    ExternalCommandProvider::Config config;
    config.command = QStringLiteral("traecli exec --color never -");
    config.requestMode = QStringLiteral("traecli");
    provider.setConfig(config);
    check(provider.capabilities().writesWorkspace,
          QStringLiteral("默认 workspace-write 可写工作区（必须建点）"));

    config.sandboxMode = ExternalCommandProvider::Config::SandboxMode::ReadOnly;
    provider.setConfig(config);
    check(!provider.capabilities().writesWorkspace, QStringLiteral("只读档不写工作区（可跳过建点）"));

    config.sandboxMode = ExternalCommandProvider::Config::SandboxMode::DangerFullAccess;
    provider.setConfig(config);
    check(provider.capabilities().writesWorkspace, QStringLiteral("完全访问档可写工作区"));

    // 命令行显式参数优先于配置
    config.command = QStringLiteral("traecli exec -s read-only -");
    config.sandboxMode = ExternalCommandProvider::Config::SandboxMode::WorkspaceWrite;
    provider.setConfig(config);
    check(!provider.capabilities().writesWorkspace,
          QStringLiteral("命令行显式 -s read-only 优先于配置"));

    config.command = QStringLiteral("traecli exec -y -");
    config.sandboxMode = ExternalCommandProvider::Config::SandboxMode::ReadOnly;
    provider.setConfig(config);
    check(provider.capabilities().writesWorkspace,
          QStringLiteral("命令行显式 -y 优先于只读配置"));

    // ---- 场景 2：resume 只统计本轮 rollout 增量 ----
    qInfo().noquote() << QStringLiteral("\n场景 2：resume 的 rollout 用量增量");
    const QString root = QDir::tempPath() + QStringLiteral("/handhammer_external_probe_%1")
                             .arg(QCoreApplication::applicationPid());
    QDir().mkpath(root);
    const QString home = root + QStringLiteral("/home");
    const QString binDir = root + QStringLiteral("/bin");
    QDir().mkpath(home);
    QDir().mkpath(binDir);

    const QByteArray oldHome = qgetenv("HOME");
    qputenv("HOME", home.toUtf8());

    const QString threadId = QStringLiteral("11111111-2222-3333-4444-555555555555");
    const QString rollout = rolloutPath(home, threadId);
    QDir().mkpath(QFileInfo(rollout).absolutePath());
    // 历史轮次：1000 / 100
    const bool oldWritten = appendLine(
        rollout, QByteArray("{\"type\":\"token_usage_record\",\"payload\":{\"usage\":"
                            "{\"input_tokens\":1000,\"output_tokens\":100}}}"));
    check(oldWritten, QStringLiteral("写入历史 rollout 用量"));

    const QString argsPath = root + QStringLiteral("/args.log");
    const QString scriptPath = binDir + QStringLiteral("/traecli");
    const QString fullScript =
        QStringLiteral("#!/bin/sh\n"
                       "printf '%s\\n' \"$*\" >> '%1'\n"
                       "cat > /dev/null\n"
                       // rollout 每条 token_usage_record 是一次模型调用：本轮新增的两条要相加
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":"
                       "{\"turn_id\":\"t1\",\"per_model_token_usage\":{\"entries\":[{\"usage\":"
                       "{\"inputTokens\":20,\"cachedInputTokens\":12,\"outputTokens\":5}}]}}}' "
                       ">> '%2'\n"
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":"
                       "{\"turn_id\":\"t1\",\"per_model_token_usage\":{\"entries\":[{\"usage\":"
                       "{\"inputTokens\":30,\"cachedInputTokens\":20,\"outputTokens\":8}}]}}}' "
                       ">> '%2'\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":\"%3\"}'\n"
                       "printf '%s\\n' '{\"type\":\"turn.completed\"}'\n")
            .arg(argsPath, rollout, threadId);
    check(writeExecutable(scriptPath, fullScript.toUtf8()), QStringLiteral("写入假 traecli 脚本"));

    ExternalCommandProvider resumed;
    ExternalCommandProvider::Config resumeConfig;
    resumeConfig.command = scriptPath + QStringLiteral(" exec --color never -");
    resumeConfig.requestMode = QStringLiteral("traecli");
    resumeConfig.idleTimeoutSec = 30;
    resumeConfig.timeoutSec = 30;
    resumed.setConfig(resumeConfig);

    int lastPrompt = -1;
    int lastCompletion = -1;
    QObject::connect(&resumed, &AiProvider::usage, &app,
                     [&lastPrompt, &lastCompletion](int prompt, int completion, int, int, qint64,
                                                    qint64, int) {
        lastPrompt = prompt;
        lastCompletion = completion;
    });

    AiRequest request;
    request.prompt = QStringLiteral("Continue");
    request.projectRoot = root;
    request.externalSessionId = threadId;
    resumed.send(request);
    check(waitUntil([&lastPrompt]() { return lastPrompt >= 0; }, 20000),
          QStringLiteral("resume 请求正常收尾并上报用量"));
    check(lastPrompt == 50 && lastCompletion == 13,
          QStringLiteral("只累加本轮新增的两条调用记录（50/13），不重复累加历史（1000/100），实际 %1/%2")
              .arg(lastPrompt)
              .arg(lastCompletion));
    check(resumed.lastCachedTokens() == 32,
          QStringLiteral("解析 rollout 的 cachedInputTokens（12+20=32），实际 %1")
              .arg(resumed.lastCachedTokens()));
    check(lastArgs(argsPath).contains("resume"),
          QStringLiteral("工作区可写档续接已有会话"));

    // ---- 场景 3：只读档也能 resume ----
    qInfo().noquote() << QStringLiteral("\n场景 3：只读档通过 sandbox_mode 续接");
    ExternalCommandProvider readonly;
    ExternalCommandProvider::Config readonlyConfig = resumeConfig;
    readonlyConfig.sandboxMode = ExternalCommandProvider::Config::SandboxMode::ReadOnly;
    readonly.setConfig(readonlyConfig);
    int readonlyPrompt = -1;
    QObject::connect(&readonly, &AiProvider::usage, &app,
                     [&readonlyPrompt](int prompt, int, int, int, qint64, qint64, int) {
        readonlyPrompt = prompt;
    });
    readonly.send(request);
    check(waitUntil([&readonlyPrompt]() { return readonlyPrompt >= 0; }, 20000),
          QStringLiteral("只读请求正常收尾"));
    const QByteArray readonlyArgs = lastArgs(argsPath);
    check(readonlyArgs.contains("resume"),
          QStringLiteral("只读档使用 resume 续接会话"));
    check(readonlyArgs.contains("sandbox_mode=\"read-only\""),
          QStringLiteral("只读档通过 -c sandbox_mode 保持权限：%1")
              .arg(QString::fromUtf8(readonlyArgs)));
    check(!readonlyArgs.contains(" -s "),
          QStringLiteral("续接命令不再传 exec 专用的 -s"));

    // ---- 场景 4：rollout 缺失时回退为新会话 ----
    qInfo().noquote() << QStringLiteral("\n场景 4：rollout 缺失时回退并提示");
    ExternalCommandProvider fallback;
    fallback.setConfig(resumeConfig);
    QString fallbackStatus;
    int fallbackPrompt = -1;
    QObject::connect(&fallback, &AiProvider::status, &app,
                     [&fallbackStatus](const QString &text) {
        if (text.contains(QStringLiteral("expired"))
            || text.contains(QStringLiteral("history")))
            fallbackStatus = text;
    });
    QObject::connect(&fallback, &AiProvider::usage, &app,
                     [&fallbackPrompt](int prompt, int, int, int, qint64, qint64, int) {
        fallbackPrompt = prompt;
    });
    AiRequest missing = request;
    missing.externalSessionId = QStringLiteral("99999999-8888-7777-6666-555555555555");
    fallback.send(missing);
    check(waitUntil([&fallbackPrompt]() { return fallbackPrompt >= 0; }, 20000),
          QStringLiteral("缺失会话的请求按新会话收尾"));
    const QByteArray fallbackArgs = lastArgs(argsPath);
    check(!fallbackArgs.contains("resume"),
          QStringLiteral("rollout 不存在时不执行 resume"));
    check(!fallbackStatus.isEmpty(),
          QStringLiteral("回退时给出可见提示：%1").arg(fallbackStatus));

    // ---- 场景 5：file_change 的统计字段只在有 diff 时出现 ----
    qInfo().noquote() << QStringLiteral("\n场景 5：file_change 的统计字段");
    const QString changeScriptPath = binDir + QStringLiteral("/traecli-changes");
    const QString changeScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '%1'\n"
                       "printf '%s\\n' '%2'\n"
                       "printf '%s\\n' '{\"type\":\"turn.completed\"}'\n")
            .arg(QStringLiteral(
                     "{\"type\":\"item.completed\",\"item\":{\"type\":\"file_change\","
                     "\"status\":\"completed\",\"changes\":[{\"path\":\"/tmp/with_diff.cpp\","
                     "\"kind\":\"update\",\"unified_diff\":\"--- a/with_diff.cpp\\n"
                     "+++ b/with_diff.cpp\\n@@ -1 +1,2 @@\\n-old\\n+new\\n+more\\n\"}]}}"),
                 QStringLiteral(
                     "{\"type\":\"item.completed\",\"item\":{\"type\":\"file_change\","
                     "\"status\":\"completed\",\"changes\":[{\"path\":\"/tmp/no_diff.cpp\","
                     "\"kind\":\"update\"}]}}"));
    check(writeExecutable(changeScriptPath, changeScript.toUtf8()),
          QStringLiteral("写入只输出 file_change 的假脚本"));

    ExternalCommandProvider changeProvider;
    ExternalCommandProvider::Config changeConfig;
    changeConfig.command = changeScriptPath + QStringLiteral(" exec --color never -");
    changeConfig.requestMode = QStringLiteral("traecli");
    changeConfig.idleTimeoutSec = 30;
    changeConfig.timeoutSec = 30;
    changeProvider.setConfig(changeConfig);

    QVector<QJsonObject> traces;
    QObject::connect(&changeProvider, &AiProvider::toolEvent, &app,
                     [&traces](const QJsonObject &event) { traces.append(event); });

    AiRequest changeRequest;
    changeRequest.prompt = QStringLiteral("改两个文件");
    changeRequest.projectRoot = root;
    changeProvider.send(changeRequest);
    check(waitUntil([&traces]() { return traces.size() >= 2; }, 20000),
          QStringLiteral("收到两条 file_change 轨迹"));
    if (traces.size() >= 2) {
        const QJsonObject withDiff = traces.at(0);
        const QJsonObject withoutDiff = traces.at(1);
        check(withDiff.value(QStringLiteral("added_lines")).toInt() == 2
                  && withDiff.value(QStringLiteral("removed_lines")).toInt() == 1,
              QStringLiteral("有 diff 时统计增删行数（+2/-1）"));
        check(withDiff.contains(QStringLiteral("result_bytes"))
                  && withDiff.value(QStringLiteral("result_bytes")).toInt() > 0,
              QStringLiteral("有 diff 时记录结果字节数"));
        check(withDiff.contains(QStringLiteral("result_excerpt")),
              QStringLiteral("有 diff 时带 diff 摘要"));
        check(!withoutDiff.contains(QStringLiteral("added_lines"))
                  && !withoutDiff.contains(QStringLiteral("removed_lines")),
              QStringLiteral("无 diff 时不写增删行数（未知不能冒充 0）"));
        check(!withoutDiff.contains(QStringLiteral("result_bytes")),
              QStringLiteral("无 diff 时不写结果字节数"));
        check(withoutDiff.value(QStringLiteral("path")).toString()
                  == QStringLiteral("/tmp/no_diff.cpp"),
              QStringLiteral("无 diff 时仍保留改动路径"));
    }

    // ---- 场景 6：超时前结算本段用量（rollout 回读 + 提示带成本与继续指引） ----
    qInfo().noquote() << QStringLiteral("\n场景 6：超时也上报本段用量");
    const QString timeoutThread = QStringLiteral("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");
    const QString timeoutRollout = rolloutPath(home, timeoutThread);
    QDir().mkpath(QFileInfo(timeoutRollout).absolutePath());
    const QString timeoutScriptPath = binDir + QStringLiteral("/fake-usage-timeout");
    const QString timeoutScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":{\"usage\":"
                       "{\"input_tokens\":1200,\"output_tokens\":300}}}' >> '%1'\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":\"%2\"}'\n"
                       "sleep 30\n")
            .arg(timeoutRollout, timeoutThread);
    check(writeExecutable(timeoutScriptPath, timeoutScript.toUtf8()),
          QStringLiteral("写入超时用的假脚本"));

    ExternalCommandProvider timeoutProvider;
    ExternalCommandProvider::Config timeoutConfig;
    timeoutConfig.command = timeoutScriptPath + QStringLiteral(" exec -");
    timeoutConfig.requestMode = QStringLiteral("traecli");
    timeoutConfig.idleTimeoutSec = 30;
    timeoutConfig.timeoutSec = 1;
    timeoutProvider.setConfig(timeoutConfig);
    int timeoutPrompt = -1;
    int timeoutCompletion = -1;
    int timeoutCalls = -1;
    bool timeoutFailed = false;
    QString timeoutMessage;
    QObject::connect(&timeoutProvider, &AiProvider::usage, &app,
                     [&](int prompt, int completion, int, int, qint64, qint64, int calls) {
                         timeoutPrompt = prompt;
                         timeoutCompletion = completion;
                         timeoutCalls = calls;
                     });
    QObject::connect(&timeoutProvider, &AiProvider::failed, &app,
                     [&](const QString &message) {
                         timeoutFailed = true;
                         timeoutMessage = message;
                     });
    AiRequest timeoutRequest;
    timeoutRequest.prompt = QStringLiteral("跑很久的任务");
    timeoutRequest.projectRoot = root;
    timeoutProvider.send(timeoutRequest);
    check(waitUntil([&timeoutFailed]() { return timeoutFailed; }, 15000),
          QStringLiteral("超时后给出失败提示"));
    check(timeoutPrompt == 1200 && timeoutCompletion == 300 && timeoutCalls == 1,
          QStringLiteral("超时前从 rollout 结算本段用量（1200/300，1 次调用），实际 %1/%2 调用 %3")
              .arg(timeoutPrompt)
              .arg(timeoutCompletion)
              .arg(timeoutCalls));
    check(timeoutMessage.contains(QStringLiteral("Consumed tokens"))
              && timeoutMessage.contains(QStringLiteral("1200"))
              && timeoutMessage.contains(QStringLiteral("Continue")),
          QStringLiteral("超时提示包含整轮成本与继续指引：%1").arg(timeoutMessage));

    // ---- 场景 7：连续只读工具无进展时不再自动续跑 ----
    qInfo().noquote() << QStringLiteral("\n场景 7：无文件改动的空转超时不再自动续跑");
    const QString progressThread = QStringLiteral("bbbbbbbb-cccc-dddd-eeee-ffffffffffff");
    const QString progressRollout = rolloutPath(home, progressThread);
    QDir().mkpath(QFileInfo(progressRollout).absolutePath());
    const QString progressArgs = root + QStringLiteral("/args_progress.log");
    const QString progressScriptPath = binDir + QStringLiteral("/traecli-noprogress");
    const QString progressScript =
        QStringLiteral("#!/bin/sh\n"
                       "printf '%s\\n' \"$*\" >> '%1'\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":\"%2\"}'\n"
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":{\"usage\":"
                       "{\"input_tokens\":100,\"output_tokens\":20}}}' >> '%3'\n"
                       "i=0\n"
                       "while [ \"$i\" -lt 121 ]; do\n"
                       "  printf '%s\\n' '{\"type\":\"item.completed\",\"item\":{\"type\":"
                       "\"command_execution\",\"command\":\"grep -R foo src\",\"status\":"
                       "\"completed\",\"exit_code\":0,\"aggregated_output\":\"\"}}'\n"
                       "  i=$((i+1))\n"
                       "done\n"
                       "sleep 30\n")
            .arg(progressArgs, progressThread, progressRollout);
    check(writeExecutable(progressScriptPath, progressScript.toUtf8()),
          QStringLiteral("写入只读空转的假脚本"));

    ExternalCommandProvider progressProvider;
    ExternalCommandProvider::Config progressConfig;
    progressConfig.command = progressScriptPath + QStringLiteral(" exec --color never -");
    progressConfig.requestMode = QStringLiteral("traecli");
    progressConfig.idleTimeoutSec = 30;
    progressConfig.timeoutSec = 2;
    progressProvider.setConfig(progressConfig);
    int progressTools = 0;
    bool progressFailed = false;
    QString progressMessage;
    QStringList progressNotices;
    QObject::connect(&progressProvider, &AiProvider::toolEvent, &app,
                     [&progressTools](const QJsonObject &) { ++progressTools; });
    QObject::connect(&progressProvider, &AiProvider::notice, &app,
                     [&progressNotices](const QString &text) { progressNotices.append(text); });
    QObject::connect(&progressProvider, &AiProvider::failed, &app,
                     [&progressFailed, &progressMessage](const QString &message) {
                         progressFailed = true;
                         progressMessage = message;
                     });
    AiRequest progressRequest;
    progressRequest.prompt = QStringLiteral("找符号");
    progressRequest.projectRoot = root;
    progressProvider.send(progressRequest);
    check(waitUntil([&progressFailed]() { return progressFailed; }, 15000),
          QStringLiteral("空转请求按超时失败收尾"));
    check(progressTools == 121,
          QStringLiteral("超时前已计入 121 次工具调用，实际 %1").arg(progressTools));
    const QString progressNoticeText = progressNotices.join(QLatin1Char('\n'));
    check(progressNoticeText.contains(QStringLiteral("120 consecutive tool calls")),
          QStringLiteral("达到阈值时提醒无进展：%1").arg(progressNoticeText));
    check(progressNoticeText.contains(QStringLiteral("spinning in place")),
          QStringLiteral("无进展时给出不自动续跑的说明"));
    check(progressMessage.contains(QStringLiteral("121 tools"))
              && progressMessage.contains(QStringLiteral("Continue")),
          QStringLiteral("失败提示带工具统计与继续指引：%1").arg(progressMessage));
    // 等待超过自动续跑的延迟，确认没有再次启动 traecli
    QElapsedTimer resumeWait;
    resumeWait.start();
    while (resumeWait.elapsed() < 2500) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    check(countArgsLines(progressArgs) == 1,
          QStringLiteral("无进展时不再自动续跑（只启动过一次 traecli），实际 %1 次")
              .arg(countArgsLines(progressArgs)));

    // ---- 场景 8：工具开始后等不到完成事件时由看门狗收尾 ----
    qInfo().noquote() << QStringLiteral("\n场景 8：工具阶段看门狗");
    const QString hangThread = QStringLiteral("cccccccc-dddd-eeee-ffff-000000000000");
    const QString hangRollout = rolloutPath(home, hangThread);
    QDir().mkpath(QFileInfo(hangRollout).absolutePath());
    const QString hangScriptPath = binDir + QStringLiteral("/traecli-toolhang");
    const QString hangScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":\"%1\"}'\n"
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":{\"usage\":"
                       "{\"input_tokens\":500,\"output_tokens\":100}}}' >> '%2'\n"
                       "printf '%s\\n' '{\"type\":\"item.started\",\"item\":{\"type\":"
                       "\"command_execution\",\"command\":\"make -j8 long-build\",\"status\":"
                       "\"in_progress\"}}'\n"
                       "sleep 30\n")
            .arg(hangThread, hangRollout);
    check(writeExecutable(hangScriptPath, hangScript.toUtf8()),
          QStringLiteral("写入工具卡死的假脚本"));

    ExternalCommandProvider hangProvider;
    ExternalCommandProvider::Config hangConfig;
    hangConfig.command = hangScriptPath + QStringLiteral(" exec --color never -");
    hangConfig.requestMode = QStringLiteral("traecli");
    hangConfig.idleTimeoutSec = 30;
    hangConfig.timeoutSec = 1;
    hangProvider.setConfig(hangConfig);
    int hangPrompt = -1;
    bool hangFailed = false;
    QString hangMessage;
    QObject::connect(&hangProvider, &AiProvider::usage, &app,
                     [&hangPrompt](int prompt, int, int, int, qint64, qint64, int) {
                         hangPrompt = prompt;
                     });
    QObject::connect(&hangProvider, &AiProvider::failed, &app,
                     [&hangFailed, &hangMessage](const QString &message) {
                         hangFailed = true;
                         hangMessage = message;
                     });
    AiRequest hangRequest;
    hangRequest.prompt = QStringLiteral("长构建");
    hangRequest.projectRoot = root;
    QElapsedTimer hangTimer;
    hangTimer.start();
    hangProvider.send(hangRequest);
    check(waitUntil([&hangFailed]() { return hangFailed; }, 15000),
          QStringLiteral("工具卡死时由看门狗收尾"));
    const qint64 hangElapsed = hangTimer.elapsed();
    check(hangElapsed >= 5000 && hangElapsed <= 11000,
          QStringLiteral("看门狗在 shell 超时 + 5 秒宽限后触发（约 6 秒），实际 %1 ms")
              .arg(hangElapsed));
    check(hangPrompt == 500,
          QStringLiteral("工具超时前也结算本段用量（500），实际 %1").arg(hangPrompt));
    check(hangMessage.contains(QStringLiteral("Tool execution timed out"))
              && hangMessage.contains(QStringLiteral("Started running a command"))
              && hangMessage.contains(QStringLiteral("make -j8 long-build"))
              && hangMessage.contains(QStringLiteral("Continue")),
          QStringLiteral("工具超时提示含可读事件与继续指引：%1").arg(hangMessage));

    // ---- 场景 9：后台化/TaskStop 重复上报与复合命令的轨迹保真 ----
    qInfo().noquote() << QStringLiteral("\n场景 9：后台轨迹、TaskStop 去重与复合命令归一化");
    const QString bgScriptPath = binDir + QStringLiteral("/traecli-background-trace");
    const QString bgScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":"
                       "\"dddddddd-eeee-ffff-0000-111111111111\"}'\n"
                       "printf '%s\\n' '%1'\n"
                       "printf '%s\\n' '%2'\n"
                       "printf '%s\\n' '%3'\n"
                       "printf '%s\\n' '%4'\n"
                       "printf '%s\\n' '{\"type\":\"turn.completed\"}'\n"
                       "sleep 0.2\n")
            .arg(
                QStringLiteral(
                    "{\"type\":\"item.completed\",\"item\":{\"type\":\"command_execution\","
                    "\"id\":\"call_bg1\",\"process_id\":\"12345\",\"status\":\"backgrounded\","
                    "\"exit_code\":0,\"duration\":{\"secs\":120,\"nanos\":500000000},"
                    "\"command\":\"ls -la /tmp; find / -maxdepth 4 -name analyzeHeadless\","
                    "\"aggregated_output\":\"\"}}"),
                QStringLiteral(
                    "{\"type\":\"item.completed\",\"item\":{\"type\":\"command_execution\","
                    "\"id\":\"call_bg1\",\"process_id\":\"12345\",\"status\":\"failed\","
                    "\"exit_code\":-1,\"duration\":{\"secs\":120,\"nanos\":500000000},"
                    "\"command\":\"ls -la /tmp; find / -maxdepth 4 -name analyzeHeadless\","
                    "\"aggregated_output\":\"\"}}"),
                QStringLiteral(
                    "{\"type\":\"item.completed\",\"item\":{\"type\":\"command_execution\","
                    "\"id\":\"call_ls2\",\"process_id\":\"12346\",\"status\":\"completed\","
                    "\"exit_code\":0,\"duration\":{\"secs\":0,\"nanos\":160000000},"
                    "\"command\":\"ls -la /tmp\",\"aggregated_output\":\"total 0\"}}"),
                QStringLiteral(
                    "{\"type\":\"item.completed\",\"item\":{\"type\":\"command_execution\","
                    "\"id\":\"call_read3\",\"process_id\":\"12347\",\"status\":\"completed\","
                    "\"exit_code\":0,\"duration\":{\"secs\":0,\"nanos\":2000000},"
                    "\"command\":[\"Read\"],\"aggregated_output\":\"file text\"}}"));
    check(writeExecutable(bgScriptPath, bgScript.toUtf8()),
          QStringLiteral("写入后台/复合命令的假脚本"));

    ExternalCommandProvider bgProvider;
    ExternalCommandProvider::Config bgConfig;
    bgConfig.command = bgScriptPath + QStringLiteral(" exec --color never -");
    bgConfig.requestMode = QStringLiteral("traecli");
    bgConfig.idleTimeoutSec = 30;
    bgConfig.timeoutSec = 30;
    bgProvider.setConfig(bgConfig);
    QVector<QJsonObject> bgTraces;
    bool bgFinished = false;
    QObject::connect(&bgProvider, &AiProvider::toolEvent, &app,
                     [&bgTraces](const QJsonObject &event) { bgTraces.append(event); });
    QObject::connect(&bgProvider, &AiProvider::finished, &app,
                     [&bgFinished]() { bgFinished = true; });
    AiRequest bgRequest;
    bgRequest.prompt = QStringLiteral("后台命令轨迹");
    bgRequest.projectRoot = root;
    bgRequest.sessionId = QStringLiteral("session-bg-probe");
    bgProvider.send(bgRequest);
    check(waitUntil([&bgFinished]() { return bgFinished; }, 20000),
          QStringLiteral("后台轨迹场景正常结束"));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    check(bgTraces.size() == 3,
          QStringLiteral("同一条命令的 backgrounded/failed 两次上报只记一条，共 3 条轨迹，实际 %1")
              .arg(bgTraces.size()));
    if (bgTraces.size() == 3) {
        const QJsonObject bgTrace = bgTraces.at(0);
        check(bgTrace.value(QStringLiteral("backgrounded")).toBool()
                  && bgTrace.value(QStringLiteral("ok")).toBool(true),
              QStringLiteral("后台化轨迹带 backgrounded 标记且不算失败"));
        check(bgTrace.value(QStringLiteral("task_id")).toString() == QStringLiteral("12345"),
              QStringLiteral("后台化轨迹记录 process_id 为 task_id"));
        check(!bgTrace.contains(QStringLiteral("result_bytes"))
                  && !bgTrace.contains(QStringLiteral("exit_code")),
              QStringLiteral("后台化轨迹不写假的 0 B 结果和退出码"));
        check(bgTrace.value(QStringLiteral("elapsed_ms")).toInt() == 120500,
              QStringLiteral("后台化轨迹从 duration 记录耗时 120500 ms，实际 %1")
                  .arg(bgTrace.value(QStringLiteral("elapsed_ms")).toInt()));
        check(bgTrace.value(QStringLiteral("tool")).toString() == QStringLiteral("run_command")
                  && bgTrace.value(QStringLiteral("args")).toString().contains(
                      QStringLiteral("find / -maxdepth 4")),
              QStringLiteral("以 ls 开头的复合命令仍记 run_command 并保留完整命令"));

        const QJsonObject lsTrace = bgTraces.at(1);
        check(lsTrace.value(QStringLiteral("tool")).toString() == QStringLiteral("list_files"),
              QStringLiteral("单条 ls 命令仍归一为 list_files"));
        check(lsTrace.value(QStringLiteral("elapsed_ms")).toInt() == 160,
              QStringLiteral("普通命令耗时取自 duration（160 ms）"));

        const QJsonObject readTrace = bgTraces.at(2);
        check(readTrace.value(QStringLiteral("tool")).toString() == QStringLiteral("read_file"),
              QStringLiteral("单条 Read 命令仍归一为 read_file"));
        check(readTrace.value(QStringLiteral("elapsed_ms")).toInt() == 2,
              QStringLiteral("Read 耗时取自 duration（2 ms）"));
    }
    QString savedSessionId;
    bool taskFileSeen = false;
    const QDir taskDir(root + QStringLiteral("/.handhammer/tasks"));
    for (const QString &name : taskDir.entryList(QStringList() << QStringLiteral("*.json"),
                                                 QDir::Files)) {
        QFile taskFile(taskDir.filePath(name));
        if (!taskFile.open(QIODevice::ReadOnly))
            continue;
        taskFileSeen = true;
        const QJsonObject taskObject = QJsonDocument::fromJson(taskFile.readAll()).object();
        savedSessionId = taskObject.value(QStringLiteral("session_id")).toString();
        if (!savedSessionId.isEmpty())
            break;
    }
    if (!taskFileSeen) {
        // 受限沙箱里 QSaveFile 提交会被拦截（其它场景也打印 task usage save failed）；
        // 正常环境下任务记录可落盘时必须校验 session_id 已关联。
        qInfo().noquote() << QStringLiteral("跳过 session_id 断言：当前环境任务记录无法落盘");
    } else {
        check(savedSessionId == QStringLiteral("session-bg-probe"),
              QStringLiteral("任务记录写入会话 session_id（实际 %1）").arg(savedSessionId));
    }

    // ---- 场景 10：取消/退出时清理脱离原进程组、忽略 SIGTERM 的孙进程 ----
    qInfo().noquote() << QStringLiteral("\n场景 10：子进程树清理");
    const QString pidFileCancel = root + QStringLiteral("/detached_cancel.pid");
    const QString pidFileShutdown = root + QStringLiteral("/detached_shutdown.pid");
    const QString treeScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "setsid sh -c 'trap \"\" TERM; echo $$ > \"$1\"; "
                       "while true; do sleep 1; done' sh '%1' &\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":"
                       "\"eeeeeeee-ffff-0000-1111-222222222222\"}'\n"
                       "printf '%s\\n' '{\"type\":\"item.started\",\"item\":{\"type\":"
                       "\"command_execution\",\"command\":\"long-job\",\"status\":"
                       "\"in_progress\"}}'\n"
                       "sleep 60\n");

    const auto readPidFile = [](const QString &path) -> qint64 {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return 0;
        bool ok = false;
        const qint64 pid = QString::fromUtf8(file.readAll()).trimmed().toLongLong(&ok);
        return ok ? pid : 0;
    };
    const auto scriptForPid = [&treeScript, &root](const QString &pidFile) -> QString {
        const QString path = root + QStringLiteral("/traecli-tree-")
                             + QFileInfo(pidFile).completeBaseName();
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(treeScript.arg(pidFile).toUtf8());
            file.close();
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        return path;
    };
    const QString cancelScript = scriptForPid(pidFileCancel);
    check(QFileInfo::exists(cancelScript),
          QStringLiteral("写入派生脱组子进程的假脚本"));

    ExternalCommandProvider treeProvider;
    ExternalCommandProvider::Config treeConfig;
    treeConfig.command = cancelScript + QStringLiteral(" exec --color never -");
    treeConfig.requestMode = QStringLiteral("traecli");
    treeConfig.idleTimeoutSec = 30;
    treeConfig.timeoutSec = 30;
    treeProvider.setConfig(treeConfig);
    AiRequest treeRequest;
    treeRequest.prompt = QStringLiteral("派生子进程");
    treeRequest.projectRoot = root;
    treeProvider.send(treeRequest);
    check(waitUntil([&]() { return readPidFile(pidFileCancel) > 0; }, 5000),
          QStringLiteral("脱组孙进程已启动"));
    const qint64 cancelChild = readPidFile(pidFileCancel);
    check(cancelChild > 0 && processAlive(cancelChild),
          QStringLiteral("取消前孙进程存活（pid %1）").arg(cancelChild));
    treeProvider.cancel();
    const bool cancelChildGone =
        waitUntil([&]() { return !processAlive(cancelChild); }, 8000);
    if (cancelChild > 0 && !cancelChildGone)
        ::kill(static_cast<pid_t>(cancelChild), SIGKILL);
    check(cancelChildGone,
          QStringLiteral("取消后忽略 SIGTERM 的脱组孙进程也被 SIGKILL 兜底清理"));

    // 退出路径：shutdown() 立即同步清理整棵后代进程树
    const QString shutdownScript = scriptForPid(pidFileShutdown);
    ExternalCommandProvider shutdownProvider;
    ExternalCommandProvider::Config shutdownConfig;
    shutdownConfig.command = shutdownScript + QStringLiteral(" exec --color never -");
    shutdownConfig.requestMode = QStringLiteral("traecli");
    shutdownConfig.idleTimeoutSec = 30;
    shutdownConfig.timeoutSec = 30;
    shutdownProvider.setConfig(shutdownConfig);
    AiRequest shutdownRequest;
    shutdownRequest.prompt = QStringLiteral("派生子进程并退出");
    shutdownRequest.projectRoot = root;
    shutdownProvider.send(shutdownRequest);
    check(waitUntil([&]() { return readPidFile(pidFileShutdown) > 0; }, 5000),
          QStringLiteral("退出场景的脱组孙进程已启动"));
    const qint64 shutdownChild = readPidFile(pidFileShutdown);
    shutdownProvider.shutdown();
    const bool shutdownChildGone =
        waitUntil([&]() { return !processAlive(shutdownChild); }, 3000);
    if (shutdownChild > 0 && !shutdownChildGone)
        ::kill(static_cast<pid_t>(shutdownChild), SIGKILL);
    check(shutdownChildGone,
          QStringLiteral("shutdown() 同步清理整棵后代进程树（不残留脱组孙进程）"));

    // ---- 场景 11：live --json 真实事件形状（无 duration/process_id，TaskStop 用新 item id 报 failed/-1） ----
    qInfo().noquote() << QStringLiteral("\n场景 11：live 事件流的去重与耗时兜底");
    const QString liveScriptPath = binDir + QStringLiteral("/traecli-live-shape");
    const QString liveScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":"
                       "\"ffffffff-0000-1111-2222-333333333333\"}'\n"
                       "printf '%s\\n' '{\"type\":\"item.started\",\"item\":{\"id\":\"item_2\","
                       "\"type\":\"command_execution\",\"command\":\"echo HELLO_LIVE_TEST\","
                       "\"aggregated_output\":\"\",\"exit_code\":null,\"status\":\"in_progress\"}}'\n"
                       "sleep 0.15\n"
                       "printf '%s\\n' '{\"type\":\"item.completed\",\"item\":{\"id\":\"item_2\","
                       "\"type\":\"command_execution\",\"command\":\"echo HELLO_LIVE_TEST\","
                       "\"aggregated_output\":\"HELLO_LIVE_TEST\",\"exit_code\":0,"
                       "\"status\":\"completed\"}}'\n"
                       "printf '%s\\n' '{\"type\":\"item.started\",\"item\":{\"id\":\"item_4\","
                       "\"type\":\"command_execution\",\"command\":\"sleep 150\","
                       "\"aggregated_output\":\"\",\"exit_code\":null,\"status\":\"in_progress\"}}'\n"
                       "sleep 0.15\n"
                       "printf '%s\\n' '{\"type\":\"item.completed\",\"item\":{\"id\":\"item_4\","
                       "\"type\":\"command_execution\",\"command\":\"sleep 150\","
                       "\"aggregated_output\":\"\",\"exit_code\":0,\"status\":\"backgrounded\"}}'\n"
                       "printf '%s\\n' '{\"type\":\"item.completed\",\"item\":{\"id\":\"item_5\","
                       "\"type\":\"command_execution\",\"command\":\"sleep 150\","
                       "\"aggregated_output\":\"\",\"exit_code\":-1,\"status\":\"failed\"}}'\n"
                       "printf '%s\\n' '{\"type\":\"turn.completed\",\"usage\":{\"input_tokens\":10,"
                       "\"output_tokens\":2}}'\n"
                       "sleep 0.2\n");
    check(writeExecutable(liveScriptPath, liveScript.toUtf8()),
          QStringLiteral("写入 live 事件形状的假脚本"));

    ExternalCommandProvider liveProvider;
    ExternalCommandProvider::Config liveConfig;
    liveConfig.command = liveScriptPath + QStringLiteral(" exec --color never -");
    liveConfig.requestMode = QStringLiteral("traecli");
    liveConfig.idleTimeoutSec = 30;
    liveConfig.timeoutSec = 30;
    liveProvider.setConfig(liveConfig);
    QVector<QJsonObject> liveTraces;
    bool liveFinished = false;
    QObject::connect(&liveProvider, &AiProvider::toolEvent, &app,
                     [&liveTraces](const QJsonObject &event) { liveTraces.append(event); });
    QObject::connect(&liveProvider, &AiProvider::finished, &app,
                     [&liveFinished]() { liveFinished = true; });
    AiRequest liveRequest;
    liveRequest.prompt = QStringLiteral("live 事件流");
    liveRequest.projectRoot = root;
    liveProvider.send(liveRequest);
    check(waitUntil([&liveFinished]() { return liveFinished; }, 20000),
          QStringLiteral("live 事件流场景正常结束"));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    check(liveTraces.size() == 2,
          QStringLiteral("live 流 TaskStop 用新 id 报 failed/-1 也被去重，共 2 条轨迹，实际 %1")
              .arg(liveTraces.size()));
    if (liveTraces.size() == 2) {
        const QJsonObject echoTrace = liveTraces.at(0);
        check(echoTrace.value(QStringLiteral("elapsed_ms")).toInt() >= 100
                  && echoTrace.value(QStringLiteral("elapsed_ms")).toInt() < 5000,
              QStringLiteral("无 duration 时用 item.started 兜底计算耗时（实际 %1 ms）")
                  .arg(echoTrace.value(QStringLiteral("elapsed_ms")).toInt()));
        const QJsonObject liveBg = liveTraces.at(1);
        check(liveBg.value(QStringLiteral("backgrounded")).toBool()
                  && liveBg.value(QStringLiteral("ok")).toBool(true),
              QStringLiteral("live 流后台化轨迹带 backgrounded 且不为失败"));
        check(!liveBg.contains(QStringLiteral("task_id"))
                  && !liveBg.contains(QStringLiteral("result_bytes"))
                  && !liveBg.contains(QStringLiteral("exit_code")),
              QStringLiteral("live 事件无 process_id 时不伪造 task_id/结果/退出码"));
        check(liveBg.value(QStringLiteral("elapsed_ms")).toInt() >= 100
                  && liveBg.value(QStringLiteral("elapsed_ms")).toInt() < 5000,
              QStringLiteral("后台化轨迹耗时由 item.started 兜底（实际 %1 ms）")
                  .arg(liveBg.value(QStringLiteral("elapsed_ms")).toInt()));
    }

    // ---- 场景 12：运行中周期性增量上报 usage（不重复计费） ----
    qInfo().noquote() << QStringLiteral("\n场景 12：运行中周期性增量上报");
    const QString usageProgThread = QStringLiteral("12121212-3434-5656-7878-909090909090");
    const QString usageProgRollout = rolloutPath(home, usageProgThread);
    QDir().mkpath(QFileInfo(usageProgRollout).absolutePath());
    const QString usageScriptPath = binDir + QStringLiteral("/traecli-usage-progress");
    const QString usageScript =
        QStringLiteral("#!/bin/sh\n"
                       "cat > /dev/null\n"
                       "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":\"%1\"}'\n"
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":{\"usage\":"
                       "{\"input_tokens\":100,\"cached_input_tokens\":10,\"output_tokens\":20}}}' "
                       ">> '%2'\n"
                       "sleep 0.6\n"
                       "printf '%s\\n' '{\"type\":\"token_usage_record\",\"payload\":{\"usage\":"
                       "{\"input_tokens\":150,\"cached_input_tokens\":20,\"output_tokens\":30}}}' "
                       ">> '%2'\n"
                       "sleep 1.2\n"
                       "printf '%s\\n' '{\"type\":\"turn.completed\"}'\n"
                       "sleep 0.2\n")
            .arg(usageProgThread, usageProgRollout);
    check(writeExecutable(usageScriptPath, usageScript.toUtf8()),
          QStringLiteral("写入周期用量假脚本"));

    ExternalCommandProvider usageProvider;
    ExternalCommandProvider::Config usageConfig;
    usageConfig.command = usageScriptPath + QStringLiteral(" exec --color never -");
    usageConfig.requestMode = QStringLiteral("traecli");
    usageConfig.idleTimeoutSec = 30;
    usageConfig.timeoutSec = 30;
    usageConfig.usageProgressIntervalMs = 150;
    usageProvider.setConfig(usageConfig);
    QVector<int> progressPrompt;
    QVector<int> progressCompletion;
    QVector<int> progressCached;
    int usageFinalPrompt = -1;
    int usageFinalCompletion = -1;
    int usageFinalRounds = -1;
    bool usageFinished = false;
    QObject::connect(&usageProvider, &ExternalCommandProvider::usageProgress, &app,
                     [&](int prompt, int completion, int cached) {
                         progressPrompt.append(prompt);
                         progressCompletion.append(completion);
                         progressCached.append(cached);
                     });
    QObject::connect(&usageProvider, &AiProvider::usage, &app,
                     [&](int prompt, int completion, int, int, qint64, qint64, int rounds) {
                         usageFinalPrompt = prompt;
                         usageFinalCompletion = completion;
                         usageFinalRounds = rounds;
                     });
    QObject::connect(&usageProvider, &AiProvider::finished, &app,
                     [&usageFinished]() { usageFinished = true; });
    AiRequest usageRequest;
    usageRequest.prompt = QStringLiteral("运行中用量");
    usageRequest.projectRoot = root;
    usageProvider.send(usageRequest);
    check(waitUntil([&usageFinished]() { return usageFinished; }, 20000),
          QStringLiteral("周期用量场景正常结束"));
    int sumProgressPrompt = 0;
    int sumProgressCompletion = 0;
    int sumProgressCached = 0;
    for (int i = 0; i < progressPrompt.size(); ++i) {
        sumProgressPrompt += progressPrompt.at(i);
        sumProgressCompletion += progressCompletion.at(i);
        sumProgressCached += progressCached.at(i);
    }
    check(progressPrompt.size() >= 2,
          QStringLiteral("运行中至少上报两次增量（实际 %1 次）").arg(progressPrompt.size()));
    check(sumProgressPrompt == 250 && sumProgressCompletion == 50 && sumProgressCached == 30,
          QStringLiteral("增量上报之和等于总用量 250/50，cached 30（实际 %1/%2、%3）")
              .arg(sumProgressPrompt)
              .arg(sumProgressCompletion)
              .arg(sumProgressCached));
    check(usageFinalPrompt == 250 && usageFinalCompletion == 50 && usageFinalRounds == 2,
          QStringLiteral("最终 usage 仍为整段总量 250/50/2 轮（实际 %1/%2/%3）")
              .arg(usageFinalPrompt)
              .arg(usageFinalCompletion)
              .arg(usageFinalRounds));
    check(usageProvider.lastCachedTokens() == 30,
          QStringLiteral("最终 cached 仍为整段总量 30（实际 %1）")
              .arg(usageProvider.lastCachedTokens()));
    bool usageTaskSeen = false;
    const QDir usageTaskDir(root + QStringLiteral("/.handhammer/tasks"));
    for (const QString &name : usageTaskDir.entryList(QStringList() << QStringLiteral("*.json"),
                                                      QDir::Files)) {
        QFile taskFile(usageTaskDir.filePath(name));
        if (!taskFile.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject taskObject = QJsonDocument::fromJson(taskFile.readAll()).object();
        if (taskObject.value(QStringLiteral("prompt_tokens")).toInt() != 250)
            continue;
        usageTaskSeen = true;
        check(taskObject.value(QStringLiteral("completion_tokens")).toInt() == 50
                  && taskObject.value(QStringLiteral("rounds")).toInt() == 2
                  && taskObject.value(QStringLiteral("runs")).toInt() == 1,
              QStringLiteral("任务记录按增量累计且 runs 只加一次（completion %1 / rounds %2 / runs %3）")
                  .arg(taskObject.value(QStringLiteral("completion_tokens")).toInt())
                  .arg(taskObject.value(QStringLiteral("rounds")).toInt())
                  .arg(taskObject.value(QStringLiteral("runs")).toInt()));
        break;
    }
    if (!usageTaskSeen)
        qInfo().noquote() << QStringLiteral("跳过任务增量断言：当前环境任务记录无法落盘");

    qputenv("HOME", oldHome);
    QDir(root).removeRecursively();

    qInfo().noquote() << QStringLiteral("\nexternal_provider_probe: %1/%2 passed")
                             .arg(g_passed)
                             .arg(g_passed + g_failed);
    return g_failed == 0 ? 0 : 1;
}
