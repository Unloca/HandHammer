// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// T9 任务级 eval 驱动。
//
// 每条任务 = 一个可复现的缺陷 + 一个 CTest 判定。驱动流程：
//   1. 把 fixture 工程复制到临时目录，按任务 JSON 的 seed 改坏一处代码；
//   2. 用真实 OpenAiCompatProvider（工具 / 暂存 / 提交链路全走产品代码）修这个缺陷；
//   3. oracle 执行 `cmake --build` + `ctest -R <task>`，据此判定通过与否；
//   4. 汇总通过率、轮数、token、活跃时长，输出 JSON 报告。
//
// 运行模式：
//   eval_runner run [--tasks DIR] [--out FILE] [--filter TEXT] [--limit N]
//                   [--base-url URL] [--model NAME] [--strict]
//                   [--via-cli] [--cli PATH]
//                   [--prompt-price USD] [--completion-price USD]
//     价格单位为「每百万 token」，缺省 0（只统计 token，不计价）。
//     凭据从环境变量读取：HANDHAMMER_EVAL_API_KEY；
//     未显式给出 base-url / model 时读取
//     HANDHAMMER_EVAL_BASE_URL / HANDHAMMER_EVAL_MODEL。
//     --via-cli 改为驱动真实的 `handhammer --agent --json` 无头入口，
//     而不是进程内直接 new OpenAiCompatProvider；--cli 可覆盖可执行文件路径
//     （默认取构建时注入的 HANDHAMMER_EVAL_CLI_PATH 或环境变量
//     HANDHAMMER_EVAL_CLI）。
//   eval_runner selftest <port> [--via-cli]
//     启动自检：用本地 mock 服务跑通「修缺陷 → 构建 → CTest」整条链路，
//     不访问真实模型。供 ctest 回归使用；--via-cli 时走无头入口。
//
// 直连模式的无人值守审批：命令与提交确认全部自动放行，仅在临时 fixture 工程内生效；
// 这是 eval 基线的一次性策略，不属于产品行为。--via-cli 模式改用产品自身的
// --yes 审批策略，从而回归 T4 的退出码、审批与 --json 报告语义。

#include "AiProvider.h"
#include "CommandAllowList.h"
#include "EditProposal.h"
#include "OpenAiCompatProvider.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {

constexpr int kDefaultWallTimeoutSec = 2400;

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

QString cmakeCommand()
{
#ifdef HANDHAMMER_CMAKE_COMMAND
    return QStringLiteral(HANDHAMMER_CMAKE_COMMAND);
#else
    return QStringLiteral("cmake");
#endif
}

QString ctestCommand()
{
#ifdef HANDHAMMER_CTEST_COMMAND
    return QStringLiteral(HANDHAMMER_CTEST_COMMAND);
#else
    return QStringLiteral("ctest");
#endif
}

QString evalSourceDir()
{
#ifdef HANDHAMMER_EVAL_SOURCE_DIR
    return QStringLiteral(HANDHAMMER_EVAL_SOURCE_DIR);
#else
    return QString();
#endif
}

QString compiledCliPath()
{
#ifdef HANDHAMMER_EVAL_CLI_PATH
    return QStringLiteral(HANDHAMMER_EVAL_CLI_PATH);
#else
    return QString();
#endif
}

QString resolveCliPath(const QString &explicitPath)
{
    QString path = explicitPath.trimmed();
    if (path.isEmpty())
        path = qEnvironmentVariable("HANDHAMMER_EVAL_CLI").trimmed();
    if (path.isEmpty())
        path = compiledCliPath();
    if (path.isEmpty())
        return path;
    // 子进程以临时 fixture 目录为工作目录，相对路径会解析失败。
    const QString canonical = QFileInfo(path).canonicalFilePath();
    return canonical.isEmpty() ? QFileInfo(path).absoluteFilePath() : canonical;
}

QString tail(const QString &text, int chars = 4000)
{
    if (text.size() <= chars)
        return text;
    return QStringLiteral("…") + text.right(chars);
}

bool readFile(const QString &path, QString *text)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *text = QString::fromUtf8(file.readAll());
    return true;
}

bool writeFile(const QString &path, const QString &text, QString *error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("cannot write %1").arg(path);
        return false;
    }
    const QByteArray bytes = text.toUtf8();
    if (file.write(bytes) != bytes.size()) {
        if (error)
            *error = QStringLiteral("short write to %1").arg(path);
        return false;
    }
    return true;
}

bool copyDirectory(const QString &from, const QString &to, QString *error)
{
    QDir source(from);
    if (!source.exists()) {
        if (error)
            *error = QStringLiteral("fixture not found: %1").arg(from);
        return false;
    }
    QDir().mkpath(to);
    QDirIterator it(from, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString sourcePath = it.next();
        const QString relative = source.relativeFilePath(sourcePath);
        const QString target = QDir(to).filePath(relative);
        const QFileInfo info(sourcePath);
        if (info.isDir()) {
            QDir().mkpath(target);
        } else if (!QFile::copy(sourcePath, target)) {
            if (error)
                *error = QStringLiteral("cannot copy %1").arg(relative);
            return false;
        }
    }
    return true;
}

struct SeedEdit
{
    QString path;
    QString find;
    QString replace;
};

struct SummaryRule
{
    QString name;
    QStringList any;
    QStringList regexAny;
};

struct EvalTask
{
    QString id;
    QString type = QStringLiteral("unlabeled");
    QString difficulty = QStringLiteral("unlabeled");
    QString prompt;
    QString oracleKind = QStringLiteral("ctest"); // ctest | summary
    QString ctestRegex;
    // summary 任务：同时核对最终回答与提交说明的事实关键词、禁止误述以及提交落盘。
    QVector<SummaryRule> summaryRequired;
    QVector<SummaryRule> summaryForbidden;
    QVector<SummaryRule> commitRequired;
    QVector<SummaryRule> commitForbidden;
    QStringList expectFiles;
    bool requireCommit = true;
    QVector<SeedEdit> seed;
    int maxRounds = 0;
    int maxPromptTokens = 0;
    int totalTimeoutMs = 0;
    int wallTimeoutSec = kDefaultWallTimeoutSec;
};

