// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// 工程级上下文专项探针：
// 1) AGENTS.md 读取（仅此一个文件名）与 8 KB 截断；
// 2) 项目规则进入稳定前缀（system），不进入每轮变化的 user 消息；
// 3) .handhammer/commands/*.md 的发现与 /name 展开。

#include "AiProvider.h"
#include "ProjectCommands.h"
#include "PromptBuilder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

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

bool writeFile(const QString &path, const QString &text)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(text.toUtf8());
    return true;
}

QString systemContent(const QJsonArray &messages)
{
    for (const QJsonValue &value : messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("role")).toString() == QLatin1String("system"))
            return message.value(QStringLiteral("content")).toString();
    }
    return QString();
}

QString firstUserContent(const QJsonArray &messages)
{
    for (const QJsonValue &value : messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("role")).toString() == QLatin1String("user"))
            return message.value(QStringLiteral("content")).toString();
    }
    return QString();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // ---- 场景 1：规则文件优先级与截断 ----
    QTemporaryDir repo;
    check(repo.isValid(), QStringLiteral("创建临时工程目录"));

    check(PromptBuilder::loadProjectRules(repo.path()).isEmpty(),
          QStringLiteral("没有规则文件时返回空"));

    check(writeFile(QDir(repo.path()).filePath(QStringLiteral("CLAUDE.md")),
                    QStringLiteral("CLAUDE RULE MARKER")),
          QStringLiteral("写入 CLAUDE.md"));
    check(PromptBuilder::loadProjectRules(repo.path()).isEmpty(),
          QStringLiteral("只认 AGENTS.md，忽略 CLAUDE.md"));

    check(writeFile(QDir(repo.path()).filePath(QStringLiteral("AGENTS.md")),
                    QStringLiteral("AGENTS RULE MARKER")),
          QStringLiteral("写入 AGENTS.md"));
    const QString agents = PromptBuilder::loadProjectRules(repo.path());
    check(agents.contains(QStringLiteral("AGENTS RULE MARKER")),
          QStringLiteral("读取 AGENTS.md"));
    check(!agents.contains(QStringLiteral("CLAUDE RULE MARKER")),
          QStringLiteral("AGENTS.md 与 CLAUDE.md 并存时只读 AGENTS.md"));

    const QString big = QString(9000, QLatin1Char('x'));
    check(writeFile(QDir(repo.path()).filePath(QStringLiteral("AGENTS.md")), big),
          QStringLiteral("写入超长 AGENTS.md"));
    const QString truncated = PromptBuilder::loadProjectRules(repo.path());
    check(truncated.contains(QStringLiteral("[project rules truncated at 8 KB]")),
          QStringLiteral("超过 8 KB 时明确标注截断"));
    check(truncated.size() < big.size(), QStringLiteral("截断后长度小于原文"));

    // ---- 场景 2：项目规则进入稳定前缀，而不是易变上下文 ----
    PromptBuilder::Options options;
    options.systemPrompt = QStringLiteral("BASE SYSTEM PROMPT");
    options.projectRules = QStringLiteral("PROJECT RULE BODY");
    options.enableTools = false;
    const PromptBuilder builder(options);
    const QString stable = builder.stablePrefix();
    check(stable.contains(QStringLiteral("PROJECT RULE BODY")),
          QStringLiteral("稳定前缀包含项目规则"));
    check(stable.indexOf(QStringLiteral("BASE SYSTEM PROMPT"))
              < stable.indexOf(QStringLiteral("PROJECT RULE BODY")),
          QStringLiteral("项目规则排在 base system 之后"));
    check(stable.contains(QStringLiteral("advisory")),
          QStringLiteral("规则带 advisory 声明，不能覆盖权限"));

    AiRequest request;
    request.projectRoot = QStringLiteral("/tmp/project-a");
    request.prompt = QStringLiteral("PROMPT-A");
    const QJsonArray messages = builder.buildMessages(request);
    check(systemContent(messages) == stable,
          QStringLiteral("system 与稳定前缀逐字节一致"));
    check(!firstUserContent(messages).contains(QStringLiteral("PROJECT RULE BODY")),
          QStringLiteral("项目规则不进入每轮的 user 消息"));

    // ---- 场景 3：自定义命令发现与展开 ----
    const QString commandsDir = ProjectCommands::dir(repo.path());
    check(commandsDir.endsWith(QStringLiteral(".handhammer/commands")),
          QStringLiteral("命令目录位于 .handhammer/commands"));
    check(QDir().mkpath(commandsDir), QStringLiteral("创建命令目录"));
    check(writeFile(QDir(commandsDir).filePath(QStringLiteral("review.md")),
                    QStringLiteral("Review this diff and report issues.\nArguments: {{args}}")),
          QStringLiteral("写入 review.md"));
    check(writeFile(QDir(commandsDir).filePath(QStringLiteral("fix.md")),
                    QStringLiteral("Fix the failing test.")),
          QStringLiteral("写入 fix.md"));
    check(writeFile(QDir(commandsDir).filePath(QStringLiteral("bad name.md")),
                    QStringLiteral("should be ignored")),
          QStringLiteral("写入非法文件名"));

    const QStringList names = ProjectCommands::names(repo.path());
    check(names == QStringList({QStringLiteral("fix"), QStringLiteral("review")}),
          QStringLiteral("命令按名称排序且忽略非法文件名"));

    check(writeFile(QDir(commandsDir).filePath(QStringLiteral("审查.md")),
                    QStringLiteral("检查这个改动。")),
          QStringLiteral("写入中文命令名"));
    check(ProjectCommands::names(repo.path()).contains(QStringLiteral("审查")),
          QStringLiteral("支持中文命令名"));
    QString chineseUsed;
    const QString chinese = ProjectCommands::expand(
        repo.path(), QStringLiteral("/审查 src/a.cpp"), &chineseUsed);
    check(chineseUsed == QStringLiteral("审查") && chinese.contains(QStringLiteral("检查这个改动")),
          QStringLiteral("中文命令可展开"));

    QString used;
    const QString expanded = ProjectCommands::expand(
        repo.path(), QStringLiteral("/review  src/a.cpp"), &used);
    check(used == QStringLiteral("review"), QStringLiteral("识别 /review"));
    check(expanded.contains(QStringLiteral("Review this diff"))
              && expanded.contains(QStringLiteral("src/a.cpp")),
          QStringLiteral("{{args}} 被参数替换"));
    check(!expanded.contains(QStringLiteral("{{args}}")),
          QStringLiteral("展开后不残留占位符"));

    QString fixUsed;
    const QString appended = ProjectCommands::expand(
        repo.path(), QStringLiteral("/fix extra note"), &fixUsed);
    check(fixUsed == QStringLiteral("fix") && appended.contains(QStringLiteral("extra note")),
          QStringLiteral("无占位符时参数追加到末尾"));

    QString untouchedUsed;
    const QString plain = ProjectCommands::expand(
        repo.path(), QStringLiteral("please review this"), &untouchedUsed);
    check(untouchedUsed.isEmpty() && plain == QStringLiteral("please review this"),
          QStringLiteral("普通提示词原样返回"));

    QString pathUsed;
    const QString pathLike = ProjectCommands::expand(
        repo.path(), QStringLiteral("/usr/bin/make all"), &pathUsed);
    check(pathUsed.isEmpty() && pathLike == QStringLiteral("/usr/bin/make all"),
          QStringLiteral("路径样文本不会被当成命令"));

    QString missingUsed;
    const QString missing = ProjectCommands::expand(
        repo.path(), QStringLiteral("/nope args"), &missingUsed);
    check(missingUsed.isEmpty() && missing == QStringLiteral("/nope args"),
          QStringLiteral("不存在的命令原样返回"));

    QString noRootUsed;
    const QString noRoot = ProjectCommands::expand(
        QString(), QStringLiteral("/review src/a.cpp"), &noRootUsed);
    check(noRootUsed.isEmpty() && noRoot == QStringLiteral("/review src/a.cpp"),
          QStringLiteral("没有工程目录时不展开命令"));
    check(ProjectCommands::load(QString(), QStringLiteral("review")).isEmpty(),
          QStringLiteral("没有工程目录时读取命令返回空"));

    std::printf("\nproject_context_probe: %d/%d checks passed\n", g_passed, g_total);
    return g_passed == g_total ? 0 : 1;
}
