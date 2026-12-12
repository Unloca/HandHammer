// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// git_status / git_diff 专项探针：
//   1. 解析真实的 git status：修改、未跟踪、已暂存、stagedDeletes 补条目；
//   2. path 参数按相对路径前缀过滤；
//   3. 默认 diff 同时覆盖磁盘修改、未跟踪文件与 overlay（未落盘补丁）；
//   4. staged=true 只比较 index 与 HEAD，overlay 不参与；
//   5. max_bytes 截断与非 git 仓库的错误返回。

#include "GitTools.h"
#include "ToolRegistry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>
#include <utility>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const QString &what)
{
    std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", qPrintable(what));
    if (condition)
        ++g_passed;
    else
        ++g_failed;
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

bool git(const QString &root, const QStringList &arguments, QByteArray *output = nullptr)
{
    QProcess process;
    process.setWorkingDirectory(root);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(environment);
    process.start(QStringLiteral("git"), QStringList{QStringLiteral("-C"), root} + arguments);
    if (!process.waitForStarted(5000))
        return false;
    if (!process.waitForFinished(30000)) {
        process.kill();
        return false;
    }
    if (output)
        *output = process.readAllStandardOutput();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

QJsonObject entryFor(const QJsonArray &entries, const QString &path)
{
    for (const QJsonValue &value : entries) {
        const QJsonObject entry = value.toObject();
        if (entry.value(QStringLiteral("path")).toString() == path)
            return entry;
    }
    return QJsonObject();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir temp;
    if (!temp.isValid()) {
        std::printf("[FAIL] 创建临时仓库目录\n");
        return 1;
    }
    const QString root = QFileInfo(temp.path()).canonicalFilePath();

    // 初始化仓库并提交基线文件
    check(git(root, QStringList{QStringLiteral("init"), QStringLiteral("-q")}),
          QStringLiteral("git init 临时仓库"));
    check(git(root, QStringList{QStringLiteral("config"), QStringLiteral("user.email"),
                                QStringLiteral("probe@example.com")}),
          QStringLiteral("配置 user.email"));
    check(git(root, QStringList{QStringLiteral("config"), QStringLiteral("user.name"),
                                QStringLiteral("Probe")}),
          QStringLiteral("配置 user.name"));
    check(git(root, QStringList{QStringLiteral("config"), QStringLiteral("commit.gpgsign"),
                                QStringLiteral("false")}),
          QStringLiteral("关闭 commit 签名"));

    check(writeFile(QDir(root).filePath(QStringLiteral("a.cpp")),
                    "int main() {\n    return 1;\n}\n"),
          QStringLiteral("写入 a.cpp"));
    check(writeFile(QDir(root).filePath(QStringLiteral("b.md")),
                    "# b\n\noriginal\n"),
          QStringLiteral("写入 b.md"));
    check(writeFile(QDir(root).filePath(QStringLiteral("c.txt")), "one\n"),
          QStringLiteral("写入 c.txt"));
    check(writeFile(QDir(root).filePath(QStringLiteral("gone.txt")), "bye\n"),
          QStringLiteral("写入 gone.txt"));
    check(git(root, QStringList{QStringLiteral("add"), QStringLiteral("-A")}),
          QStringLiteral("git add 基线文件"));
    check(git(root, QStringList{QStringLiteral("commit"), QStringLiteral("-q"),
                                QStringLiteral("-m"), QStringLiteral("init")}),
          QStringLiteral("git commit 基线"));

    // 场景：a.cpp 磁盘改动 + overlay 新内容；c.txt 仅磁盘改动；
    // b.md 暂存修改；untracked.txt 未跟踪；gone.txt 放入 stagedDeletes。
    check(writeFile(QDir(root).filePath(QStringLiteral("a.cpp")),
                    "int main() {\n    return 2;\n}\n"),
          QStringLiteral("磁盘修改 a.cpp"));
    check(writeFile(QDir(root).filePath(QStringLiteral("c.txt")), "two\n"),
          QStringLiteral("磁盘修改 c.txt"));
    check(writeFile(QDir(root).filePath(QStringLiteral("untracked.txt")),
                    "hello untracked\n"),
          QStringLiteral("创建 untracked.txt"));
    check(writeFile(QDir(root).filePath(QStringLiteral("b.md")),
                    "# b\n\nstaged change\n"),
          QStringLiteral("修改 b.md"));
    check(git(root, QStringList{QStringLiteral("add"), QStringLiteral("b.md")}),
          QStringLiteral("暂存 b.md"));

    QHash<QString, QString> overlay;
    overlay.insert(QStringLiteral("a.cpp"),
                   QString::fromUtf8("int main() {\n    return 3; // overlay line\n}\n"));
    QSet<QString> deletes;
    deletes.insert(QStringLiteral("gone.txt"));

    GitTools::Context context;
    context.root = root;
    context.stagedOverlay = &overlay;
    context.stagedDeletes = &deletes;

    CollectingRegistry registry;
    GitTools(context).registerTools(registry);
    check(registry.tools.contains(QStringLiteral("git_status"))
              && registry.tools.contains(QStringLiteral("git_diff")),
          QStringLiteral("注册 git_status / git_diff 两个工具"));
    const SyncToolFn statusTool = registry.tools.value(QStringLiteral("git_status"));
    const SyncToolFn diffTool = registry.tools.value(QStringLiteral("git_diff"));

    // ---- git_status ----
    const QJsonObject status = statusTool(QJsonObject());
    check(status.value(QStringLiteral("ok")).toBool()
              && status.value(QStringLiteral("repo")).toBool(),
          QStringLiteral("git_status 返回仓库状态"));
    const QJsonArray entries = status.value(QStringLiteral("entries")).toArray();

    const QJsonObject aEntry = entryFor(entries, QStringLiteral("a.cpp"));
    check(!aEntry.isEmpty()
              && aEntry.value(QStringLiteral("worktree_status")).toString()
                  == QLatin1String("M"),
          QStringLiteral("a.cpp 的磁盘修改被标为 M"));
    check(aEntry.value(QStringLiteral("overlay")).toBool(),
          QStringLiteral("a.cpp 命中 overlay 标记"));

    const QJsonObject untrackedEntry = entryFor(entries, QStringLiteral("untracked.txt"));
    check(!untrackedEntry.isEmpty()
              && untrackedEntry.value(QStringLiteral("untracked")).toBool()
              && !untrackedEntry.value(QStringLiteral("staged")).toBool(),
          QStringLiteral("untracked.txt 标记为未跟踪"));

    const QJsonObject bEntry = entryFor(entries, QStringLiteral("b.md"));
    check(!bEntry.isEmpty() && bEntry.value(QStringLiteral("staged")).toBool(),
          QStringLiteral("b.md 标记为已暂存"));

    const QJsonObject goneEntry = entryFor(entries, QStringLiteral("gone.txt"));
    check(!goneEntry.isEmpty()
              && goneEntry.value(QStringLiteral("worktree_status")).toString()
                  == QLatin1String("D")
              && goneEntry.value(QStringLiteral("overlay")).toBool(),
          QStringLiteral("stagedDeletes 中的 gone.txt 补出删除条目"));

    const QJsonObject counts = status.value(QStringLiteral("counts")).toObject();
    check(counts.value(QStringLiteral("modified")).toInt() >= 2,
          QStringLiteral("counts.modified 至少包含 a.cpp 与 c.txt"));
    check(counts.value(QStringLiteral("untracked")).toInt() >= 1,
          QStringLiteral("counts.untracked 计数正确"));
    check(counts.value(QStringLiteral("deleted")).toInt() >= 1,
          QStringLiteral("counts.deleted 至少包含 gone.txt"));
    check(status.value(QStringLiteral("overlay_count")).toInt() == 2,
          QStringLiteral("overlay_count 为 2（a.cpp + gone.txt）"));

    const QJsonObject filtered = statusTool(
        QJsonObject{{QStringLiteral("path"), QStringLiteral("a.cpp")}});
    const QJsonArray filteredEntries = filtered.value(QStringLiteral("entries")).toArray();
    check(filteredEntries.size() == 1
              && entryFor(filteredEntries, QStringLiteral("a.cpp")).size() > 0,
          QStringLiteral("path 过滤只保留匹配条目"));

    // ---- git_diff 默认（磁盘改动 + 未跟踪 + overlay）----
    const QJsonObject diff = diffTool(QJsonObject());
    check(diff.value(QStringLiteral("ok")).toBool()
              && !diff.value(QStringLiteral("staged")).toBool(),
          QStringLiteral("git_diff 默认返回未暂存改动"));
    const QJsonArray diffFiles = diff.value(QStringLiteral("files")).toArray();

    const QJsonObject aDiff = entryFor(diffFiles, QStringLiteral("a.cpp"));
    check(!aDiff.isEmpty() && aDiff.value(QStringLiteral("overlay")).toBool()
              && aDiff.value(QStringLiteral("additions")).toInt() > 0,
          QStringLiteral("a.cpp 以 overlay 内容参与 diff"));

    const QJsonObject cDiff = entryFor(diffFiles, QStringLiteral("c.txt"));
    check(!cDiff.isEmpty() && !cDiff.value(QStringLiteral("overlay")).toBool(),
          QStringLiteral("c.txt 的磁盘修改出现在 diff 中"));

    const QJsonObject untrackedDiff = entryFor(diffFiles, QStringLiteral("untracked.txt"));
    check(!untrackedDiff.isEmpty()
              && untrackedDiff.value(QStringLiteral("additions")).toInt() == 1,
          QStringLiteral("未跟踪文件以新增 diff 出现"));

    const QJsonObject goneDiff = entryFor(diffFiles, QStringLiteral("gone.txt"));
    check(!goneDiff.isEmpty() && goneDiff.value(QStringLiteral("overlay")).toBool(),
          QStringLiteral("stagedDeletes 中的 gone.txt 以删除 diff 出现"));

    const QString patch = diff.value(QStringLiteral("patch")).toString();
    check(patch.contains(QStringLiteral("--- a/a.cpp")),
          QStringLiteral("patch 含 --- a/a.cpp"));
    check(patch.contains(QStringLiteral("// overlay line")),
          QStringLiteral("patch 含 overlay 新增行"));
    check(patch.contains(QStringLiteral("+++ b/untracked.txt")),
          QStringLiteral("patch 含未跟踪文件头 +++ b/untracked.txt"));

    // ---- git_diff staged=true：overlay 不参与 ----
    const QJsonObject stagedDiff =
        diffTool(QJsonObject{{QStringLiteral("staged"), true}});
    check(stagedDiff.value(QStringLiteral("ok")).toBool()
              && stagedDiff.value(QStringLiteral("staged")).toBool(),
          QStringLiteral("git_diff staged=true 正常返回"));
    const QJsonArray stagedFiles = stagedDiff.value(QStringLiteral("files")).toArray();
    const QJsonObject bStaged = entryFor(stagedFiles, QStringLiteral("b.md"));
    check(!bStaged.isEmpty() && !bStaged.value(QStringLiteral("overlay")).toBool(),
          QStringLiteral("staged diff 含 b.md 且非 overlay"));
    bool anyOverlay = false;
    for (const QJsonValue &value : stagedFiles) {
        if (value.toObject().value(QStringLiteral("overlay")).toBool())
            anyOverlay = true;
    }
    check(!anyOverlay, QStringLiteral("staged=true 时没有任何 overlay 文件"));
    check(!stagedDiff.value(QStringLiteral("patch")).toString().contains(
              QStringLiteral("// overlay line")),
          QStringLiteral("staged diff 不含 overlay 新增行"));

    // ---- max_bytes 截断 ----
    const QJsonObject smallDiff =
        diffTool(QJsonObject{{QStringLiteral("max_bytes"), 8}});
    check(smallDiff.value(QStringLiteral("truncated")).toBool(),
          QStringLiteral("max_bytes 很小时 truncated=true"));
    check(smallDiff.value(QStringLiteral("bytes")).toInt() <= 8,
          QStringLiteral("bytes 不超过 max_bytes"));

    // ---- 非 git 目录 ----
    QTemporaryDir plain;
    GitTools::Context plainContext;
    plainContext.root = QFileInfo(plain.path()).canonicalFilePath();
    CollectingRegistry plainRegistry;
    GitTools(plainContext).registerTools(plainRegistry);
    const QJsonObject plainStatus =
        plainRegistry.tools.value(QStringLiteral("git_status"))(QJsonObject());
    check(!plainStatus.value(QStringLiteral("ok")).toBool()
              && plainStatus.value(QStringLiteral("error")).toString()
                  == QLatin1String("not a git repository"),
          QStringLiteral("非 git 目录的 git_status 返回错误"));
    const QJsonObject plainDiff =
        plainRegistry.tools.value(QStringLiteral("git_diff"))(QJsonObject());
    check(!plainDiff.value(QStringLiteral("ok")).toBool()
              && plainDiff.value(QStringLiteral("error")).toString()
                  == QLatin1String("not a git repository"),
          QStringLiteral("非 git 目录的 git_diff 返回错误"));

    const int total = g_passed + g_failed;
    std::printf("\n%s: %d/%d passed\n", g_failed == 0 ? "PASS" : "FAIL", g_passed, total);
    return g_failed == 0 ? 0 : 1;
}
