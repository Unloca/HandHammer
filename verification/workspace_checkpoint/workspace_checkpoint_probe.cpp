// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P2-5 专项探针：工作区级 checkpoint。
//   1. git 仓库里 create 快照（含未跟踪文件），list() 能读回 label；
//   2. 改动工作区后 restore：已跟踪/未跟踪文件都回到快照状态，
//      快照之后新出现的未跟踪文件被删除，.gitignore 忽略的文件保留；
//   3. 非 git 目录改用目录后端：建点/列表/恢复、排除目录与 .handhammer 不受影响、
//      符号链接与可执行位恢复、期间新建文件被删除；
//   4. 目录后端保留策略：超过 30 条时淘汰最旧快照；
//   5. 外部命令后端（与 OpenAI 后端一致）在每轮请求前也会自动建点。

#include "AiController.h"
#include "ExternalCommandProvider.h"
#include "OpenAiCompatProvider.h"
#include "WorkspaceCheckpoint.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QThread>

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

// 检查点在工作线程创建：等待回调把结果送回主线程，再断言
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

bool runGit(const QString &root, const QStringList &args, QString *error)
{
    QProcess process;
    process.setProgram(QStringLiteral("git"));
    QStringList arguments{QStringLiteral("-C"), root};
    arguments += args;
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(env);

    process.start();
    if (!process.waitForStarted(5000)) {
        if (error)
            *error = QStringLiteral("无法启动 git");
        return false;
    }
    if (!process.waitForFinished(30000)) {
        process.kill();
        process.waitForFinished(3000);
        if (error)
            *error = QStringLiteral("git 超时：") + args.join(QLatin1Char(' '));
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error)
            *error = QString::fromUtf8(process.readAllStandardError()).trimmed();
        return false;
    }
    return true;
}