bool loadTaskFile(const QString &path, EvalTask *task, QString *error)
{
    QString text;
    if (!readFile(path, &text)) {
        *error = QStringLiteral("cannot read %1").arg(path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        *error = QStringLiteral("%1: invalid JSON: %2")
                     .arg(path, parseError.errorString());
        return false;
    }
    const QJsonObject object = document.object();
    task->id = object.value(QStringLiteral("id")).toString();
    task->type = object.value(QStringLiteral("type")).toString(task->type);
    task->difficulty = object.value(QStringLiteral("difficulty")).toString(task->difficulty);
    task->prompt = object.value(QStringLiteral("prompt")).toString();
    const QJsonObject oracle = object.value(QStringLiteral("oracle")).toObject();
    task->oracleKind =
        oracle.value(QStringLiteral("kind")).toString(QStringLiteral("ctest"));
    task->ctestRegex = oracle.value(QStringLiteral("ctest_regex")).toString();
    const auto parseRules = [&oracle](const QString &key, QVector<SummaryRule> *rules) {
        for (const QJsonValue &value : oracle.value(key).toArray()) {
            const QJsonObject object = value.toObject();
            SummaryRule rule;
            rule.name = object.value(QStringLiteral("name")).toString(key);
            for (const QJsonValue &word : object.value(QStringLiteral("any")).toArray())
                rule.any.append(word.toString());
            for (const QJsonValue &pattern : object.value(QStringLiteral("regex_any")).toArray())
                rule.regexAny.append(pattern.toString());
            if (!rule.any.isEmpty() || !rule.regexAny.isEmpty())
                rules->append(rule);
        }
    };
    parseRules(QStringLiteral("summary_required"), &task->summaryRequired);
    parseRules(QStringLiteral("summary_forbidden"), &task->summaryForbidden);
    parseRules(QStringLiteral("commit_required"), &task->commitRequired);
    parseRules(QStringLiteral("commit_forbidden"), &task->commitForbidden);
    for (const QJsonValue &file : oracle.value(QStringLiteral("expect_files")).toArray())
        task->expectFiles.append(file.toString());
    task->requireCommit = oracle.value(QStringLiteral("require_commit")).toBool(true);
    if (task->oracleKind != QLatin1String("ctest")
        && task->oracleKind != QLatin1String("summary")) {
        *error = QStringLiteral("%1: unsupported oracle.kind: %2")
                     .arg(path, task->oracleKind);
        return false;
    }
    const bool summaryOracle = task->oracleKind == QLatin1String("summary");
    if (task->id.isEmpty() || task->prompt.isEmpty()
        || (!summaryOracle && task->ctestRegex.isEmpty())
        || (summaryOracle && task->summaryRequired.isEmpty()
            && task->commitRequired.isEmpty() && task->expectFiles.isEmpty())) {
        *error = QStringLiteral("%1: id / prompt / oracle rules are required").arg(path);
        return false;
    }
    for (const QJsonValue &value : object.value(QStringLiteral("seed")).toArray()) {
        const QJsonObject seed = value.toObject();
        SeedEdit edit;
        edit.path = seed.value(QStringLiteral("path")).toString();
        edit.find = seed.value(QStringLiteral("find")).toString();
        edit.replace = seed.value(QStringLiteral("replace")).toString();
        if (edit.path.isEmpty() || edit.find.isEmpty()) {
            *error = QStringLiteral("%1: seed requires path and find").arg(path);
            return false;
        }
        task->seed.append(edit);
    }
    if (object.contains(QStringLiteral("max_rounds")))
        task->maxRounds = object.value(QStringLiteral("max_rounds")).toInt();
    if (object.contains(QStringLiteral("max_prompt_tokens")))
        task->maxPromptTokens = object.value(QStringLiteral("max_prompt_tokens")).toInt();
    if (object.contains(QStringLiteral("total_timeout_ms")))
        task->totalTimeoutMs = object.value(QStringLiteral("total_timeout_ms")).toInt();
    if (object.contains(QStringLiteral("wall_timeout_sec")))
        task->wallTimeoutSec = object.value(QStringLiteral("wall_timeout_sec")).toInt();
    return true;
}

QVector<EvalTask> loadTasks(const QString &directory, QString *error)
{
    QVector<EvalTask> tasks;
    QDir dir(directory);
    const QFileInfoList files =
        dir.entryInfoList(QStringList() << QStringLiteral("*.json"), QDir::Files, QDir::Name);
    for (const QFileInfo &info : files) {
        EvalTask task;
        QString taskError;
        if (!loadTaskFile(info.absoluteFilePath(), &task, &taskError)) {
            *error = taskError;
            return {};
        }
        tasks.append(task);
    }
    return tasks;
}

bool applySeed(const QString &root, const EvalTask &task, QString *error)
{
    const QString normalizedRoot = QDir::cleanPath(root);
    for (const SeedEdit &seed : task.seed) {
        const QString path = QDir::cleanPath(QDir(root).absoluteFilePath(seed.path));
        if (!path.startsWith(normalizedRoot + QLatin1Char('/'))) {
            *error = QStringLiteral("seed path escapes fixture: %1").arg(seed.path);
            return false;
        }
        QString content;
        if (!readFile(path, &content)) {
            *error = QStringLiteral("seed target missing: %1").arg(seed.path);
            return false;
        }
        if (content.count(seed.find) != 1) {
            *error = QStringLiteral("seed anchor must occur exactly once in %1").arg(seed.path);
            return false;
        }
        content.replace(seed.find, seed.replace);
        if (!writeFile(path, content, error))
            return false;
    }
    return true;
}

struct ProcessRun
{
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    qint64 elapsedMs = 0;
    QString output;
    QString errorOutput;
};

ProcessRun runProcess(const QStringList &argv, const QString &workingDirectory, int timeoutMs)
{
    ProcessRun result;
    if (argv.isEmpty()) {
        result.output = QStringLiteral("empty command");
        return result;
    }
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(argv.first(), argv.mid(1));
    if (!process.waitForStarted(15000)) {
        result.output = QStringLiteral("failed to start %1: %2")
                            .arg(argv.first(), process.errorString());
        return result;
    }
    result.started = true;
    if (!process.waitForFinished(timeoutMs)) {
        result.timedOut = true;
        process.kill();
        process.waitForFinished(5000);
    }
    result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    result.output = QString::fromUtf8(process.readAll());
    return result;
}

bool runGit(const QString &root, const QStringList &args, QString *error, QString *output = nullptr)
{
    QStringList argv;
    argv << QStringLiteral("git") << args;
    const ProcessRun run = runProcess(argv, root, 30000);
    if (run.timedOut || run.exitCode != 0) {
        if (error) {
            *error = QStringLiteral("git %1 failed: %2")
                         .arg(args.join(QLatin1Char(' ')), tail(run.output.simplified(), 600));
        }
        return false;
    }
    if (output)
        *output = run.output.trimmed();
    return true;
}

// 无头入口的 --json 报告只写 stdout，过程日志写 stderr，因此这里必须分开采集，
// 不能复用合并通道的 runProcess。
ProcessRun runProcessSeparated(const QStringList &argv, const QString &workingDirectory,
                               int timeoutMs, const QProcessEnvironment &environment)
{
    ProcessRun result;
    if (argv.isEmpty()) {
        result.output = QStringLiteral("empty command");
        return result;
    }
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    if (!environment.isEmpty())
        process.setProcessEnvironment(environment);
    QElapsedTimer timer;
    timer.start();
    process.start(argv.first(), argv.mid(1));
    if (!process.waitForStarted(15000)) {
        result.elapsedMs = timer.elapsed();
        result.output = QStringLiteral("failed to start %1: %2")
                            .arg(argv.first(), process.errorString());
        return result;
    }
    result.started = true;
    if (!process.waitForFinished(timeoutMs)) {
        result.timedOut = true;
        process.kill();
        process.waitForFinished(5000);
    }
    result.elapsedMs = timer.elapsed();
    result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    result.output = QString::fromUtf8(process.readAllStandardOutput());
    result.errorOutput = QString::fromUtf8(process.readAllStandardError());
    return result;
}

bool applyEdits(const QString &root, const QVector<EditProposal> &edits, QString *error,
                int *applied = nullptr)
{
    const QString normalizedRoot = QDir::cleanPath(QFileInfo(root).canonicalFilePath());
    int count = 0;
    for (const EditProposal &edit : edits) {
        const QString path =
            QDir::cleanPath(QDir(root).absoluteFilePath(edit.path));
        if (!path.startsWith(normalizedRoot + QLatin1Char('/'))) {
            *error = QStringLiteral("edit path escapes project: %1").arg(edit.path);
            return false;
        }
        if (edit.deleted) {
            QFile::remove(path);
        } else if (!writeFile(path, edit.content, error)) {
            return false;
        }
        ++count;
    }
    if (applied)
        *applied = count;
    return true;
}

struct ProviderRun
{
    bool finished = false;
    bool timedOut = false;
    QString error;
    QString text;
    int promptTokens = 0;
    int completionTokens = 0;
    int totalTokens = 0;
    int toolCalls = 0;
    qint64 activeMs = 0;
    qint64 wallMs = 0;
    int rounds = 0;
    qint64 cachedTokens = 0;
    qint64 refetchBytes = 0;
    int refetchRounds = 0;
    int compactions = 0;
    // C4-1：apply_patch 暂存后的语法校验指标。
    int patchVerifyCalls = 0;
    int patchVerifyFailures = 0;
    int patchVerifyFixes = 0;
};

double cacheHitPct(qint64 cachedTokens, qint64 promptTokens)
{
    return promptTokens > 0 ? 100.0 * double(cachedTokens) / double(promptTokens) : 0.0;
}

// 线性插值分位数；空集合返回 0。
double percentile(QVector<double> values, double p)
{
    if (values.isEmpty())
        return 0.0;
    std::sort(values.begin(), values.end());
    if (values.size() == 1)
        return values.first();
    const double rank = (p / 100.0) * double(values.size() - 1);
    const int lo = int(std::floor(rank));
    const int hi = int(std::ceil(rank));
    const double fraction = rank - double(lo);
    return values.at(lo) * (1.0 - fraction) + values.at(hi) * fraction;
}

// eval 夹具是隔离目录，一次任务只产生一个 run 快照；取最新文件即可。
void loadRunCosts(const QString &root, ProviderRun *run)
{
    if (!run)
        return;
    const QDir dir(QDir(root).filePath(QStringLiteral(".handhammer/runs")));
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    if (files.isEmpty())
        return;
    QFile file(files.first().filePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject record = QJsonDocument::fromJson(file.readAll()).object();
    run->cachedTokens = qint64(record.value(QStringLiteral("cached_tokens")).toDouble());
    run->refetchBytes = qint64(record.value(QStringLiteral("refetch_bytes")).toDouble());
    run->refetchRounds = record.value(QStringLiteral("refetch_rounds")).toInt();
    run->compactions = record.value(QStringLiteral("compactions")).toArray().size();
    run->patchVerifyCalls = record.value(QStringLiteral("patch_verify_calls")).toInt();
    run->patchVerifyFailures = record.value(QStringLiteral("patch_verify_failures")).toInt();
    run->patchVerifyFixes = record.value(QStringLiteral("patch_verify_fixes")).toInt();
}

ProviderRun runProvider(const QString &root, const EvalTask &task, const QString &baseUrl,
                        const QString &apiKey, const QString &model, int contextTokens,
                        bool patchVerify)
{
    ProviderRun result;

    // 自动放行的命令仍受产品白名单与工程根约束：临时 fixture 之外的路径会被拒绝。
    CommandAllowList allowList;
    allowList.setProjectRoot(root);

    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl;
    config.apiKey = apiKey;
    config.model = model;
    config.stream = true;
    config.enableTools = true;
    config.allowEdits = true;
    config.patchVerify = patchVerify;
    config.allowCommands = true;
    config.maxRetries = 2;
    config.timeoutSec = 120;
    config.contextTokens = contextTokens;
    config.maxToolRounds = task.maxRounds > 0 ? task.maxRounds : 128;
    if (task.maxPromptTokens > 0)
        config.maxPromptTokens = task.maxPromptTokens;
    provider.setConfig(config);
    provider.setCommandAllowList(&allowList);
    if (task.totalTimeoutMs > 0)
        provider.setTotalTimeoutForTesting(task.totalTimeoutMs);

    QEventLoop loop;
    QObject::connect(&provider, &AiProvider::chunk, &loop, [&result](const QString &text) {
        if (result.text.size() < 200000)
            result.text += text;
    });
    QObject::connect(&provider, &AiProvider::usage, &loop,
                     [&result](int promptTokens, int completionTokens, int totalTokens,
                               int toolCalls, qint64 activeMs, qint64 wallMs, int rounds) {
                         result.promptTokens = promptTokens;
                         result.completionTokens = completionTokens;
                         result.totalTokens = totalTokens;
                         result.toolCalls = toolCalls;
                         result.activeMs = activeMs;
                         result.wallMs = wallMs;
                         result.rounds = rounds;
                     });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&result, &loop]() {
        result.finished = true;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop,
                     [&result, &loop](const QString &message) {
                         result.error = message;
                         loop.quit();
                     });
    QObject::connect(&provider, &AiProvider::editsProposed, &loop,
                     [&root, &result](const QVector<EditProposal> &edits) {
                         QString error;
                         if (!applyEdits(root, edits, &error))
                             result.error = error;
                     });
    QObject::connect(
        &provider, &OpenAiCompatProvider::commitApprovalRequested, &loop,
        [&provider, &root](const QVector<EditProposal> &edits, const QString &,
                           const QString &) {
            QString error;
            int applied = 0;
            const bool ok = applyEdits(root, edits, &error, &applied);
            provider.resolveCommit(ok, error, 0, 0);
        },
        Qt::QueuedConnection);
    QObject::connect(
        &provider, &OpenAiCompatProvider::commandApprovalRequested, &loop,
        [&provider](const QString &command, const QString &, const QString &, int,
                    const QString &, const QString &) {
            out() << "  [eval] auto-approve command: " << command << "\n";
            out().flush();
            provider.resolveCommand(true);
        },
        Qt::QueuedConnection);
    // 预算追加需要人决定；基线统一按「收尾」处理，保持每次回答的预算一致。
    QObject::connect(
        &provider, &OpenAiCompatProvider::budgetApprovalRequested, &loop,
        [&provider](const QString &, int, qint64, int, int) { provider.resolveBudget(false); },
        Qt::QueuedConnection);
    QObject::connect(&provider, &OpenAiCompatProvider::tlsTrustRequired, &loop,
                     [&provider](const QString &host, const QSslCertificate &) {
                         out() << "  [eval] trusting first TLS connection to " << host << "\n";
                         out().flush();
                         provider.resolveTlsTrust(true);
                     });
    QObject::connect(
        &provider, &OpenAiCompatProvider::tlsPinMismatch, &loop,
        [&provider, &result](const QString &host, const QStringList &, const QString &actualPin,
                             const QSslCertificate &) {
            result.error =
                QStringLiteral("TLS pin mismatch for %1 (actual %2)").arg(host, actualPin);
            provider.cancel();
        });

    QTimer wall;
    wall.setSingleShot(true);
    QObject::connect(&wall, &QTimer::timeout, &loop, [&result, &loop]() {
        result.timedOut = true;
        loop.quit();
    });
    wall.start(qMax(1, task.wallTimeoutSec) * 1000);

    AiRequest request;
    request.projectRoot = root;
    request.prompt = task.prompt;
    provider.send(request);
    loop.exec();
    wall.stop();
    if (!result.finished) {
        if (result.error.isEmpty() && !result.timedOut)
            result.timedOut = true;
        provider.cancel();
    }
    return result;
}

// 走产品无头入口：与用户脚本完全相同的一条链路（参数解析、审批策略、退出码、--json 报告），
// 从而让 eval 顺带回归 T4，而不是只测进程内的 Provider。
ProviderRun runViaCli(const QString &root, const EvalTask &task, const QString &baseUrl,
                      const QString &apiKey, const QString &model, const QString &cliPath,
                      int contextTokens)
{
    ProviderRun result;
    const QFileInfo cliInfo(cliPath);
    if (cliPath.isEmpty() || !cliInfo.exists() || !cliInfo.isExecutable()) {
        result.error = QStringLiteral("handhammer 无头入口不可用：%1").arg(cliPath);
        return result;
    }

    QStringList argv{cliPath,
                     QStringLiteral("--agent"),
                     QStringLiteral("--project"),
                     root,
                     QStringLiteral("--prompt"),
                     task.prompt,
                     QStringLiteral("--base-url"),
                     baseUrl,
                     QStringLiteral("--api-key"),
                     apiKey,
                     QStringLiteral("--model"),
                     model,
                     QStringLiteral("--yes"),
                     QStringLiteral("--json"),
                     QStringLiteral("--context-tokens"),
                     QString::number(contextTokens),
                     QStringLiteral("--max-rounds"),
                     QString::number(task.maxRounds > 0 ? task.maxRounds : 128)};
    // 直连模式的默认单次输入预算是 400k；显式下发以保证经无头入口时参数一致。
    const int promptBudget = task.maxPromptTokens > 0 ? task.maxPromptTokens : 400000;
    argv << QStringLiteral("--max-prompt-tokens") << QString::number(promptBudget);
    if (task.totalTimeoutMs > 0) {
        const int minutes = (task.totalTimeoutMs + 59999) / 60000;
        argv << QStringLiteral("--max-active-minutes") << QString::number(qMax(1, minutes));
    }

    // 隔离 GUI 配置：否则用户本机保存的模型档案会改变超时、上下文等参数，
    // 与直连模式的固定配置产生漂移。
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"),
                       QDir(root).filePath(QStringLiteral(".handhammer-eval/cfg")));

    const ProcessRun run =
        runProcessSeparated(argv, root, qMax(1, task.wallTimeoutSec) * 1000, environment);
    result.timedOut = run.timedOut;
    result.wallMs = run.elapsedMs;

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(run.output.trimmed().toUtf8(), &parseError);
    if (!document.isObject()) {
        result.error = QStringLiteral("无头入口未输出 JSON（退出码 %1）：%2")
                           .arg(run.exitCode)
                           .arg(tail(run.errorOutput + run.output, 2000).simplified());
        return result;
    }

    const QJsonObject report = document.object();
    result.text = report.value(QStringLiteral("text")).toString();
    result.promptTokens = report.value(QStringLiteral("prompt_tokens")).toInt();
    result.completionTokens = report.value(QStringLiteral("completion_tokens")).toInt();
    result.totalTokens = report.value(QStringLiteral("total_tokens")).toInt();
    result.toolCalls = report.value(QStringLiteral("tool_calls")).toInt();
    result.activeMs = qint64(report.value(QStringLiteral("active_ms")).toDouble());
    result.rounds = report.value(QStringLiteral("rounds")).toInt();
    const QString status = report.value(QStringLiteral("status")).toString();
    const QString reportError = report.value(QStringLiteral("error")).toString();

    result.finished = status == QLatin1String("finished") && run.exitCode == 0;
    if (!result.finished) {
        if (!reportError.isEmpty())
            result.error = reportError;
        else if (run.timedOut)
            result.error = QStringLiteral("无头入口超时（%1s）").arg(task.wallTimeoutSec);
        else if (run.exitCode == 2)
            result.error = QStringLiteral("无头入口挂起：%1").arg(status);
        else if (run.exitCode == 3)
            result.error = QStringLiteral("无头入口审批被拒：%1").arg(status);
        else if (!status.isEmpty())
            result.error = QStringLiteral("无头入口状态 %1（退出码 %2）").arg(status).arg(run.exitCode);
        else
            result.error = QStringLiteral("无头入口退出码 %1").arg(run.exitCode);
    }
    return result;
}

