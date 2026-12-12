// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// diagnostics 工具专项探针：
//   1. compile_commands.json 命中时，干净文件返回 ok，语法错误文件返回诊断
//   2. 暂存内容优先：磁盘还是旧版本时，能对暂存的新内容做语法检查
//   3. 没有 compile_commands.json 时退回通用参数，仍能工作
//   4. 越界/缺失路径直接报错，临时文件不会留在工程里

#include "BuildProbe.h"
#include "Diagnostics.h"
#include "ToolRegistry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QTemporaryDir>

#include <cstdio>
#include <utility>

namespace {

int g_failures = 0;

void check(bool condition, const QString &what)
{
    std::printf("%s %s\n", condition ? "PASS" : "FAIL", qPrintable(what));
    if (!condition)
        ++g_failures;
}

class CollectingRegistry : public ToolRegistry
{
public:
    QHash<QString, SyncToolFn> tools;

    void addTool(const ToolSpec &spec, SyncToolFn fn) override
    {
        tools.insert(spec.name, std::move(fn));
    }
};

bool writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

bool hasDiagnosticsTempFile(const QString &dir)
{
    const QStringList entries =
        QDir(dir).entryList(QStringList{QStringLiteral(".handhammer-diag-*")}, QDir::Files);
    return !entries.isEmpty();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir temp;
    if (!temp.isValid()) {
        std::printf("FAIL cannot create temporary directory\n");
        return 1;
    }
    const QString root = QFileInfo(temp.path()).canonicalFilePath();
    const QString source = QDir(root).filePath(QStringLiteral("sample.cpp"));

    const QByteArray clean = "int add(int a, int b) { return a + b; }\n";
    const QByteArray broken =
        "int add(int a, int b) { return a + b; }\n"
        "int broken( { return 1; }\n";
    check(writeFile(source, clean), QStringLiteral("写入干净源文件"));

    const QJsonArray folder{
        QJsonObject{
            {QStringLiteral("directory"), root},
            {QStringLiteral("file"), QStringLiteral("sample.cpp")},
            {QStringLiteral("arguments"),
             QJsonArray{QStringLiteral("/usr/bin/g++"), QStringLiteral("-std=c++17"),
                        QStringLiteral("-I"), root, QStringLiteral("-c"),
                        QStringLiteral("sample.cpp"), QStringLiteral("-o"),
                        QStringLiteral("sample.o")}}},
    };
    check(writeFile(QDir(root).filePath(QStringLiteral("compile_commands.json")),
                    QJsonDocument(folder).toJson()),
          QStringLiteral("写入 compile_commands.json"));

    Diagnostics::Context context;
    context.root = root;

    CollectingRegistry registry;
    Diagnostics(context).registerTools(registry);
    check(registry.tools.contains(QStringLiteral("diagnostics")),
          QStringLiteral("注册 diagnostics 工具"));
    const SyncToolFn tool = registry.tools.value(QStringLiteral("diagnostics"));

    const QJsonObject cleanResult =
        tool(QJsonObject{{QStringLiteral("path"), QStringLiteral("sample.cpp")}});
    check(cleanResult.value(QStringLiteral("ok")).toBool(),
          QStringLiteral("干净文件语法检查通过：%1")
              .arg(cleanResult.value(QStringLiteral("diagnostics")).toString()));
    check(cleanResult.value(QStringLiteral("compile_commands")).toBool(),
          QStringLiteral("干净文件命中了 compile_commands.json"));

    check(writeFile(source, broken), QStringLiteral("写入语法错误版本"));
    const QJsonObject brokenResult =
        tool(QJsonObject{{QStringLiteral("path"), QStringLiteral("sample.cpp")}});
    check(!brokenResult.value(QStringLiteral("ok")).toBool(),
          QStringLiteral("语法错误文件检查失败"));
    check(!brokenResult.value(QStringLiteral("diagnostics")).toString().trimmed().isEmpty(),
          QStringLiteral("语法错误返回了诊断文本"));

    // 磁盘恢复干净，暂存里放坏版本：结果必须来自暂存，且临时文件被清理
    check(writeFile(source, clean), QStringLiteral("磁盘恢复干净版本"));
    QHash<QString, QString> overlay;
    overlay.insert(QStringLiteral("sample.cpp"), QString::fromUtf8(broken));
    context.stagedOverlay = &overlay;
    CollectingRegistry stagedRegistry;
    Diagnostics(context).registerTools(stagedRegistry);
    const QJsonObject stagedResult =
        stagedRegistry.tools.value(QStringLiteral("diagnostics"))(
            QJsonObject{{QStringLiteral("path"), QStringLiteral("sample.cpp")}});
    check(!stagedResult.value(QStringLiteral("ok")).toBool(),
          QStringLiteral("暂存的坏版本被检出"));
    check(stagedResult.value(QStringLiteral("source")).toString() == QLatin1String("staged"),
          QStringLiteral("结果标记为 staged"));
    check(stagedResult.value(QStringLiteral("diagnostics"))
              .toString()
              .contains(QStringLiteral("sample.cpp")),
          QStringLiteral("诊断里的临时路径被替换回工程相对路径"));
    check(!hasDiagnosticsTempFile(root), QStringLiteral("暂存检查的临时文件已清理"));

    // 没有 compile_commands.json：退回通用参数，干净文件仍应通过
    QFile::remove(QDir(root).filePath(QStringLiteral("compile_commands.json")));
    const QJsonObject fallbackResult =
        tool(QJsonObject{{QStringLiteral("path"), QStringLiteral("sample.cpp")}});
    check(fallbackResult.value(QStringLiteral("ok")).toBool(),
          QStringLiteral("无 compile_commands.json 时退回通用参数并检查通过"));
    check(!fallbackResult.value(QStringLiteral("compile_commands")).toBool(),
          QStringLiteral("fallback 标记为未使用 compile_commands"));

    const QJsonObject missing =
        tool(QJsonObject{{QStringLiteral("path"), QStringLiteral("no_such_file.cpp")}});
    check(!missing.value(QStringLiteral("ok")).toBool()
              && !missing.value(QStringLiteral("diagnostics")).toString().isEmpty(),
          QStringLiteral("不存在的文件返回编译诊断而不是崩溃"));

    const QJsonObject outside =
        tool(QJsonObject{{QStringLiteral("path"), QStringLiteral("../escape.cpp")}});
    check(outside.contains(QStringLiteral("error")),
          QStringLiteral("越界路径被拒绝"));

    std::printf("%s\n", g_failures == 0 ? "RESULT: PASS" : "RESULT: FAIL");
    return g_failures == 0 ? 0 : 1;
}