bool writeFile(const QString &root, const QString &name, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(QDir(root).absoluteFilePath(name)).absolutePath());
    QFile file(QDir(root).absoluteFilePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

QByteArray readFile(const QString &root, const QString &name)
{
    QFile file(QDir(root).absoluteFilePath(name));
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
}

bool exists(const QString &root, const QString &name)
{
    return QFileInfo::exists(QDir(root).absoluteFilePath(name));
}

QString absolute(const QString &root, const QString &name)
{
    return QDir(root).absoluteFilePath(name);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QTemporaryDir repoDir;
    check(repoDir.isValid(), QStringLiteral("创建临时 git 仓库目录"));
    const QString root = repoDir.path();
    QString error;

    check(runGit(root, {QStringLiteral("init"), QStringLiteral("-q")}, &error),
          QStringLiteral("git init"));
    check(runGit(root,
                 {QStringLiteral("config"), QStringLiteral("user.email"),
                  QStringLiteral("probe@example.com")},
                 &error),
          QStringLiteral("配置 user.email"));
    check(runGit(root,
                 {QStringLiteral("config"), QStringLiteral("user.name"),
                  QStringLiteral("HandHammer Probe")},
                 &error),
          QStringLiteral("配置 user.name"));

    check(writeFile(root, QStringLiteral("base.txt"), QByteArrayLiteral("base\n")),
          QStringLiteral("写入 base.txt"));
    check(writeFile(root, QStringLiteral("tracked.txt"), QByteArrayLiteral("v0\n")),
          QStringLiteral("写入 tracked.txt"));
    check(runGit(root, {QStringLiteral("add"), QStringLiteral("-A")}, &error),
          QStringLiteral("git add 初始文件"));
    check(runGit(root,
                 {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"),
                  QStringLiteral("base")},
                 &error),
          QStringLiteral("git commit 初始提交"));

    // 场景 1：修改已跟踪文件 + 新增未跟踪文件 + .gitignore 忽略文件后创建快照
    writeFile(root, QStringLiteral("tracked.txt"), QByteArrayLiteral("round-1 tracked\n"));
    writeFile(root, QStringLiteral("untracked1.txt"), QByteArrayLiteral("round-1 untracked\n"));
    writeFile(root, QStringLiteral(".gitignore"), QByteArrayLiteral("ignored.txt\n"));
    writeFile(root, QStringLiteral("ignored.txt"), QByteArrayLiteral("ignored\n"));

    WorkspaceCheckpoint checkpoint(root);
    check(checkpoint.isAvailable(), QStringLiteral("临时仓库 isAvailable() 为真"));

    error.clear();
    const QString id = checkpoint.create(QStringLiteral("round-1"), &error);
    check(!id.isEmpty(),
          QStringLiteral("create(round-1) 返回非空 id（%1）")
              .arg(error.isEmpty() ? QStringLiteral("ok") : error));

    error.clear();
    const QVector<WorkspaceCheckpoint::Entry> entries = checkpoint.list(&error);
    check(entries.size() >= 1,
          QStringLiteral("list() 至少返回 1 条（%1）")
              .arg(error.isEmpty() ? QStringLiteral("ok") : error));
    bool labelMatched = false;
    for (const WorkspaceCheckpoint::Entry &entry : entries) {
        if (entry.id == id && entry.label == QLatin1String("round-1")
            && entry.commit.size() == 40) {
            labelMatched = true;
            break;
        }
    }
    check(labelMatched, QStringLiteral("list() 中该快照的 label 为 round-1 且 commit 为 40 位"));

    // 场景 2：大幅改动工作区后回滚
    writeFile(root, QStringLiteral("tracked.txt"), QByteArrayLiteral("round-2 tracked\n"));
    writeFile(root, QStringLiteral("untracked2.txt"), QByteArrayLiteral("round-2 new\n"));
    QFile::remove(QDir(root).absoluteFilePath(QStringLiteral("base.txt")));
    writeFile(root, QStringLiteral("untracked1.txt"), QByteArrayLiteral("round-2 untracked\n"));

    error.clear();
    check(checkpoint.restore(id, &error),
          QStringLiteral("restore(%1) 成功（%2）")
              .arg(id, error.isEmpty() ? QStringLiteral("ok") : error));

    check(readFile(root, QStringLiteral("tracked.txt")) == QByteArrayLiteral("round-1 tracked\n"),
          QStringLiteral("tracked.txt 恢复为快照时内容"));
    check(exists(root, QStringLiteral("base.txt"))
              && readFile(root, QStringLiteral("base.txt")) == QByteArrayLiteral("base\n"),
          QStringLiteral("base.txt 被恢复"));
    check(readFile(root, QStringLiteral("untracked1.txt"))
              == QByteArrayLiteral("round-1 untracked\n"),
          QStringLiteral("untracked1.txt 恢复为快照时内容"));
    check(!exists(root, QStringLiteral("untracked2.txt")),
          QStringLiteral("untracked2.txt 被删除"));
    check(exists(root, QStringLiteral("ignored.txt")),
          QStringLiteral("ignored.txt 仍存在（未被 clean 删除）"));

    // 场景 3：非 git 目录使用目录后端
    QTemporaryDir plainDir;
    check(plainDir.isValid(), QStringLiteral("创建非 git 临时目录"));
    const QString plainRoot = plainDir.path();

    writeFile(plainRoot, QStringLiteral("a.txt"), QByteArrayLiteral("a0\n"));
    writeFile(plainRoot, QStringLiteral("keep.txt"), QByteArrayLiteral("keep\n"));
    writeFile(plainRoot, QStringLiteral("run.sh"), QByteArrayLiteral("#!/bin/sh\nexit 0\n"));
    const QFileDevice::Permissions executable =
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
        | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther
        | QFileDevice::ExeOther;
    check(QFile::setPermissions(absolute(plainRoot, QStringLiteral("run.sh")), executable),
          QStringLiteral("给 run.sh 加可执行位"));
    check(QFile::link(absolute(plainRoot, QStringLiteral("a.txt")),
                      absolute(plainRoot, QStringLiteral("link.txt"))),
          QStringLiteral("创建指向 a.txt 的符号链接"));

    writeFile(plainRoot, QStringLiteral("build/out.o"), QByteArrayLiteral("build-0"));
    writeFile(plainRoot, QStringLiteral("node_modules/pkg/index.js"),
              QByteArrayLiteral("module-0"));
    writeFile(plainRoot, QStringLiteral(".handhammer/sessions.json"), QByteArrayLiteral("[]"));

    WorkspaceCheckpoint plainCheckpoint(plainRoot);
    check(plainCheckpoint.isAvailable(), QStringLiteral("非 git 目录 isAvailable() 为真"));

    QString plainError;
    const QString plainId = plainCheckpoint.create(QStringLiteral("plain-1"), &plainError);
    check(!plainId.isEmpty(),
          QStringLiteral("非 git 目录 create 返回非空 id（%1）")
              .arg(plainError.isEmpty() ? QStringLiteral("ok") : plainError));

    bool plainListed = false;
    for (const WorkspaceCheckpoint::Entry &entry : plainCheckpoint.list(nullptr)) {
        if (entry.id == plainId && entry.label == QLatin1String("plain-1")) {
            plainListed = true;
            break;
        }
    }
    check(plainListed, QStringLiteral("目录后端的 list() 能读回快照与 label"));

    // 大幅改动：改内容、删文件、加文件、动排除目录与 .handhammer、改权限
    writeFile(plainRoot, QStringLiteral("a.txt"), QByteArrayLiteral("a1\n"));
    QFile::remove(absolute(plainRoot, QStringLiteral("keep.txt")));
    writeFile(plainRoot, QStringLiteral("new.txt"), QByteArrayLiteral("new\n"));
    writeFile(plainRoot, QStringLiteral("build/out.o"), QByteArrayLiteral("build-1"));
    writeFile(plainRoot, QStringLiteral("node_modules/pkg/index.js"),
              QByteArrayLiteral("module-1"));
    writeFile(plainRoot, QStringLiteral(".handhammer/sessions.json"), QByteArrayLiteral("[1]"));
    QFile::setPermissions(absolute(plainRoot, QStringLiteral("run.sh")),
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner
                              | QFileDevice::ReadGroup | QFileDevice::ReadOther);

    plainError.clear();
    check(plainCheckpoint.restore(plainId, &plainError),
          QStringLiteral("非 git 目录 restore 成功（%1）")
              .arg(plainError.isEmpty() ? QStringLiteral("ok") : plainError));

    check(readFile(plainRoot, QStringLiteral("a.txt")) == QByteArrayLiteral("a0\n"),
          QStringLiteral("非 git 恢复：a.txt 回到快照内容"));
    check(exists(plainRoot, QStringLiteral("keep.txt"))
              && readFile(plainRoot, QStringLiteral("keep.txt")) == QByteArrayLiteral("keep\n"),
          QStringLiteral("非 git 恢复：删除的 keep.txt 被找回"));
    check(!exists(plainRoot, QStringLiteral("new.txt")),
          QStringLiteral("非 git 恢复：快照后新建的 new.txt 被删除"));
    check(readFile(plainRoot, QStringLiteral("build/out.o")) == QByteArrayLiteral("build-1"),
          QStringLiteral("非 git 恢复：build/ 排除目录内容保持原样"));
    check(readFile(plainRoot, QStringLiteral("node_modules/pkg/index.js"))
              == QByteArrayLiteral("module-1"),
          QStringLiteral("非 git 恢复：node_modules/ 排除目录内容保持原样"));
    check(readFile(plainRoot, QStringLiteral(".handhammer/sessions.json"))
              == QByteArrayLiteral("[1]"),
          QStringLiteral("非 git 恢复：.handhammer 内的会话文件未被回滚"));

    const QFileInfo linkInfo(absolute(plainRoot, QStringLiteral("link.txt")));
    check(linkInfo.isSymLink(), QStringLiteral("非 git 恢复：符号链接被重建"));
    check(linkInfo.isSymLink()
              && linkInfo.symLinkTarget() == absolute(plainRoot, QStringLiteral("a.txt")),
          QStringLiteral("非 git 恢复：符号链接目标正确"));
    const QFileInfo runInfo(absolute(plainRoot, QStringLiteral("run.sh")));
    check(runInfo.permissions().testFlag(QFileDevice::ExeOwner),
          QStringLiteral("非 git 恢复：可执行位被恢复"));

    // 场景 4：目录后端保留策略（30 条上限）
    bool retentionCreated = true;
    QString lastRetentionId;
    for (int i = 0; i < 32; ++i) {
        QString createError;
        lastRetentionId =
            plainCheckpoint.create(QStringLiteral("retention-%1").arg(i), &createError);
        if (lastRetentionId.isEmpty())
            retentionCreated = false;
        // 拉开创建时间，避免同毫秒下按 id 排序导致「最新一条」不确定
        QThread::msleep(3);
    }
    check(retentionCreated, QStringLiteral("连续创建 32 条目录检查点均成功"));
    const QVector<WorkspaceCheckpoint::Entry> retained = plainCheckpoint.list(nullptr);
    check(retained.size() == 30,
          QStringLiteral("目录后端只保留最近 30 条（实际 %1）").arg(retained.size()));
    bool newestListed = false;
    for (const WorkspaceCheckpoint::Entry &entry : retained) {
        if (entry.id == lastRetentionId) {
            newestListed = true;
            break;
        }
    }
    check(newestListed, QStringLiteral("保留策略淘汰最旧快照、保留最新一条"));

    // 场景 5：外部命令后端也必须建点，不能因为后端不是 OpenAI 就跳过
    AiController controller;
    controller.setBackend(QStringLiteral("external"));
    controller.setProjectRoot(root);
    ExternalCommandProvider::Config config;
    config.command = QStringLiteral("true");
    config.requestMode = QStringLiteral("plain");
    controller.externalProvider()->setConfig(config);

    QString capturedId;
    AiEditHost host;
    host.checkpointCreated = [&capturedId](const QString &checkpointId) {
        capturedId = checkpointId;
    };
    controller.setEditHost(host);

    AiRequestInput input;
    input.prompt = QStringLiteral("external backend checkpoint probe");
    check(controller.sendInput(input), QStringLiteral("外部命令后端 sendInput 受理"));
    // 建点在工作线程：sendInput 返回时请求应处于准备态，尚未开始跑后端
    check(controller.isRunning(), QStringLiteral("建点期间 isRunning() 为真（可停止）"));
    check(waitUntil([&capturedId]() { return !capturedId.isEmpty(); }, 30000),
          QStringLiteral("外部命令后端请求前也自动创建了检查点"));
    controller.shutdown();

    error.clear();
    bool externalCheckpointListed = false;
    for (const WorkspaceCheckpoint::Entry &entry : WorkspaceCheckpoint(root).list(&error)) {
        if (entry.id == capturedId) {
            externalCheckpointListed = true;
            break;
        }
    }
    check(externalCheckpointListed,
          QStringLiteral("外部命令后端的检查点可从 refs 中列出（%1）")
              .arg(error.isEmpty() ? QStringLiteral("ok") : error));

    // 场景 6：能力声明。外部命令后端仍是每请求建点；工具模式的自研循环由 Provider
    // 自己管理，AiController 不得再重复建点。
    ExternalCommandProvider external;
    const AiCapabilities externalCaps = external.capabilities();
    check(externalCaps.checkpoint == AiCapabilities::Checkpoint::PerRequest,
          QStringLiteral("能力声明：外部命令后端每请求建点"));
    check(!externalCaps.inProcessTools && !externalCaps.suspendResume,
          QStringLiteral("能力声明：外部命令后端没有进程内工具与挂起恢复"));

    // traecli 默认权限是 workspace-write（可改工作区），不能因为没勾「关闭沙箱」
    // 就跳过建点；只有显式只读档才跳过。
    ExternalCommandProvider traecliDefault;
    ExternalCommandProvider::Config traecliConfig;
    traecliConfig.command = QStringLiteral("traecli exec --color never -");
    traecliConfig.requestMode = QStringLiteral("traecli");
    traecliDefault.setConfig(traecliConfig);
    check(traecliDefault.capabilities().writesWorkspace,
          QStringLiteral("能力声明：traecli 默认 workspace-write 可写工作区，必须建点"));

    traecliConfig.sandboxMode = ExternalCommandProvider::Config::SandboxMode::ReadOnly;
    traecliDefault.setConfig(traecliConfig);
    check(!traecliDefault.capabilities().writesWorkspace,
          QStringLiteral("能力声明：traecli 只读档不建点"));

    traecliConfig.sandboxMode = ExternalCommandProvider::Config::SandboxMode::WorkspaceWrite;
    traecliConfig.command = QStringLiteral("traecli exec -s read-only -");
    traecliDefault.setConfig(traecliConfig);
    check(!traecliDefault.capabilities().writesWorkspace,
          QStringLiteral("能力声明：命令行显式 -s read-only 优先于配置档位"));

    AiController selfManaged;
    selfManaged.setProjectRoot(root);
    selfManaged.setBackend(QStringLiteral("openai"));
    OpenAiCompatProvider::Config httpConfig;
    // 连接必失败的本机端口：只要证明 Controller 没有进入建点准备态即可，不真正跑模型。
    httpConfig.baseUrl = QStringLiteral("https://127.0.0.1:1/v1");
    httpConfig.enableTools = true;
    httpConfig.allowEdits = true;
    httpConfig.stream = false;
    httpConfig.timeoutSec = 2;
    httpConfig.maxRetries = 0;
    selfManaged.httpProvider()->setConfig(httpConfig);
    // 探针不落真实快照：确认建点时机完全由能力声明控制，而不是被 Provider 顺带触发。
    selfManaged.httpProvider()->setWorkspaceCheckpointEnabled(false);

    QString selfManagedCheckpoint;
    bool enteredControllerCheckpoint = false;
    bool requestFailed = false;
    AiEditHost selfManagedHost;
    selfManagedHost.checkpointCreated = [&selfManagedCheckpoint](const QString &checkpointId) {
        selfManagedCheckpoint = checkpointId;
    };
    selfManagedHost.busyStatus = [&enteredControllerCheckpoint](const QString &message) {
        if (message.contains(QStringLiteral("checkpoint")))
            enteredControllerCheckpoint = true;
    };
    selfManaged.setEditHost(selfManagedHost);
    QObject::connect(selfManaged.httpProvider(), &AiProvider::failed, &app,
                     [&requestFailed](const QString &) { requestFailed = true; });

    AiRequestInput selfManagedInput;
    selfManagedInput.prompt = QStringLiteral("self-managed checkpoint probe");
    check(selfManaged.sendInput(selfManagedInput),
          QStringLiteral("自研循环工具模式 sendInput 受理"));
    check(waitUntil([&requestFailed]() { return requestFailed; }, 15000),
          QStringLiteral("自研循环失败路径正常收尾"));
    check(!enteredControllerCheckpoint,
          QStringLiteral("自研循环不再进入 Controller 的建点准备态"));
    check(selfManagedCheckpoint.isEmpty(),
          QStringLiteral("自研循环不经过 Controller 每请求建点"));
    selfManaged.shutdown();

    // 场景 7：开启 Provider 自管建点后，工具模式在启动 AgentLoop 之前先落一个快照。
    // 用必失败的端点验证「建点 → 启动运行」的顺序，不依赖真实模型。
    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config providerConfig;
    providerConfig.baseUrl = QStringLiteral("https://127.0.0.1:1/v1");
    providerConfig.enableTools = true;
    providerConfig.allowEdits = true;
    providerConfig.stream = false;
    providerConfig.timeoutSec = 2;
    providerConfig.maxRetries = 0;
    provider.setConfig(providerConfig);
    provider.setWorkspaceCheckpointEnabled(true);

    QString providerCheckpoint;
    bool providerFailed = false;
    QObject::connect(&provider, &AiProvider::checkpointCreated, &app,
                     [&providerCheckpoint](const QString &checkpointId) {
                         providerCheckpoint = checkpointId;
                     });
    QObject::connect(&provider, &AiProvider::failed, &app,
                     [&providerFailed](const QString &) { providerFailed = true; });

    AiRequest providerRequest;
    providerRequest.prompt = QStringLiteral("provider checkpoint probe");
    providerRequest.projectRoot = root;
    provider.send(providerRequest);
    check(waitUntil([&providerCheckpoint, &providerFailed]() {
              return !providerCheckpoint.isEmpty() && providerFailed;
          }, 30000),
          QStringLiteral("自研循环：建点完成并进入运行（失败路径）"));

    bool providerCheckpointListed = false;
    for (const WorkspaceCheckpoint::Entry &entry : WorkspaceCheckpoint(root).list(&error)) {
        if (entry.id == providerCheckpoint) {
            providerCheckpointListed = true;
            break;
        }
    }
    check(providerCheckpointListed,
          QStringLiteral("自研循环：Provider 自建的检查点已落盘并可列出"));
    provider.shutdown();

    qInfo().noquote() << QStringLiteral("workspace_checkpoint_probe: %1/%2 passed")
                             .arg(g_passed)
                             .arg(g_passed + g_failed);
    return g_failed == 0 ? 0 : 1;
}
