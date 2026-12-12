// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AgentCli.h"

#include "AiModelStore.h"
#include "AiSettingsController.h"
#include "CommandAllowList.h"
#include "EditProposal.h"
#include "IndexBuilder.h"
#include "OpenAiCompatProvider.h"
#include "RunStore.h"
#include "SafeFileWriter.h"
#include "TaskStore.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSharedPointer>
#include <QTextStream>

#include <cstdio>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFailure = 1;
constexpr int kExitSuspended = 2;
constexpr int kExitApprovalDenied = 3;
constexpr int kExitUsage = 64;

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

QTextStream &err()
{
    static QTextStream stream(stderr);
    return stream;
}

struct Options
{
    QString projectRoot;
    QString prompt;
    QString taskSpec;
    QString resumeRunId;
    QString taskId;
    QString sessionId;
    QString model;
    QString baseUrl;
    QString apiKey;
    bool yes = false;
    bool json = false;
    bool verbose = false;
    bool buildIndex = false;
    int maxRounds = 0;
    int maxPromptTokens = -1;
    int contextTokens = 0;
    int maxActiveMinutes = 0;
};

bool applyTaskSpec(const QString &spec, Options *options, QString *error)
{
    QByteArray raw = spec.toUtf8();
    const QFileInfo info(spec);
    if (info.exists() && info.isFile()) {
        QFile file(spec);
        if (!file.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("无法读取任务文件：%1").arg(spec);
            return false;
        }
        raw = file.readAll();
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (!doc.isObject()) {
        *error = QStringLiteral("任务 JSON 无效：%1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject object = doc.object();
    if (options->prompt.isEmpty())
        options->prompt = object.value(QStringLiteral("prompt")).toString();
    if (options->model.isEmpty())
        options->model = object.value(QStringLiteral("model")).toString();
    if (options->maxRounds <= 0)
        options->maxRounds = object.value(QStringLiteral("max_rounds")).toInt();
    if (options->maxPromptTokens < 0)
        options->maxPromptTokens = object.value(QStringLiteral("max_prompt_tokens")).toInt(-1);
    if (options->contextTokens <= 0)
        options->contextTokens = object.value(QStringLiteral("context_tokens")).toInt();
    if (options->maxActiveMinutes <= 0)
        options->maxActiveMinutes =
            object.value(QStringLiteral("max_active_minutes")).toInt();
    return true;
}

void applyProfile(const AiModelProfile &profile, OpenAiCompatProvider::Config *config)
{
    config->baseUrl = profile.baseUrl;
    config->apiKey = profile.apiKey;
    config->model = profile.model;
    config->tlsPinHost = profile.tlsPinHost;
    config->tlsPins = profile.tlsPins;
    config->contextTokens = profile.contextTokensFor(profile.model);
    config->tokenizer = profile.tokenizerFor(profile.model);
    config->maxToolRounds = profile.maxToolRounds;
    config->maxPromptTokens = profile.maxPromptTokens;
}

bool resolveConfig(const Options &options, OpenAiCompatProvider::Config *config, QString *error)
{
    AiSettingsController settings;
    *config = settings.loadHttpConfig();

    AiModelStore models;
    models.load();
    AiModelProfile profile = models.current();
    bool profileMatched = false;
    const QString requestedModel = options.model.trimmed().isEmpty()
        ? qEnvironmentVariable("HANDHAMMER_AGENT_MODEL").trimmed()
        : options.model.trimmed();
    if (!requestedModel.isEmpty()) {
        for (const AiModelProfile &candidate : models.profiles()) {
            if (candidate.name == requestedModel || candidate.model == requestedModel) {
                profile = candidate;
                profileMatched = true;
                break;
            }
        }
    }
    if (profile.isValid())
        applyProfile(profile, config);
    if (!requestedModel.isEmpty() && !profileMatched)
        config->model = requestedModel;

    // Explicit CLI arguments win over the model profile; the key may also come from the environment,
    // so CI does not have to put credentials in argv.
    const QString envBase = qEnvironmentVariable("HANDHAMMER_AGENT_BASE_URL").trimmed();
    const QString envKey = qEnvironmentVariable("HANDHAMMER_AGENT_API_KEY").trimmed();
    if (!options.baseUrl.trimmed().isEmpty())
        config->baseUrl = options.baseUrl.trimmed();
    else if (!envBase.isEmpty())
        config->baseUrl = envBase;
    if (!options.apiKey.trimmed().isEmpty())
        config->apiKey = options.apiKey.trimmed();
    else if (!envKey.isEmpty())
        config->apiKey = envKey;

    if (options.maxRounds > 0)
        config->maxToolRounds = options.maxRounds;
    if (options.maxPromptTokens >= 0)
        config->maxPromptTokens = options.maxPromptTokens;
    if (options.contextTokens > 0)
        config->contextTokens = options.contextTokens;

    // Headless mode always enables the tool loop: the approval policy decides which side effects really run.
    config->enableTools = true;
    config->allowEdits = true;
    config->allowCommands = true;
    config->stream = true;

    if (config->baseUrl.trimmed().isEmpty() || config->model.trimmed().isEmpty()) {
        *error = QStringLiteral("未配置可用的模型：请先在 GUI 中保存模型配置，"
                                "或用 --base-url/--model/--api-key 指定");
        return false;
    }
    return true;
}

CodeIndexSnapshotPtr loadIndexSnapshot(const QString &root)
{
    const ProjectIndex index = IndexBuilder::readProjectIndex(root);
    if (!index.exists)
        return CodeIndexSnapshotPtr();

    QSharedPointer<CodeIndexSnapshot> snapshot = QSharedPointer<CodeIndexSnapshot>::create();
    snapshot->root = root;
    snapshot->records = index.records;
    snapshot->files = index.files;
    snapshot->rowsByName.reserve(index.records.size());
    snapshot->rowsByFile.reserve(index.records.size());
    for (int i = 0; i < index.records.size(); ++i) {
        const KeywordRecord &record = index.records.at(i);
        snapshot->rowsByFile[record.file].append(i);
        snapshot->rowsByName[record.name].append(i);
    }
    return snapshot;
}

QString canonicalNearest(const QString &path)
{
    QString probe = path;
    while (!probe.isEmpty() && !QFileInfo(probe).exists())
        probe = QFileInfo(probe).absolutePath();
    return QFileInfo(probe).canonicalFilePath();
}

struct AppliedEdit
{
    QString absolute;
    QByteArray oldBytes;
    bool existed = false;
};

// Headless write-out: validate everything first, then write one by one; any failure rolls back what was
// written, keeping "all changes or none".
bool applyEditsToDisk(const QString &root, const QVector<EditProposal> &edits,
                      QStringList *appliedPaths, QString *error, int *addedLines,
                      int *removedLines)
{
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    if (canonicalRoot.isEmpty()) {
        *error = QStringLiteral("工程根不可用：%1").arg(root);
        return false;
    }
    if (edits.isEmpty())
        return true;

    QVector<AppliedEdit> done;
    const auto rollback = [&done]() {
        for (int i = done.size() - 1; i >= 0; --i) {
            const AppliedEdit &item = done.at(i);
            if (!item.existed)
                QFile::remove(item.absolute);
            else
                safeWriteFile(item.absolute, item.oldBytes);
        }
    };
    const auto fail = [&](const QString &message) {
        rollback();
        *error = message;
        return false;
    };

    int added = 0;
    int removed = 0;
    for (const EditProposal &edit : edits) {
        const QString relative = edit.path.trimmed();
        if (relative.isEmpty())
            return fail(QStringLiteral("修改提案缺少文件路径"));

        QString absolute = QFileInfo(relative).isAbsolute()
            ? QDir::cleanPath(relative)
            : QDir::cleanPath(QDir(canonicalRoot).absoluteFilePath(relative));

        const QFileInfo info(absolute);
        if (info.exists()) {
            const QString canonical = info.canonicalFilePath();
            if (canonical.isEmpty() || (canonical != canonicalRoot
                                        && !canonical.startsWith(canonicalRoot + QLatin1Char('/'))))
                return fail(QStringLiteral("路径越出工程根：%1").arg(relative));
            if (!info.isFile())
                return fail(QStringLiteral("目标不是普通文件：%1").arg(relative));
            absolute = canonical;
        } else {
            const QString canonicalParent = canonicalNearest(info.absolutePath());
            if (canonicalParent.isEmpty()
                || (canonicalParent != canonicalRoot
                    && !canonicalParent.startsWith(canonicalRoot + QLatin1Char('/'))))
                return fail(QStringLiteral("路径越出工程根：%1").arg(relative));
        }

        AppliedEdit item;
        item.absolute = absolute;
        if (QFileInfo(absolute).exists()) {
            QFile file(absolute);
            if (!file.open(QIODevice::ReadOnly))
                return fail(QStringLiteral("无法读取待修改文件：%1").arg(relative));
            item.existed = true;
            item.oldBytes = file.readAll();
            file.close();
            removed += editContentLines(QString::fromUtf8(item.oldBytes));
        }

        if (edit.deleted) {
            if (!item.existed)
                return fail(QStringLiteral("无法删除不存在的文件：%1").arg(relative));
            if (!QFile::remove(absolute))
                return fail(QStringLiteral("删除文件失败：%1").arg(relative));
        } else {
            const QString parent = QFileInfo(absolute).absolutePath();
            if (!QDir().mkpath(parent))
                return fail(QStringLiteral("无法创建目录：%1").arg(parent));
            if (!safeWriteFile(absolute, edit.content.toUtf8(), error))
                return fail(*error);
            added += editContentLines(edit.content);
        }

        done.append(item);
        if (appliedPaths)
            appliedPaths->append(relative);
    }

    if (addedLines)
        *addedLines = added;
    if (removedLines)
        *removedLines = removed;
    return true;
}

QJsonObject buildReport(const Options &options, const QString &status, int exitCode,
                        const QString &runId, const QString &taskId, const QString &error,
                        const QString &text, int promptTokens, int completionTokens,
                        int totalTokens, int toolCalls, qint64 activeMs, qint64 wallMs,
                        int rounds, const TaskRecord &task, const TaskLimits &limits,
                        const QJsonArray &approvals, const QStringList &pendingEdits,
                        const QStringList &notices)
{
    QJsonObject report;
    report.insert(QStringLiteral("status"), status);
    report.insert(QStringLiteral("exit_code"), exitCode);
    report.insert(QStringLiteral("project"), options.projectRoot);
    report.insert(QStringLiteral("run_id"), runId);
    report.insert(QStringLiteral("task_id"), taskId);
    report.insert(QStringLiteral("resumed"), !options.resumeRunId.isEmpty());
    report.insert(QStringLiteral("rounds"), rounds);
    report.insert(QStringLiteral("prompt_tokens"), promptTokens);
    report.insert(QStringLiteral("completion_tokens"), completionTokens);
    report.insert(QStringLiteral("total_tokens"), totalTokens);
    report.insert(QStringLiteral("tool_calls"), toolCalls);
    report.insert(QStringLiteral("active_ms"), static_cast<double>(activeMs));
    report.insert(QStringLiteral("wall_ms"), static_cast<double>(wallMs));
    report.insert(QStringLiteral("text"), text);
    if (!error.isEmpty())
        report.insert(QStringLiteral("error"), error);

    QJsonObject taskObject;
    taskObject.insert(QStringLiteral("prompt_tokens"),
                      static_cast<double>(task.promptTokens));
    taskObject.insert(QStringLiteral("completion_tokens"),
                      static_cast<double>(task.completionTokens));
    taskObject.insert(QStringLiteral("tool_calls"), static_cast<double>(task.toolCalls));
    taskObject.insert(QStringLiteral("rounds"), task.rounds);
    taskObject.insert(QStringLiteral("active_ms"), static_cast<double>(task.activeMs));
    taskObject.insert(QStringLiteral("runs"), task.runs);
    QJsonObject limitsObject;
    limitsObject.insert(QStringLiteral("prompt_tokens"),
                        static_cast<double>(limits.promptTokens));
    limitsObject.insert(QStringLiteral("rounds"), limits.rounds);
    limitsObject.insert(QStringLiteral("active_ms"), static_cast<double>(limits.activeMs));
    taskObject.insert(QStringLiteral("limits"), limitsObject);
    report.insert(QStringLiteral("task"), taskObject);

    report.insert(QStringLiteral("approvals"), approvals);
    report.insert(QStringLiteral("pending_edits"),
                  QJsonArray::fromStringList(pendingEdits));
    report.insert(QStringLiteral("notices"), QJsonArray::fromStringList(notices));
    return report;
}

} // namespace

bool agentModeRequested(const QStringList &arguments)
{
    for (int i = 1; i < arguments.size(); ++i) {
        const QString &argument = arguments.at(i);
        if (argument == QLatin1String("--agent") || argument.startsWith(QLatin1String("--agent=")))
            return true;
    }
    return false;
}

int runAgentCli(const QStringList &arguments)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("HandHammer 无头执行器：不打开界面，直接驱动工具循环完成任务。\n"
                       "退出码：0 成功；1 失败；2 预算/时长到点未完成；3 审批被拒；64 参数错误。"));
    const QCommandLineOption agentOption(
        QStringList{QStringLiteral("agent")},
        QStringLiteral("以无头模式运行（必须放在命令行任意位置）。"));
    const QCommandLineOption projectOption(
        QStringList{QStringLiteral("project")},
        QStringLiteral("工程根目录；默认当前目录。"), QStringLiteral("dir"));
    const QCommandLineOption promptOption(
        QStringList{QStringLiteral("prompt")},
        QStringLiteral("任务提示词；未指定时读取 --task 里的 prompt。"), QStringLiteral("text"));
    const QCommandLineOption taskOption(
        QStringList{QStringLiteral("task")},
        QStringLiteral("任务 JSON 文件或内联 JSON：{prompt, model, max_rounds, "
                       "max_prompt_tokens, context_tokens, max_active_minutes}。"),
        QStringLiteral("json"));
    const QCommandLineOption resumeOption(
        QStringList{QStringLiteral("resume")},
        QStringLiteral("从挂起的 run 快照续跑。"), QStringLiteral("run_id"));
    const QCommandLineOption taskIdOption(
        QStringList{QStringLiteral("task-id")},
        QStringLiteral("沿用已有任务 id（跨多次无头调用累计任务预算）。"), QStringLiteral("id"));
    const QCommandLineOption sessionIdOption(
        QStringList{QStringLiteral("session-id")},
        QStringLiteral("面板会话 id；默认沿用快照或留空。"), QStringLiteral("id"));
    const QCommandLineOption modelOption(
        QStringList{QStringLiteral("model")},
        QStringLiteral("模型名或已保存的模型配置名；覆盖当前配置。"), QStringLiteral("id"));
    const QCommandLineOption baseUrlOption(
        QStringList{QStringLiteral("base-url")},
        QStringLiteral("OpenAI 兼容接口根地址；默认读取模型配置。"), QStringLiteral("url"));
    const QCommandLineOption apiKeyOption(
        QStringList{QStringLiteral("api-key")},
        QStringLiteral("接口密钥；默认读取模型配置或 HANDHAMMER_AGENT_API_KEY。"),
        QStringLiteral("key"));
    const QCommandLineOption yesOption(
        QStringList{QStringLiteral("yes")},
        QStringLiteral("自动确认落盘与中风险命令；高风险命令仍拒绝。"));
    const QCommandLineOption jsonOption(
        QStringList{QStringLiteral("json")},
        QStringLiteral("只向 stdout 输出最终 JSON 报告（过程信息走 stderr）。"));
    const QCommandLineOption verboseOption(
        QStringList{QStringLiteral("verbose")},
        QStringLiteral("在 stderr 输出工具执行与状态流水。"));
    const QCommandLineOption indexOption(
        QStringList{QStringLiteral("index")},
        QStringLiteral("运行前构建/刷新工程索引（默认只读已落盘索引）。"));
    const QCommandLineOption maxRoundsOption(
        QStringList{QStringLiteral("max-rounds")},
        QStringLiteral("单次回答的工具轮数上限。"), QStringLiteral("n"));
    const QCommandLineOption maxPromptTokensOption(
        QStringList{QStringLiteral("max-prompt-tokens")},
        QStringLiteral("单次回答的输入 token 预算；0 表示不限。"), QStringLiteral("n"));
    const QCommandLineOption contextTokensOption(
        QStringList{QStringLiteral("context-tokens")},
        QStringLiteral("模型上下文窗口（token）。"), QStringLiteral("n"));
    const QCommandLineOption maxActiveOption(
        QStringList{QStringLiteral("max-active-minutes")},
        QStringLiteral("单次回答的活跃时长上限（分钟）；默认 30。"), QStringLiteral("n"));
    const QCommandLineOption helpOption(
        QStringList{QStringLiteral("h"), QStringLiteral("help")},
        QStringLiteral("显示本帮助。"));

    parser.addOption(agentOption);
    parser.addOption(projectOption);
    parser.addOption(promptOption);
    parser.addOption(taskOption);
    parser.addOption(resumeOption);
    parser.addOption(taskIdOption);
    parser.addOption(sessionIdOption);
    parser.addOption(modelOption);
    parser.addOption(baseUrlOption);
    parser.addOption(apiKeyOption);
    parser.addOption(yesOption);
    parser.addOption(jsonOption);
    parser.addOption(verboseOption);
    parser.addOption(indexOption);
    parser.addOption(maxRoundsOption);
    parser.addOption(maxPromptTokensOption);
    parser.addOption(contextTokensOption);
    parser.addOption(maxActiveOption);
    parser.addOption(helpOption);

    if (!parser.parse(arguments)) {
        err() << parser.errorText() << Qt::endl;
        err() << QStringLiteral("用 --help 查看用法。") << Qt::endl;
        return kExitUsage;
    }
    if (parser.isSet(helpOption)) {
        out() << parser.helpText() << Qt::endl;
        return kExitOk;
    }

    Options options;
    options.projectRoot = parser.value(projectOption).trimmed();
    if (options.projectRoot.isEmpty())
        options.projectRoot = QDir::currentPath();
    options.prompt = parser.value(promptOption);
    options.taskSpec = parser.value(taskOption);
    options.resumeRunId = parser.value(resumeOption).trimmed();
    options.taskId = parser.value(taskIdOption).trimmed();
    options.sessionId = parser.value(sessionIdOption).trimmed();
    options.model = parser.value(modelOption).trimmed();
    options.baseUrl = parser.value(baseUrlOption).trimmed();
    options.apiKey = parser.value(apiKeyOption).trimmed();
    options.yes = parser.isSet(yesOption);
    options.json = parser.isSet(jsonOption);
    options.verbose = parser.isSet(verboseOption);
    options.buildIndex = parser.isSet(indexOption);
    if (parser.isSet(maxRoundsOption)) {
        bool ok = false;
        options.maxRounds = parser.value(maxRoundsOption).toInt(&ok);
        if (!ok || options.maxRounds < 1)
            return kExitUsage;
    }
    if (parser.isSet(maxPromptTokensOption)) {
        bool ok = false;
        options.maxPromptTokens = parser.value(maxPromptTokensOption).toInt(&ok);
        if (!ok || options.maxPromptTokens < 0)
            return kExitUsage;
    }
    if (parser.isSet(contextTokensOption)) {
        bool ok = false;
        options.contextTokens = parser.value(contextTokensOption).toInt(&ok);
        if (!ok || options.contextTokens < 1)
            return kExitUsage;
    }
    if (parser.isSet(maxActiveOption)) {
        bool ok = false;
        options.maxActiveMinutes = parser.value(maxActiveOption).toInt(&ok);
        if (!ok || options.maxActiveMinutes < 1)
            return kExitUsage;
    }

    QString specError;
    if (!options.taskSpec.isEmpty()
        && !applyTaskSpec(options.taskSpec, &options, &specError)) {
        err() << specError << Qt::endl;
        return kExitUsage;
    }

    const QFileInfo projectInfo(options.projectRoot);
    if (!projectInfo.exists() || !projectInfo.isDir()) {
        err() << QStringLiteral("工程目录不存在：%1").arg(options.projectRoot) << Qt::endl;
        return kExitUsage;
    }
    options.projectRoot = projectInfo.canonicalFilePath();
    if (options.projectRoot.isEmpty())
        options.projectRoot = projectInfo.absoluteFilePath();

    if (options.resumeRunId.isEmpty() && options.prompt.trimmed().isEmpty()) {
        err() << QStringLiteral("缺少任务：请用 --prompt 或 --task 指定，"
                                "或用 --resume 续跑挂起的 run。")
              << Qt::endl;
        return kExitUsage;
    }

    OpenAiCompatProvider::Config config;
    QString configError;
    if (!resolveConfig(options, &config, &configError)) {
        err() << configError << Qt::endl;
        return kExitFailure;
    }

    if (options.buildIndex) {
        err() << QStringLiteral("[index] 正在构建工程索引…") << Qt::endl;
        const DirectoryIndexResult result = IndexBuilder::build(options.projectRoot);
        if (!result.error.isEmpty()) {
            err() << QStringLiteral("[index] 构建失败，继续以现有索引运行：%1")
                         .arg(result.error)
                  << Qt::endl;
        } else {
            err() << QStringLiteral("[index] 完成：%1 个文件 / %2 条符号")
                         .arg(result.fileCount)
                         .arg(result.symbolCount)
                  << Qt::endl;
        }
    }

    CommandAllowList allowList;
    allowList.setProjectRoot(options.projectRoot);
    allowList.load();

    OpenAiCompatProvider provider;
    provider.setConfig(config);
    provider.setCommandAllowList(&allowList);
    if (!options.sessionId.isEmpty())
        provider.setSessionId(options.sessionId);
    provider.setIndexSnapshot(loadIndexSnapshot(options.projectRoot));
    if (options.maxActiveMinutes > 0)
        provider.setTotalTimeoutForTesting(options.maxActiveMinutes * 60 * 1000);

    QEventLoop loop;
    bool terminal = false;
    bool finishedOk = false;
    bool budgetStopped = false;
    bool approvalDenied = false;
    QString error;
    QString applyError;
    QStringList pendingEdits;
    QStringList notices;
    QJsonArray approvals;
    QString answer;
    int promptTokens = 0;
    int completionTokens = 0;
    int totalTokens = 0;
    int toolCalls = 0;
    qint64 activeMs = 0;
    qint64 wallMs = 0;
    int rounds = 0;

    const auto recordApproval = [&approvals](const QString &kind, const QString &detail,
                                             bool allowed) {
        approvals.append(QJsonObject{{QStringLiteral("kind"), kind},
                                     {QStringLiteral("detail"), detail},
                                     {QStringLiteral("allowed"), allowed}});
    };

    QObject::connect(&provider, &AiProvider::chunk, &loop, [&](const QString &text) {
        answer += text;
        if (!options.json) {
            out() << text;
            out().flush();
        }
    });
    QObject::connect(&provider, &AiProvider::notice, &loop, [&](const QString &message) {
        notices.append(message);
        err() << QStringLiteral("[notice] ") << message << Qt::endl;
    });
    QObject::connect(&provider, &AiProvider::status, &loop, [&](const QString &message) {
        if (options.verbose)
            err() << QStringLiteral("[status] ") << message << Qt::endl;
    });
    QObject::connect(&provider, &AiProvider::toolEvent, &loop,
                     [&](const QJsonObject &event) {
                         if (!options.verbose)
                             return;
                         err() << QStringLiteral("[tool] ")
                               << event.value(QStringLiteral("tool")).toString()
                               << QStringLiteral(" ok=")
                               << (event.value(QStringLiteral("ok")).toBool()
                                       ? QStringLiteral("1")
                                       : QStringLiteral("0"))
                               << QStringLiteral(" ")
                               << event.value(QStringLiteral("elapsed_ms")).toInt()
                               << QStringLiteral("ms") << Qt::endl;
                     });
    QObject::connect(&provider, &AiProvider::usage, &loop,
                     [&](int prompt, int completion, int total, int tools, qint64 active,
                         qint64 wall, int usedRounds) {
                         promptTokens = prompt;
                         completionTokens = completion;
                         totalTokens = total;
                         toolCalls = tools;
                         activeMs = active;
                         wallMs = wall;
                         rounds = usedRounds;
                     });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&]() {
        terminal = true;
        finishedOk = true;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop, [&](const QString &message) {
        terminal = true;
        finishedOk = false;
        error = message;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::budgetExhausted, &loop, [&](qint64) {
        budgetStopped = true;
    });
    QObject::connect(&provider, &OpenAiCompatProvider::budgetApprovalRequested, &loop,
                     [&](const QString &reason, int, qint64, int, int) {
                         budgetStopped = true;
                         err() << QStringLiteral("[budget] ") << reason
                               << QStringLiteral("；无人值守模式直接收尾。") << Qt::endl;
                         provider.resolveBudget(false);
                     },
                     Qt::QueuedConnection);
    QObject::connect(&provider, &OpenAiCompatProvider::commandApprovalRequested, &loop,
                     [&](const QString &command, const QString &, const QString &, int riskLevel,
                         const QString &riskReason, const QString &) {
                         // --yes only approves medium risk: high risk (including destructive commands) is always
                         // rejected when no human confirms.
                         const bool allowed = options.yes && riskLevel < 2;
                         recordApproval(QStringLiteral("command"), command, allowed);
                         if (allowed) {
                             provider.resolveCommand(true, CommandAllowScope::Session);
                         } else {
                             approvalDenied = true;
                             err() << QStringLiteral("[approval] 拒绝命令：") << command
                                   << QStringLiteral("（%1）").arg(riskReason) << Qt::endl;
                             provider.resolveCommand(false);
                         }
                     },
                     Qt::QueuedConnection);
    QObject::connect(&provider, &OpenAiCompatProvider::commitApprovalRequested, &loop,
                     [&](const QVector<EditProposal> &edits, const QString &, const QString &) {
                         if (!options.yes) {
                             approvalDenied = true;
                             recordApproval(QStringLiteral("commit"), QStringLiteral("staged edits"),
                                            false);
                             provider.resolveCommit(
                                 false, QStringLiteral("headless run: commit requires --yes"));
                             return;
                         }
                         QString editError;
                         int added = 0;
                         int removed = 0;
                         QStringList paths;
                         if (!applyEditsToDisk(options.projectRoot, edits, &paths, &editError,
                                               &added, &removed)) {
                             applyError = editError;
                             recordApproval(QStringLiteral("commit"), editError, false);
                             provider.resolveCommit(false, editError);
                             return;
                         }
                         recordApproval(
                             QStringLiteral("commit"),
                             paths.join(QStringLiteral(", ")), true);
                         provider.resolveCommit(true, QString(), added, removed);
                     },
                     Qt::QueuedConnection);
    QObject::connect(&provider, &AiProvider::editsProposed, &loop,
                     [&](const QVector<EditProposal> &edits) {
                         if (!options.yes) {
                             approvalDenied = true;
                             for (const EditProposal &edit : edits)
                                 pendingEdits.append(edit.path);
                             recordApproval(QStringLiteral("edits"),
                                            QStringLiteral("staged edits at run end"), false);
                             return;
                         }
                         QString editError;
                         int added = 0;
                         int removed = 0;
                         if (!applyEditsToDisk(options.projectRoot, edits, nullptr, &editError,
                                               &added, &removed)) {
                             applyError = editError;
                             recordApproval(QStringLiteral("edits"), editError, false);
                             return;
                         }
                         recordApproval(QStringLiteral("edits"), QStringLiteral("applied"), true);
                     });
    QObject::connect(&provider, &OpenAiCompatProvider::tlsTrustRequired, &loop,
                     [&](const QString &host, const QSslCertificate &) {
                         const bool allowed = options.yes;
                         recordApproval(QStringLiteral("tls"), host, allowed);
                         if (!allowed)
                             approvalDenied = true;
                         provider.resolveTlsTrust(allowed);
                     });
    QObject::connect(&provider, &OpenAiCompatProvider::tlsPinMismatch, &loop,
                     [&](const QString &host, const QStringList &, const QString &actualPin,
                         const QSslCertificate &) {
                         error = QStringLiteral("TLS 指纹不一致：%1（实际 %2）").arg(host, actualPin);
                         terminal = true;
                         finishedOk = false;
                         provider.cancel();
                         loop.quit();
                     });
    QObject::connect(&provider, &AiProvider::contextOverflow, &loop,
                     [&](int estimated, int configured) {
                         notices.append(QStringLiteral("上下文估算 %1 超过配置窗口 %2")
                                            .arg(estimated)
                                            .arg(configured));
                     });

    AiRequest request;
    request.projectRoot = options.projectRoot;
    request.prompt = options.prompt;
    request.taskId = options.taskId;

    if (!options.resumeRunId.isEmpty()) {
        err() << QStringLiteral("[run] 续跑 %1").arg(options.resumeRunId) << Qt::endl;
        QString resumeError;
        if (!provider.resumeRun(request, options.resumeRunId, &resumeError)) {
            terminal = true;
            error = resumeError;
        }
    } else {
        provider.send(request);
    }

    const QString startedRunId = provider.currentRunId();
    if (!startedRunId.isEmpty()) {
        if (options.json)
            err() << QStringLiteral("[run] id=%1").arg(startedRunId) << Qt::endl;
        else
            out() << QStringLiteral("run_id: %1").arg(startedRunId) << Qt::endl;
    }

    if (!terminal)
        loop.exec();

    const QString runId =
        provider.lastRunId().isEmpty() ? startedRunId : provider.lastRunId();
    const QString taskId = provider.currentTaskId();
    const TaskRecord task = provider.currentTask();
    const TaskLimits limits = provider.currentTaskLimits();
    provider.shutdown();

    if (!applyError.isEmpty() && error.isEmpty())
        error = applyError;
    if (!terminal)
        error = QStringLiteral("运行没有收到终态信号");

    QString status;
    int exitCode = kExitOk;
    if (!error.isEmpty() || !finishedOk) {
        status = QStringLiteral("failed");
        exitCode = kExitFailure;
        if (error.isEmpty())
            error = QStringLiteral("运行失败");
    } else if (provider.lastRunSuspended()) {
        status = QStringLiteral("suspended");
        exitCode = kExitSuspended;
    } else if (budgetStopped) {
        status = QStringLiteral("budget_exhausted");
        exitCode = kExitSuspended;
    } else if (approvalDenied) {
        status = QStringLiteral("approval_denied");
        exitCode = kExitApprovalDenied;
    } else {
        status = QStringLiteral("finished");
    }

    const QJsonObject report =
        buildReport(options, status, exitCode, runId, taskId, error, answer, promptTokens,
                    completionTokens, totalTokens, toolCalls, activeMs, wallMs, rounds, task,
                    limits, approvals, pendingEdits, notices);

    if (options.json) {
        out() << QString::fromUtf8(QJsonDocument(report).toJson(QJsonDocument::Compact))
              << Qt::endl;
    } else {
        if (!answer.isEmpty() && !answer.endsWith(QLatin1Char('\n')))
            out() << Qt::endl;
        out() << QStringLiteral("---") << Qt::endl;
        out() << QStringLiteral("status: %1").arg(status) << Qt::endl;
        out() << QStringLiteral("run_id: %1").arg(runId) << Qt::endl;
        out() << QStringLiteral("task_id: %1").arg(taskId) << Qt::endl;
        out() << QStringLiteral("rounds: %1  tokens: %2/%3  tool_calls: %4  active: %5s")
                     .arg(rounds)
                     .arg(promptTokens)
                     .arg(completionTokens)
                     .arg(toolCalls)
                     .arg(activeMs / 1000.0, 0, 'f', 1)
              << Qt::endl;
        if (!error.isEmpty())
            out() << QStringLiteral("error: %1").arg(error) << Qt::endl;
        if (!pendingEdits.isEmpty())
            out() << QStringLiteral("pending_edits: %1（需要 --yes 才会落盘）")
                         .arg(pendingEdits.join(QStringLiteral(", ")))
                  << Qt::endl;
    }
    out().flush();
    return exitCode;
}
