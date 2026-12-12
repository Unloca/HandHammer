// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// C4-1 patch 后自动轻量校验专项探针：
//   1. 只对 C/C++ 目标后缀启用；
//   2. 校验通过时不改动 apply_patch 结果（不追加消息、不增轮次）；
//   3. 语法失败时追加 file:line 结构化诊断与"无需全量构建"提示；
//   4. 编译器基础设施不可用时标记 verify_skipped，不阻断补丁；
//   5. Diagnostics::check 能对暂存（尚未落盘）内容做校验；
//   6. RunRecord 的三个校验指标可落盘往返。

#include "Diagnostics.h"
#include "PatchVerify.h"
#include "RunStore.h"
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

bool writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

QJsonObject patchResult()
{
    return QJsonObject{{QStringLiteral("applied"), true},
                       {QStringLiteral("staged"), true},
                       {QStringLiteral("path"), QStringLiteral("src/sample.cpp")},
                       {QStringLiteral("note"), QStringLiteral("staged note")}};
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // 1. 后缀判定
    check(PatchVerify::isCppSource(QStringLiteral("src/a.c")), QStringLiteral(".c 需要校验"));
    check(PatchVerify::isCppSource(QStringLiteral("src/a.cc")), QStringLiteral(".cc 需要校验"));
    check(PatchVerify::isCppSource(QStringLiteral("src/a.cpp")), QStringLiteral(".cpp 需要校验"));
    check(PatchVerify::isCppSource(QStringLiteral("src/a.h")), QStringLiteral(".h 需要校验"));
    check(!PatchVerify::isCppSource(QStringLiteral("README.md")), QStringLiteral(".md 不校验"));
    check(!PatchVerify::isCppSource(QStringLiteral("data.json")), QStringLiteral(".json 不校验"));

    // 2. 校验通过：结果原样返回，不追加任何校验字段
    {
        const QJsonObject merged = PatchVerify::mergeResult(
            QStringLiteral("src/sample.cpp"),
            QJsonObject{{QStringLiteral("ok"), true},
                        {QStringLiteral("diagnostics"), QString()}},
            patchResult());
        check(!merged.contains(QStringLiteral("verify_ok"))
                  && !merged.contains(QStringLiteral("verify_skipped")),
              QStringLiteral("校验通过不追加消息"));
        check(merged.value(QStringLiteral("note")).toString() == QLatin1String("staged note"),
              QStringLiteral("校验通过保留原有 staged 提示"));
    }

    // 3. 语法失败：结构化 file:line + 错误码 + 提示
    {
        const QString diagnostics =
            QStringLiteral("src/sample.cpp:3:5: error: expected ';' before '}' token\n"
                           "src/sample.cpp:7:1: fatal error: 'foo.h' file not found\n"
                           "src/sample.cpp:9:2: warning: unused variable [-Wunused-variable]\n");
        const QJsonObject merged = PatchVerify::mergeResult(
            QStringLiteral("src/sample.cpp"),
            QJsonObject{{QStringLiteral("ok"), false},
                        {QStringLiteral("diagnostics"), diagnostics}},
            patchResult());
        const QJsonArray errors = merged.value(QStringLiteral("verify_errors")).toArray();
        check(merged.value(QStringLiteral("verify_ok")).toBool() == false,
              QStringLiteral("语法失败标记 verify_ok=false"));
        check(errors.size() == 2, QStringLiteral("只收集 error/fatal，warning 不计入（= %1）")
                                      .arg(errors.size()));
        if (errors.size() == 2) {
            const QJsonObject first = errors.at(0).toObject();
            check(first.value(QStringLiteral("file")).toString()
                      == QLatin1String("src/sample.cpp")
                      && first.value(QStringLiteral("line")).toInt() == 3
                      && first.value(QStringLiteral("column")).toInt() == 5,
                  QStringLiteral("诊断带 file:line:column"));
            const QJsonObject second = errors.at(1).toObject();
            check(second.value(QStringLiteral("severity")).toString()
                      == QLatin1String("fatal error"),
                  QStringLiteral("fatal error 被识别"));
        }
        check(merged.value(QStringLiteral("verify_diagnostics")).toString().contains(
                  QStringLiteral("expected")),
              QStringLiteral("回填前几行诊断"));
        check(merged.value(QStringLiteral("note")).toString().contains(
                  QStringLiteral("do not run a full build")),
              QStringLiteral("提示无需全量构建"));
    }

    // 4. 基础设施不可用：标记跳过，不判定补丁失败
    {
        const QJsonObject merged = PatchVerify::mergeResult(
            QStringLiteral("src/sample.cpp"),
            QJsonObject{{QStringLiteral("error"),
                         QStringLiteral("no C/C++ compiler found")}},
            patchResult());
        check(merged.value(QStringLiteral("verify_skipped")).toBool()
                  && !merged.contains(QStringLiteral("verify_ok")),
              QStringLiteral("没有编译器时标记 verify_skipped"));
        check(merged.value(QStringLiteral("applied")).toBool(),
              QStringLiteral("基础设施不可用不阻断补丁"));
    }

    // 5. 真实 Diagnostics::check：磁盘是干净版本，暂存里是坏版本
    QTemporaryDir temp;
    check(temp.isValid(), QStringLiteral("创建临时工程"));
    if (temp.isValid()) {
        const QString root = QFileInfo(temp.path()).canonicalFilePath();
        const QString source = QDir(root).filePath(QStringLiteral("sample.cpp"));
        const QByteArray clean = "int add(int a, int b) { return a + b; }\n";
        const QByteArray broken =
            "int add(int a, int b) { return a + b; }\n"
            "int broken( { return 1; }\n";
        check(writeFile(source, clean), QStringLiteral("写入磁盘干净版本"));

        QHash<QString, QString> overlay;
        overlay.insert(QStringLiteral("sample.cpp"), QString::fromUtf8(broken));
        Diagnostics::Context context;
        context.root = root;
        context.stagedOverlay = &overlay;

        const QJsonObject staged = Diagnostics(context).check(QStringLiteral("sample.cpp"));
        check(!staged.value(QStringLiteral("ok")).toBool()
                  && staged.value(QStringLiteral("source")).toString()
                         == QLatin1String("staged"),
              QStringLiteral("暂存坏版本被检出且标记为 staged"));
        const QJsonObject merged = PatchVerify::mergeResult(
            QStringLiteral("sample.cpp"), staged, patchResult());
        check(merged.value(QStringLiteral("verify_ok")).toBool() == false
                  && !merged.value(QStringLiteral("verify_errors")).toArray().isEmpty(),
              QStringLiteral("真实编译器诊断进入 verify_errors"));

        overlay.insert(QStringLiteral("sample.cpp"), QString::fromUtf8(clean));
        const QJsonObject cleanStaged = Diagnostics(context).check(QStringLiteral("sample.cpp"));
        check(cleanStaged.value(QStringLiteral("ok")).toBool(),
              QStringLiteral("暂存干净版本校验通过"));
    }

    // 6. RunStore：校验指标落盘往返
    {
        QTemporaryDir storeDir;
        check(storeDir.isValid(), QStringLiteral("创建 run store 目录"));
        if (storeDir.isValid()) {
            RunStore store(QFileInfo(storeDir.path()).canonicalFilePath());
            RunRecord record;
            record.runId = QStringLiteral("run-verify-metrics");
            record.status = QStringLiteral("finished");
            record.patchVerifyCalls = 7;
            record.patchVerifyFailures = 3;
            record.patchVerifyFixes = 2;
            QString error;
            check(store.save(record, &error), QStringLiteral("保存 run 快照：%1").arg(error));

            RunRecord loaded;
            check(store.load(record.runId, &loaded, &error),
                  QStringLiteral("读取 run 快照：%1").arg(error));
            check(loaded.patchVerifyCalls == 7 && loaded.patchVerifyFailures == 3
                      && loaded.patchVerifyFixes == 2,
                  QStringLiteral("校验指标落盘往返一致（= %1/%2/%3）")
                      .arg(loaded.patchVerifyCalls)
                      .arg(loaded.patchVerifyFailures)
                      .arg(loaded.patchVerifyFixes));
        }
    }

    std::printf("%s\n", g_failures == 0 ? "RESULT: PASS" : "RESULT: FAIL");
    return g_failures == 0 ? 0 : 1;
}