struct SummaryCheck
{
    QString name;
    bool ok = false;
    QString detail;
};

struct OracleResult
{
    bool ok = false;
    bool buildOk = false;
    bool testOk = false;
    bool summaryOk = false;
    bool commitOk = false;
    QString commitMessage;
    QVector<SummaryCheck> checks;
    QString output;
};

bool configureFixture(const QString &root, QString *error)
{
    const QString buildDir = QDir(root).filePath(QStringLiteral("build"));
    const ProcessRun configure = runProcess(
        {cmakeCommand(), QStringLiteral("-S"), root, QStringLiteral("-B"), buildDir,
         QStringLiteral("-DCMAKE_BUILD_TYPE=Release")},
        root, 180000);
    if (configure.timedOut || configure.exitCode != 0) {
        *error = QStringLiteral("cmake configure failed:\n%1").arg(tail(configure.output));
        return false;
    }
    return true;
}

OracleResult runCtestOracle(const QString &root, const EvalTask &task)
{
    OracleResult result;
    const QString buildDir = QDir(root).filePath(QStringLiteral("build"));

    const ProcessRun build = runProcess(
        {cmakeCommand(), QStringLiteral("--build"), buildDir, QStringLiteral("--parallel")}, root,
        600000);
    result.buildOk = !build.timedOut && build.exitCode == 0;
    if (!result.buildOk) {
        result.output = QStringLiteral("build failed:\n%1").arg(tail(build.output));
        return result;
    }

    const ProcessRun test = runProcess(
        {ctestCommand(), QStringLiteral("--test-dir"), buildDir, QStringLiteral("-R"),
         task.ctestRegex, QStringLiteral("--output-on-failure")},
        root, 300000);
    result.testOk = !test.timedOut && test.exitCode == 0;
    result.output = tail(test.output);
    result.ok = result.buildOk && result.testOk;
    return result;
}

