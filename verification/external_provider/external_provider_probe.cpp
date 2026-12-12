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
#include <QJsonObject>
#include <QThread>
#include <QVector>

#include <functional>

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
                       // 同一 turn 的两条累计快照：取最后一条，不能相加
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
    check(lastPrompt == 30 && lastCompletion == 8,
          QStringLiteral("只统计本轮新增且取累计快照（30/8），不重复累加历史（1000/100），实际 %1/%2")
              .arg(lastPrompt)
              .arg(lastCompletion));
    check(resumed.lastCachedTokens() == 20,
          QStringLiteral("解析 rollout 的 cachedInputTokens（20），实际 %1")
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

    qputenv("HOME", oldHome);
    QDir(root).removeRecursively();

    qInfo().noquote() << QStringLiteral("\nexternal_provider_probe: %1/%2 passed")
                             .arg(g_passed)
                             .arg(g_passed + g_failed);
    return g_failed == 0 ? 0 : 1;
}
