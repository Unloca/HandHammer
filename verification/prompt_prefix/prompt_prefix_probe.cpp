// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P2-3 提示词外部化 + 稳定前缀专项探针：
// 1) 磁盘提示词覆盖内置文本，缺文件时回退；
// 2) system 提示按「稳定前缀在前、易变上下文在后」拼装，
//    两次仅运行时上下文不同的请求共享同一前缀（便于服务端前缀缓存）。

#include "AiProvider.h"
#include "PromptBuilder.h"
#include "PromptLibrary.h"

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

    // ---- 场景 1：磁盘提示词覆盖内置文本 ----
    QTemporaryDir promptsDir;
    check(promptsDir.isValid(), QStringLiteral("创建临时提示词目录"));
    const QString customTool = QStringLiteral("CUSTOM_TOOL_MARKER: use the local tools.");
    check(writeFile(QDir(promptsDir.path()).filePath(QStringLiteral("tool_instruction.md")),
                    customTool),
          QStringLiteral("写入 tool_instruction.md"));
    qputenv("HANDHAMMER_PROMPTS_DIR", promptsDir.path().toUtf8());
    PromptLibrary::reload();

    const QString loaded =
        PromptBuilder::toolInstruction(false, false);
    check(loaded.contains(QStringLiteral("CUSTOM_TOOL_MARKER")),
          QStringLiteral("外部 tool_instruction.md 生效"));
    check(!loaded.contains(QStringLiteral("You can call local read-only tools")),
          QStringLiteral("外部文件替换了内置文本"));
    check(PromptBuilder::toolInstruction(true, false)
              .contains(QStringLiteral("The project has a code index")),
          QStringLiteral("缺失的 index_tool_instruction 回退内置文本"));

    // ---- 场景 2：稳定前缀与易变上下文的边界 ----
    PromptBuilder::Options options;
    options.systemPrompt = QStringLiteral("BASE SYSTEM PROMPT");
    options.enableTools = true;
    options.allowCommands = true;
    options.includeEditInstructions = true;
    options.hasIndex = true;
    options.repoMap = QStringLiteral("REPO MAP: a.cpp main");
    options.hasGit = true;
    options.evidenceLedger = QStringLiteral("EVIDENCE LEDGER: a.cpp 已读过");
    PromptBuilder builder(options);

    AiRequest first;
    first.projectRoot = QStringLiteral("/tmp/project-a");
    first.activeFile = QStringLiteral("src/a.cpp");
    first.selectionStartLine = 1;
    first.selectionEndLine = 3;
    first.selectionText = QStringLiteral("int x;");
    first.prompt = QStringLiteral("PROMPT-A");

    AiRequest second;
    second.projectRoot = QStringLiteral("/tmp/project-b");
    second.activeFile = QStringLiteral("src/b.cpp");
    second.prompt = QStringLiteral("PROMPT-B");

    const QString stable = builder.stablePrefix();
    const QJsonArray firstMessages = builder.buildMessages(first);
    const QJsonArray secondMessages = builder.buildMessages(second);
    const QString firstSystem = systemContent(firstMessages);
    const QString secondSystem = systemContent(secondMessages);
    const QString firstUser = firstUserContent(firstMessages);
    const QString secondUser = firstUserContent(secondMessages);

    check(stable.startsWith(QStringLiteral("BASE SYSTEM PROMPT")),
          QStringLiteral("稳定前缀以 base system prompt 开头"));
    check(stable.contains(QStringLiteral("CUSTOM_TOOL_MARKER"))
              && stable.contains(QStringLiteral("REPO MAP")),
          QStringLiteral("稳定前缀包含工具约定与 repo map"));
    check(stable.contains(QStringLiteral("To modify or create a file"))
              && stable.contains(QStringLiteral("git_status")),
          QStringLiteral("稳定前缀包含编辑协议与 git 工具约定"));
    check(!stable.contains(QStringLiteral("project root="))
              && !stable.contains(QStringLiteral("active file="))
              && !stable.contains(QStringLiteral("machine="))
              && !stable.contains(QStringLiteral("/tmp/project-a")),
          QStringLiteral("稳定前缀不含工程根/当前文件/机器等易变内容"));
    check(firstSystem == stable && secondSystem == stable,
          QStringLiteral("system 与稳定前缀逐字节一致（system 内无易变内容）"));
    check(firstSystem == secondSystem,
          QStringLiteral("两次请求的 system 完全相同"));
    check(firstUser.contains(QStringLiteral("/tmp/project-a"))
              && secondUser.contains(QStringLiteral("/tmp/project-b")),
          QStringLiteral("易变上下文移到 user 消息后仍然完整存在"));
    check(firstUser.contains(QStringLiteral("User context (facts"))
              && firstUser.contains(QStringLiteral("machine=")),
          QStringLiteral("工程根/机器信息位于 user 消息"));
    check(firstUser.contains(QStringLiteral("EVIDENCE LEDGER")),
          QStringLiteral("证据摘要位于 user 消息，不再污染 system"));
    check(!firstSystem.contains(QStringLiteral("EVIDENCE LEDGER")),
          QStringLiteral("system 不含逐轮变化的证据摘要"));
    const int contextPos = firstUser.indexOf(QStringLiteral("User context (facts"));
    const int promptPos = firstUser.indexOf(QStringLiteral("PROMPT-A"));
    check(contextPos >= 0 && promptPos > contextPos,
          QStringLiteral("本轮 prompt 位于易变上下文之后"));

    // ---- 场景 3：未设置外部目录时回退内置文本 ----
    qunsetenv("HANDHAMMER_PROMPTS_DIR");
    PromptLibrary::reload();
    check(PromptBuilder::toolInstruction(false, false)
              .contains(QStringLiteral("You can call local read-only tools")),
          QStringLiteral("无外部目录时回退内置提示词"));

    std::printf("\nprompt_prefix_probe: %d/%d checks passed\n", g_passed, g_total);
    return g_passed == g_total ? 0 : 1;
}