// summary 任务的 oracle：核对最终回答与提交说明是否基于当前 diff、是否误述，以及提交是否落盘。
OracleResult runSummaryOracle(const QString &root, const EvalTask &task, const QString &runText,
                              const QString &baselineHead)
{
    OracleResult result;
    const auto addCheck = [&result](const QString &name, bool ok, const QString &detail) {
        result.checks.append(SummaryCheck{name, ok, detail});
        if (!ok) {
            if (!result.output.isEmpty())
                result.output += QLatin1Char('\n');
            result.output += name + (detail.isEmpty() ? QString() : QStringLiteral(": ") + detail);
        }
    };
    const auto ruleMatches = [](const SummaryRule &rule, const QString &text) {
        for (const QString &literal : rule.any) {
            if (text.contains(literal, Qt::CaseInsensitive))
                return true;
        }
        for (const QString &pattern : rule.regexAny) {
            const QRegularExpression re(pattern, QRegularExpression::CaseInsensitiveOption);
            if (re.isValid() && re.match(text).hasMatch())
                return true;
        }
        return false;
    };

    QString head;
    QString error;
    const bool haveHead = runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("HEAD")},
                                 &error, &head);
    const bool newCommit = haveHead && !baselineHead.isEmpty() && head != baselineHead;
    QStringList commitFiles;
    if (newCommit) {
        QString message;
        if (runGit(root, {QStringLiteral("log"), QStringLiteral("-1"),
                          QStringLiteral("--pretty=%B")}, &error, &message)) {
            result.commitMessage = message.trimmed();
        }
        QString files;
        if (runGit(root, {QStringLiteral("diff"), QStringLiteral("--name-only"),
                          QStringLiteral("HEAD~1"), QStringLiteral("HEAD")}, &error, &files)) {
            for (const QString &line : files.split(QLatin1Char('\n'))) {
                const QString file = line.trimmed();
                if (!file.isEmpty())
                    commitFiles.append(file);
            }
        }
    }

    bool commitOk = true;
    if (task.requireCommit) {
        addCheck(QStringLiteral("commit_created"), newCommit,
                 newCommit ? head.left(12)
                           : QStringLiteral("HEAD did not advance from baseline"));
        commitOk = commitOk && newCommit;
        for (const QString &expected : task.expectFiles) {
            const bool present = commitFiles.contains(expected);
            addCheck(QStringLiteral("commit_file:%1").arg(expected), present,
                     present ? QString() : QStringLiteral("not in HEAD~1..HEAD"));
            commitOk = commitOk && present;
        }
        if (newCommit) {
            QString statusText;
            const ProcessRun status = runProcess(
                {QStringLiteral("git"), QStringLiteral("status"), QStringLiteral("--porcelain")},
                root, 30000);
            statusText = status.output.trimmed();
            const bool clean = !status.timedOut && status.exitCode == 0 && statusText.isEmpty();
            addCheck(QStringLiteral("working_tree_clean"), clean,
                     clean ? QString() : tail(statusText.simplified(), 300));
            commitOk = commitOk && clean;
        }
    }
    result.commitOk = commitOk;

    bool summaryOk = true;
    if (runText.trimmed().isEmpty()) {
        addCheck(QStringLiteral("summary_nonempty"), false,
                 QStringLiteral("final answer text is empty"));
        summaryOk = false;
    }
    for (const SummaryRule &rule : task.summaryRequired) {
        const bool ok = ruleMatches(rule, runText);
        addCheck(QStringLiteral("summary_required:%1").arg(rule.name), ok,
                 ok ? QString() : QStringLiteral("no required fact in final answer"));
        summaryOk = summaryOk && ok;
    }
    for (const SummaryRule &rule : task.summaryForbidden) {
        const bool matched = ruleMatches(rule, runText);
        addCheck(QStringLiteral("summary_forbidden:%1").arg(rule.name), !matched,
                 matched ? QStringLiteral("forbidden claim matched final answer") : QString());
        summaryOk = summaryOk && !matched;
    }
    bool commitRulesOk = true;
    for (const SummaryRule &rule : task.commitRequired) {
        const bool ok = newCommit && ruleMatches(rule, result.commitMessage);
        addCheck(QStringLiteral("commit_required:%1").arg(rule.name), ok,
                 ok ? QString() : QStringLiteral("no required fact in commit message"));
        commitRulesOk = commitRulesOk && ok;
    }
    for (const SummaryRule &rule : task.commitForbidden) {
        const bool matched = newCommit && ruleMatches(rule, result.commitMessage);
        addCheck(QStringLiteral("commit_forbidden:%1").arg(rule.name), !matched,
                 matched ? QStringLiteral("forbidden claim matched commit message") : QString());
        commitRulesOk = commitRulesOk && !matched;
    }
    result.summaryOk = summaryOk;
    result.commitOk = result.commitOk && commitRulesOk;
    result.buildOk = false;
    result.testOk = false;
    result.ok = result.summaryOk && result.commitOk;
    return result;
}

OracleResult runOracle(const QString &root, const EvalTask &task, const QString &runText,
                       const QString &baselineHead)
{
    if (task.oracleKind == QLatin1String("summary"))
        return runSummaryOracle(root, task, runText, baselineHead);
    return runCtestOracle(root, task);
}

struct TaskResult
{
    EvalTask task;
    ProviderRun run;
    OracleResult oracle;
    QString setupError;
    qint64 elapsedMs = 0;
    bool viaCli = false;
};

TaskResult executeTask(const EvalTask &task, const QString &fixtureDirectory, const QString &baseUrl,
                       const QString &apiKey, const QString &model, bool viaCli = false,
                       const QString &cliPath = QString(), int contextTokens = 128000,
                       bool patchVerify = true)
{
    TaskResult result;
    result.task = task;
    result.viaCli = viaCli;
    QElapsedTimer timer;
    timer.start();

    QTemporaryDir directory;
    if (!directory.isValid()) {
        result.setupError = QStringLiteral("cannot create temporary directory");
        return result;
    }
    const QString root = QFileInfo(directory.path()).canonicalFilePath();

    QString error;
    if (!copyDirectory(fixtureDirectory, root, &error)) {
        result.setupError = error;
        result.elapsedMs = timer.elapsed();
        return result;
    }
    QString baselineHead;
    if (task.oracleKind == QLatin1String("summary")) {
        // 先提交基线，再把 seed 改动留在工作区，让任务对应“检查未提交改动并提交”。
        if (!writeFile(QDir(root).filePath(QStringLiteral(".gitignore")),
                       QStringLiteral("build/\n.handhammer/\nhandhammer.fts.db*\n"), &error)
            || !runGit(root, {QStringLiteral("init"), QStringLiteral("-q")}, &error)
            || !runGit(root, {QStringLiteral("config"), QStringLiteral("user.email"),
                              QStringLiteral("eval@example.com")}, &error)
            || !runGit(root, {QStringLiteral("config"), QStringLiteral("user.name"),
                              QStringLiteral("Eval Runner")}, &error)
            || !runGit(root, {QStringLiteral("add"), QStringLiteral("-A")}, &error)
            || !runGit(root, {QStringLiteral("commit"), QStringLiteral("-q"),
                              QStringLiteral("-m"), QStringLiteral("baseline fixture")}, &error)
            || !runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("HEAD")}, &error,
                       &baselineHead)) {
            result.setupError = error;
            result.elapsedMs = timer.elapsed();
            return result;
        }
    }
    if (!applySeed(root, task, &error) || !configureFixture(root, &error)) {
        result.setupError = error;
        result.elapsedMs = timer.elapsed();
        return result;
    }

    result.run = viaCli ? runViaCli(root, task, baseUrl, apiKey, model, cliPath, contextTokens)
                        : runProvider(root, task, baseUrl, apiKey, model, contextTokens,
                                      patchVerify);
    loadRunCosts(root, &result.run);
    result.oracle = runOracle(root, task, result.run.text, baselineHead);
    result.elapsedMs = timer.elapsed();
    return result;
}

QString resolveFixture(const QString &tasksDirectory)
{
    return QDir(tasksDirectory).absoluteFilePath(QStringLiteral("../fixtures/lab"));
}

void printTaskLine(const TaskResult &result)
{
    const bool passed = result.setupError.isEmpty() && result.run.finished
        && result.run.error.isEmpty() && result.oracle.ok;
    out() << (passed ? "PASS " : "FAIL ") << result.task.id.toUtf8().constData()
          << " [" << result.task.type.toUtf8().constData() << "/"
          << result.task.difficulty.toUtf8().constData() << "]"
          << " mode=" << (result.viaCli ? "cli" : "direct")
          << " rounds=" << result.run.rounds << " tokens=" << result.run.promptTokens << "/"
          << result.run.completionTokens
          << " cache="
          << QString::number(cacheHitPct(result.run.cachedTokens, result.run.promptTokens), 'f', 1)
          << "%"
          << " active=" << (result.run.activeMs / 1000.0)
          << "s oracle=" << (result.oracle.ok ? "ok" : "failed");
    if (result.run.patchVerifyCalls > 0)
        out() << " verify=" << result.run.patchVerifyCalls << "/"
              << result.run.patchVerifyFailures << "/" << result.run.patchVerifyFixes;
    out() << "\n";
    if (!result.setupError.isEmpty())
        out() << "     setup: " << result.setupError.simplified() << "\n";
    if (!result.run.error.isEmpty())
        out() << "     model: " << result.run.error.simplified() << "\n";
    if (result.run.timedOut)
        out() << "     wall timeout after " << result.task.wallTimeoutSec << "s\n";
    if (!result.oracle.ok && !result.oracle.output.isEmpty())
        out() << "     oracle: " << tail(result.oracle.output.simplified(), 800) << "\n";
    out().flush();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("eval_runner"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

    QStringList arguments = app.arguments();
    const QString mode = arguments.size() > 1 ? arguments.at(1) : QString();

    if (mode == QLatin1String("selftest")) {
        const int port = arguments.size() > 2 ? arguments.at(2).toInt() : 0;
        if (port <= 0) {
            out() << "usage: eval_runner selftest <port> [--via-cli]\n";
            return 2;
        }
        const bool viaCli = arguments.contains(QStringLiteral("--via-cli"));
        const QString sourceDir = evalSourceDir();
        const QString tasksDir = QDir(sourceDir).filePath(QStringLiteral("tasks"));
        QString error;
        const QVector<EvalTask> tasks = loadTasks(tasksDir, &error);
        if (!error.isEmpty()) {
            out() << "FAIL load tasks: " << error << "\n";
            return 1;
        }
        const auto it = std::find_if(tasks.begin(), tasks.end(), [](const EvalTask &task) {
            return task.id == QLatin1String("task_add");
        });
        if (it == tasks.end()) {
            out() << "FAIL task_add not found in " << tasksDir << "\n";
            return 1;
        }
        EvalTask task = *it;
        task.wallTimeoutSec = 90;
        task.maxRounds = 8;
        // 两种模式的 mock 场景路径分开，避免共用的请求计数互相干扰。
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1/%2/v1")
                                    .arg(port)
                                    .arg(viaCli ? QStringLiteral("eval-fix-cli")
                                                : QStringLiteral("eval-fix"));
        const TaskResult result =
            executeTask(task, QDir(sourceDir).filePath(QStringLiteral("fixtures/lab")), baseUrl,
                        QStringLiteral("test-key"), QStringLiteral("mock-model"), viaCli,
                        resolveCliPath(QString()));
        printTaskLine(result);

        int failures = 0;
        const auto check = [&failures](bool ok, const QString &what) {
            out() << (ok ? "  PASS " : "  FAIL ") << what << "\n";
            out().flush();
            if (!ok)
                ++failures;
        };
        check(result.setupError.isEmpty(), QStringLiteral("fixture setup"));
        check(result.run.finished && result.run.error.isEmpty(), QStringLiteral("mock run finished"));
        check(result.run.rounds >= 2, QStringLiteral("multi-round tool loop"));
        check(result.oracle.ok, QStringLiteral("oracle build + ctest"));
        check(result.run.cachedTokens >= 0 && result.run.refetchBytes >= 0,
              QStringLiteral("run snapshot cost fields readable"));
        check(qAbs(cacheHitPct(750, 1000) - 75.0) < 0.001,
              QStringLiteral("cache_hit_pct formula"));
        check(qAbs(percentile(QVector<double>{10, 20, 30, 40}, 50.0) - 25.0) < 0.001,
              QStringLiteral("p50 interpolation"));
        return failures == 0 ? 0 : 1;
    }

    if (mode != QLatin1String("run")) {
        out() << "usage:\n"
              << "  eval_runner run [--tasks DIR] [--out FILE] [--filter TEXT] [--limit N]\n"
              << "                  [--base-url URL] [--model NAME] [--strict]\n"
              << "                  [--via-cli] [--cli PATH]\n"
              << "                  [--prompt-price USD] [--completion-price USD]\n"
              << "                  [--context-tokens N]\n"
              << "                  [--no-patch-verify]\n"
              << "                  [--api-key-file FILE]\n"
              << "  eval_runner selftest <port> [--via-cli]\n";
        return 2;
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("T9 task-level eval baseline"));
    parser.addHelpOption();
    const QCommandLineOption tasksOption(QStringLiteral("tasks"),
                                         QStringLiteral("task directory"),
                                         QStringLiteral("dir"));
    const QCommandLineOption outOption(QStringLiteral("out"), QStringLiteral("report file"),
                                       QStringLiteral("file"),
                                       QStringLiteral("eval_report.json"));
    const QCommandLineOption filterOption(QStringLiteral("filter"),
                                          QStringLiteral("only run ids containing this text"),
                                          QStringLiteral("text"));
    const QCommandLineOption limitOption(QStringLiteral("limit"),
                                         QStringLiteral("max tasks to run"),
                                         QStringLiteral("n"));
    const QCommandLineOption baseUrlOption(QStringLiteral("base-url"),
                                           QStringLiteral("OpenAI-compatible base URL"),
                                           QStringLiteral("url"));
    const QCommandLineOption modelOption(QStringLiteral("model"), QStringLiteral("model name"),
                                         QStringLiteral("name"));
    const QCommandLineOption strictOption(QStringLiteral("strict"),
                                          QStringLiteral("exit non-zero when any task fails"));
    const QCommandLineOption viaCliOption(
        QStringLiteral("via-cli"),
        QStringLiteral("drive tasks through `handhammer --agent --json` instead of in-process"));
    const QCommandLineOption cliOption(QStringLiteral("cli"),
                                       QStringLiteral("path to the handhammer executable"),
                                       QStringLiteral("path"));
    const QCommandLineOption promptPriceOption(
        QStringLiteral("prompt-price"),
        QStringLiteral("USD per million prompt tokens (default 0: token counts only)"),
        QStringLiteral("usd"));
    const QCommandLineOption completionPriceOption(
        QStringLiteral("completion-price"),
        QStringLiteral("USD per million completion tokens (default 0: token counts only)"),
        QStringLiteral("usd"));
    const QCommandLineOption contextTokensOption(
        QStringLiteral("context-tokens"),
        QStringLiteral("model context window in tokens (default 128000)"),
        QStringLiteral("n"), QStringLiteral("128000"));
    // 凭据只从文件读入进程内存：避免出现在命令行参数或环境变量里。
    const QCommandLineOption apiKeyFileOption(
        QStringLiteral("api-key-file"),
        QStringLiteral("read the API key from the first non-empty line of this file"),
        QStringLiteral("file"));
    const QCommandLineOption noPatchVerifyOption(
        QStringLiteral("no-patch-verify"),
        QStringLiteral("disable C4-1 automatic syntax check after apply_patch (A/B control arm)"));
    parser.addOption(tasksOption);
    parser.addOption(outOption);
    parser.addOption(filterOption);
    parser.addOption(limitOption);
    parser.addOption(baseUrlOption);
    parser.addOption(modelOption);
    parser.addOption(strictOption);
    parser.addOption(viaCliOption);
    parser.addOption(cliOption);
    parser.addOption(promptPriceOption);
    parser.addOption(completionPriceOption);
    parser.addOption(contextTokensOption);
    parser.addOption(apiKeyFileOption);
    parser.addOption(noPatchVerifyOption);
    parser.process(app);

    const QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    QString tasksDir = parser.value(tasksOption);
    if (tasksDir.isEmpty())
        tasksDir = QDir(evalSourceDir()).filePath(QStringLiteral("tasks"));
    const QString baseUrl = !parser.value(baseUrlOption).isEmpty()
        ? parser.value(baseUrlOption)
        : environment.value(QStringLiteral("HANDHAMMER_EVAL_BASE_URL"));
    const QString apiKeyFromEnv = environment.value(QStringLiteral("HANDHAMMER_EVAL_API_KEY"));
    QString apiKey = apiKeyFromEnv;
    const QString apiKeyFile = parser.value(apiKeyFileOption);
    if (apiKey.isEmpty() && !apiKeyFile.isEmpty()) {
        QString keyText;
        if (!readFile(apiKeyFile, &keyText)) {
            out() << "error: cannot read --api-key-file\n";
            return 2;
        }
        const QStringList lines = keyText.split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            const QString trimmed = line.trimmed();
            if (!trimmed.isEmpty()) {
                apiKey = trimmed;
                break;
            }
        }
        if (apiKey.isEmpty()) {
            out() << "error: --api-key-file contains no key\n";
            return 2;
        }
    }
    const QString model = !parser.value(modelOption).isEmpty()
        ? parser.value(modelOption)
        : environment.value(QStringLiteral("HANDHAMMER_EVAL_MODEL"),
                            QStringLiteral("gpt-4o-mini"));
    bool priceOk = true;
    const double promptPrice = parser.isSet(promptPriceOption)
        ? parser.value(promptPriceOption).toDouble(&priceOk)
        : 0.0;
    const double completionPrice = priceOk && parser.isSet(completionPriceOption)
        ? parser.value(completionPriceOption).toDouble(&priceOk)
        : 0.0;
    if (!priceOk || promptPrice < 0.0 || completionPrice < 0.0) {
        out() << "error: --prompt-price / --completion-price 需为非负数（每百万 token 的美元价）\n";
        return 2;
    }
    bool contextOk = true;
    const int contextTokens = parser.value(contextTokensOption).toInt(&contextOk);
    if (!contextOk || contextTokens < 2048) {
        out() << "error: --context-tokens 需为不小于 2048 的整数\n";
        return 2;
    }
    // 单价按「每百万 token」给出，这里换算成单任务美元成本。
    const auto costUsd = [promptPrice, completionPrice](qint64 promptTokens,
                                                        qint64 completionTokens) {
        return (double(promptTokens) * promptPrice
                + double(completionTokens) * completionPrice)
            / 1000000.0;
    };
    if (baseUrl.isEmpty() || apiKey.isEmpty()) {
        out() << "error: set HANDHAMMER_EVAL_BASE_URL / HANDHAMMER_EVAL_API_KEY "
                 "(or pass --base-url)\n";
        return 2;
    }

    QString error;
    QVector<EvalTask> tasks = loadTasks(tasksDir, &error);
    if (!error.isEmpty()) {
        out() << "error: " << error << "\n";
        return 2;
    }
    if (tasks.isEmpty()) {
        out() << "error: no tasks in " << tasksDir << "\n";
        return 2;
    }
    const QString filter = parser.value(filterOption);
    if (!filter.isEmpty()) {
        tasks.erase(std::remove_if(tasks.begin(), tasks.end(),
                                   [&filter](const EvalTask &task) {
                                       return !task.id.contains(filter, Qt::CaseInsensitive);
                                   }),
                    tasks.end());
    }
    if (parser.isSet(limitOption))
        tasks = tasks.mid(0, qMax(0, parser.value(limitOption).toInt()));

    const QString fixtureDirectory = resolveFixture(tasksDir);
    if (!QDir(fixtureDirectory).exists()) {
        out() << "error: fixture not found: " << fixtureDirectory << "\n";
        return 2;
    }

    const bool viaCli = parser.isSet(viaCliOption);
    const bool patchVerify = !parser.isSet(noPatchVerifyOption);
    const QString cliPath = resolveCliPath(parser.value(cliOption));
    if (viaCli && (cliPath.isEmpty() || !QFileInfo(cliPath).isExecutable())) {
        out() << "error: --via-cli 需要可执行的 handhammer（--cli PATH 或 "
                 "HANDHAMMER_EVAL_CLI），当前："
              << (cliPath.isEmpty() ? QStringLiteral("<empty>") : cliPath) << "\n";
        return 2;
    }
    if (viaCli && !patchVerify) {
        out() << "error: --no-patch-verify 只支持 direct provider（CLI 暂无对应开关）\n";
        return 2;
    }

    out() << "== T9 eval baseline ==\n"
          << "model: " << model << "\n"
          << "endpoint: " << baseUrl << "\n"
          << "runner: " << (viaCli ? QStringLiteral("cli (%1)").arg(cliPath)
                                   : QStringLiteral("direct provider"))
          << "\n"
          << "patch_verify: " << (patchVerify ? "on" : "off") << "\n"
          << "tasks: " << tasks.size() << "\n\n";
    out().flush();

    QVector<TaskResult> results;
    int passed = 0;
    qint64 totalActiveMs = 0;
    qint64 totalPromptTokens = 0;
    qint64 totalCompletionTokens = 0;
    qint64 totalRounds = 0;
    qint64 totalCachedTokens = 0;
    int totalCompactions = 0;
    int totalPatchVerifyCalls = 0;
    int totalPatchVerifyFailures = 0;
    int totalPatchVerifyFixes = 0;
    double totalCostUsd = 0.0;
    QVector<double> roundSamples;
    QVector<double> promptSamples;
    QVector<double> cacheSamples;
    for (const EvalTask &task : tasks) {
        out() << "running " << task.id << " …\n";
        out().flush();
        TaskResult result = executeTask(task, fixtureDirectory, baseUrl, apiKey, model, viaCli,
                                        cliPath, contextTokens, patchVerify);
        printTaskLine(result);
        if (result.setupError.isEmpty() && result.run.finished
            && result.run.error.isEmpty() && result.oracle.ok) {
            ++passed;
        }
        totalActiveMs += result.run.activeMs;
        totalPromptTokens += result.run.promptTokens;
        totalCompletionTokens += result.run.completionTokens;
        totalRounds += result.run.rounds;
        totalCachedTokens += result.run.cachedTokens;
        totalCompactions += result.run.compactions;
        totalPatchVerifyCalls += result.run.patchVerifyCalls;
        totalPatchVerifyFailures += result.run.patchVerifyFailures;
        totalPatchVerifyFixes += result.run.patchVerifyFixes;
        totalCostUsd += costUsd(result.run.promptTokens, result.run.completionTokens);
        roundSamples.append(result.run.rounds);
        promptSamples.append(result.run.promptTokens);
        cacheSamples.append(cacheHitPct(result.run.cachedTokens, result.run.promptTokens));
        results.append(result);
    }

    const int total = results.size();
    const double passRate = total > 0 ? double(passed) / total : 0.0;

    struct GroupAgg
    {
        int total = 0;
        int passed = 0;
        qint64 promptTokens = 0;
        qint64 rounds = 0;
        qint64 cachedTokens = 0;
    };
    const auto accumulateGroup = [](QMap<QString, GroupAgg> &groups, const QString &key,
                                    const TaskResult &result, bool ok) {
        GroupAgg &group = groups[key];
        ++group.total;
        if (ok)
            ++group.passed;
        group.promptTokens += result.run.promptTokens;
        group.rounds += result.run.rounds;
        group.cachedTokens += result.run.cachedTokens;
    };
    const auto groupsToJson = [](const QMap<QString, GroupAgg> &groups) {
        QJsonObject object;
        for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
            const GroupAgg &group = it.value();
            object.insert(
                it.key(),
                QJsonObject{
                    {QStringLiteral("total"), group.total},
                    {QStringLiteral("passed"), group.passed},
                    {QStringLiteral("avg_prompt_tokens"),
                     group.total > 0 ? double(group.promptTokens) / group.total : 0.0},
                    {QStringLiteral("avg_rounds"),
                     group.total > 0 ? double(group.rounds) / group.total : 0.0},
                    {QStringLiteral("avg_cache_hit_pct"),
                     group.promptTokens > 0
                         ? 100.0 * double(group.cachedTokens) / double(group.promptTokens)
                         : 0.0},
                });
        }
        return object;
    };
    QMap<QString, GroupAgg> byType;
    QMap<QString, GroupAgg> byDifficulty;
    for (const TaskResult &result : results) {
        const bool taskPassed = result.setupError.isEmpty() && result.run.finished
            && result.run.error.isEmpty() && result.oracle.ok;
        accumulateGroup(byType, result.task.type, result, taskPassed);
        accumulateGroup(byDifficulty, result.task.difficulty, result, taskPassed);
    }

    out() << "\n== summary ==\n"
          << "passed: " << passed << "/" << total << " ("
          << QString::number(passRate * 100.0, 'f', 1) << "%)\n"
          << "avg rounds: " << (total > 0 ? QString::number(double(totalRounds) / total, 'f', 1)
                                          : QStringLiteral("0"))
          << ", avg prompt tokens: "
          << (total > 0 ? QString::number(double(totalPromptTokens) / total, 'f', 0)
                        : QStringLiteral("0"))
          << ", avg completion tokens: "
          << (total > 0 ? QString::number(double(totalCompletionTokens) / total, 'f', 0)
                        : QStringLiteral("0"))
          << ", avg active: "
          << (total > 0 ? QString::number(double(totalActiveMs) / total / 1000.0, 'f', 1)
                        : QStringLiteral("0"))
          << "s\n"
          << "avg cache hit: "
          << (total > 0 ? QString::number(double(totalCachedTokens) * 100.0
                                             / qMax<qint64>(1, totalPromptTokens),
                                         'f', 1)
                        : QStringLiteral("0"))
          << "%, tokens/task: "
          << (total > 0 ? QString::number(double(totalPromptTokens) / total, 'f', 0)
                        : QStringLiteral("0"))
          << ", cost/task: $" << QString::number(total > 0 ? totalCostUsd / total : 0.0, 'f', 4)
          << "\n"
          << "p50/p95 rounds: "
          << QString::number(percentile(roundSamples, 50.0), 'f', 1) << " / "
          << QString::number(percentile(roundSamples, 95.0), 'f', 1)
          << ", p50/p95 prompt tokens: "
          << QString::number(percentile(promptSamples, 50.0), 'f', 0) << " / "
          << QString::number(percentile(promptSamples, 95.0), 'f', 0)
          << ", p50/p95 cache hit: "
          << QString::number(percentile(cacheSamples, 50.0), 'f', 1) << "% / "
          << QString::number(percentile(cacheSamples, 95.0), 'f', 1) << "%\n"
          << "patch verify: calls " << totalPatchVerifyCalls << ", failures "
          << totalPatchVerifyFailures << " ("
          << QString::number(totalPatchVerifyCalls > 0
                                 ? 100.0 * totalPatchVerifyFailures / totalPatchVerifyCalls
                                 : 0.0,
                             'f', 1)
          << "%), fixed next round " << totalPatchVerifyFixes << " ("
          << QString::number(totalPatchVerifyFailures > 0
                                 ? 100.0 * totalPatchVerifyFixes / totalPatchVerifyFailures
                                 : 0.0,
                             'f', 1)
          << "%)\n";
    const auto printGroups = [](QTextStream &stream, const QString &label,
                                const QMap<QString, GroupAgg> &groups) {
        stream << label << ":";
        for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
            const GroupAgg &group = it.value();
            stream << " " << it.key() << " " << group.passed << "/" << group.total << " ("
                   << QString::number(group.total > 0 ? double(group.promptTokens) / group.total
                                                      : 0.0,
                                      'f', 0)
                   << " tok/task, "
                   << QString::number(group.total > 0 ? double(group.rounds) / group.total : 0.0,
                                      'f', 1)
                   << " rounds)";
        }
        stream << "\n";
    };
    printGroups(out(), QStringLiteral("by type"), byType);
    printGroups(out(), QStringLiteral("by difficulty"), byDifficulty);
    out().flush();

    const auto checksToJson = [](const QVector<SummaryCheck> &checks) {
        QJsonArray array;
        for (const SummaryCheck &check : checks) {
            array.append(QJsonObject{{QStringLiteral("name"), check.name},
                                     {QStringLiteral("ok"), check.ok},
                                     {QStringLiteral("detail"), check.detail}});
        }
        return array;
    };
    QJsonArray taskArray;
    for (const TaskResult &result : results) {
        const bool taskPassed = result.setupError.isEmpty() && result.run.finished
            && result.run.error.isEmpty() && result.oracle.ok;
        taskArray.append(QJsonObject{
            {QStringLiteral("id"), result.task.id},
            {QStringLiteral("type"), result.task.type},
            {QStringLiteral("difficulty"), result.task.difficulty},
            {QStringLiteral("runner_mode"),
             result.viaCli ? QStringLiteral("cli") : QStringLiteral("direct")},
            {QStringLiteral("passed"), taskPassed},
            {QStringLiteral("rounds"), result.run.rounds},
            {QStringLiteral("tool_calls"), result.run.toolCalls},
            {QStringLiteral("prompt_tokens"), result.run.promptTokens},
            {QStringLiteral("completion_tokens"), result.run.completionTokens},
            {QStringLiteral("total_tokens"), result.run.totalTokens},
            {QStringLiteral("cached_tokens"), static_cast<double>(result.run.cachedTokens)},
            {QStringLiteral("cache_hit_pct"),
             cacheHitPct(result.run.cachedTokens, result.run.promptTokens)},
            {QStringLiteral("refetch_bytes"), static_cast<double>(result.run.refetchBytes)},
            {QStringLiteral("refetch_rounds"), result.run.refetchRounds},
            {QStringLiteral("compactions"), result.run.compactions},
            {QStringLiteral("patch_verify_calls"), result.run.patchVerifyCalls},
            {QStringLiteral("patch_verify_failures"), result.run.patchVerifyFailures},
            {QStringLiteral("patch_verify_fixes"), result.run.patchVerifyFixes},
            {QStringLiteral("cost_usd"),
             costUsd(result.run.promptTokens, result.run.completionTokens)},
            {QStringLiteral("active_ms"), static_cast<double>(result.run.activeMs)},
            {QStringLiteral("wall_ms"), static_cast<double>(result.run.wallMs)},
            {QStringLiteral("elapsed_ms"), static_cast<double>(result.elapsedMs)},
            {QStringLiteral("model_finished"), result.run.finished},
            {QStringLiteral("model_timed_out"), result.run.timedOut},
            {QStringLiteral("model_error"), result.run.error},
            {QStringLiteral("setup_error"), result.setupError},
            {QStringLiteral("oracle_kind"), result.task.oracleKind},
            {QStringLiteral("oracle_ok"), result.oracle.ok},
            {QStringLiteral("oracle_build_ok"), result.oracle.buildOk},
            {QStringLiteral("oracle_test_ok"), result.oracle.testOk},
            {QStringLiteral("oracle_summary_ok"), result.oracle.summaryOk},
            {QStringLiteral("oracle_commit_ok"), result.oracle.commitOk},
            {QStringLiteral("oracle_checks"), checksToJson(result.oracle.checks)},
            {QStringLiteral("commit_message"), result.oracle.commitMessage},
            {QStringLiteral("final_text"), result.run.text},
            {QStringLiteral("oracle_output"), result.oracle.output},
        });
    }
    const QJsonObject report{
        {QStringLiteral("generated_at"),
         QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {QStringLiteral("model"), model},
        {QStringLiteral("base_url"), baseUrl},
        {QStringLiteral("runner_mode"), viaCli ? QStringLiteral("cli")
                                               : QStringLiteral("direct")},
        {QStringLiteral("cli_path"), viaCli ? cliPath : QString()},
        {QStringLiteral("total"), total},
        {QStringLiteral("passed"), passed},
        {QStringLiteral("pass_rate"), passRate},
        {QStringLiteral("avg_rounds"),
         total > 0 ? double(totalRounds) / total : 0.0},
        {QStringLiteral("avg_prompt_tokens"),
         total > 0 ? double(totalPromptTokens) / total : 0.0},
        {QStringLiteral("avg_completion_tokens"),
         total > 0 ? double(totalCompletionTokens) / total : 0.0},
        {QStringLiteral("avg_active_ms"),
         total > 0 ? double(totalActiveMs) / total : 0.0},
        {QStringLiteral("avg_cache_hit_pct"),
         total > 0 && totalPromptTokens > 0
             ? 100.0 * double(totalCachedTokens) / double(totalPromptTokens)
             : 0.0},
        {QStringLiteral("tokens_per_task"),
         total > 0 ? double(totalPromptTokens) / total : 0.0},
        {QStringLiteral("total_compactions"), totalCompactions},
        {QStringLiteral("avg_compactions"),
         total > 0 ? double(totalCompactions) / total : 0.0},
        {QStringLiteral("patch_verify"), patchVerify},
        {QStringLiteral("total_patch_verify_calls"), totalPatchVerifyCalls},
        {QStringLiteral("total_patch_verify_failures"), totalPatchVerifyFailures},
        {QStringLiteral("total_patch_verify_fixes"), totalPatchVerifyFixes},
        {QStringLiteral("patch_failure_rate"),
         totalPatchVerifyCalls > 0
             ? 100.0 * double(totalPatchVerifyFailures) / double(totalPatchVerifyCalls)
             : 0.0},
        {QStringLiteral("fixed_next_round_pct"),
         totalPatchVerifyFailures > 0
             ? 100.0 * double(totalPatchVerifyFixes) / double(totalPatchVerifyFailures)
             : 0.0},
        {QStringLiteral("p50_rounds"), percentile(roundSamples, 50.0)},
        {QStringLiteral("p95_rounds"), percentile(roundSamples, 95.0)},
        {QStringLiteral("p50_prompt_tokens"), percentile(promptSamples, 50.0)},
        {QStringLiteral("p95_prompt_tokens"), percentile(promptSamples, 95.0)},
        {QStringLiteral("p50_cache_hit_pct"), percentile(cacheSamples, 50.0)},
        {QStringLiteral("p95_cache_hit_pct"), percentile(cacheSamples, 95.0)},
        {QStringLiteral("by_type"), groupsToJson(byType)},
        {QStringLiteral("by_difficulty"), groupsToJson(byDifficulty)},
        {QStringLiteral("prompt_price_per_mtok"), promptPrice},
        {QStringLiteral("completion_price_per_mtok"), completionPrice},
        {QStringLiteral("total_cost_usd"), totalCostUsd},
        {QStringLiteral("avg_cost_usd"), total > 0 ? totalCostUsd / total : 0.0},
        {QStringLiteral("tasks"), taskArray},
    };

    const QString outPath = parser.value(outOption);
    QString writeError;
    if (!writeFile(QFileInfo(outPath).absoluteFilePath(),
                   QString::fromUtf8(QJsonDocument(report).toJson(QJsonDocument::Indented)),
                   &writeError)) {
        out() << "error: " << writeError << "\n";
        return 2;
    }
    out() << "report: " << QFileInfo(outPath).absoluteFilePath() << "\n";

    if (parser.isSet(strictOption) && passed != total)
        return 1;
    return 0;
}
