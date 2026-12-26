// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// 暂存 / 同轮提交（commit_edits）链路的端到端验证。
//
// 与 agent_loop_probe 的区别：这里挂的是真实的 OpenAiCompatProvider 工具集，
// 所以 apply_patch / read_file / run_build / commit_edits 走的是产品代码本身，
// 断言穿过 AgentLoop 的多轮循环，而不是各自单测里的替身：
//   1. 暂存期 read_file 返回暂存内容且 pending=true；
//   2. 暂存期 run_build 被拒绝，提示指向 commit_edits（不吐出编译输出）；
//   3. 同轮提交后 run_build 编译的确实是新代码（用 #error 探针证明）；
//   4. 提交后继续 apply_patch：回答结束时只再弹一次批量确认；
//   5. 提交后被 length 截断：已提交的保留，未提交的丢弃；
//   6. 提交写入失败：暂存不丢、错误回填模型。
//
// 用法：由 agent_loop_probe 调用 runStagedToolScenarios(baseUrl)。

#include "AiProvider.h"
#include "AiSessionStore.h"
#include "CommandAllowList.h"
#include "EditProposal.h"
#include "OpenAiCompatProvider.h"
#include "RunStore.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

#include <functional>
#include <memory>

namespace {

int gStagedFailures = 0;

void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    out.flush();
    if (!ok)
        ++gStagedFailures;
}

void writeFile(const QString &absolute, const QString &content)
{
    QDir().mkpath(QFileInfo(absolute).absolutePath());
    QFile file(absolute);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(content.toUtf8());
}

QString readFile(const QString &absolute)
{
    QFile file(absolute);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

// 提交确认框的应答方式：应用 / 用户拒绝 / 写入失败
enum class CommitMode { Accept, Decline, FailWrite };

struct StagedRun
{
    QString root;   // 临时工程目录，供调用方核对落盘结果
    QString text;   // 累积的正文
    QString error;  // failed() 的内容
    bool finished = false;
    int commitRequests = 0;    // commitApprovalRequested 次数
    int commandApprovals = 0;  // commandApprovalRequested 次数（应恒为 0：build 会话预放行）
    int proposalsCount = 0;    // editsProposed 次数（回答结束时的批量确认）
    int proposalEdits = 0;     // 最后一次 editsProposed 里的改动数
    QStringList proposalPaths;
    QStringList proposalContents;
    QStringList notices;
    RunRecord record; // finished 后落盘的运行快照（含语义重复/覆盖复用度量）
    // 持有临时工程目录：调用方要在 runScenario 返回后核对磁盘内容，
    // 若只用局部 QTemporaryDir，返回时目录会被自动删除，落盘断言必然失败。
    std::unique_ptr<QTemporaryDir> dir;
};

bool configureFixture(const QString &root, QString *error);
void seedMainSource(const QString &root);

// 驱动一次完整回答：真实 provider + mock 服务 + 按 mode 应答提交确认。
// configureBuild 为 true 时先在临时工程里执行一次 cmake 配置，
// 因为 run_build 只调用 `cmake --build`，不会自动 configure。
StagedRun runScenario(const QString &baseUrl, const QString &scenario,
                      const std::function<void(const QString &root)> &seed, CommitMode mode,
                      int waitMs = 90000, bool configureBuild = false,
                      int totalTimeoutMs = 0, int contextTokens = 32768)
{
    StagedRun run;
    run.dir = std::make_unique<QTemporaryDir>();
    if (!run.dir->isValid()) {
        run.error = QStringLiteral("无法创建临时工程目录");
        return run;
    }
    const QString root = QFileInfo(run.dir->path()).canonicalFilePath();
    run.root = root;
    if (seed)
        seed(root);
    if (configureBuild) {
        QString error;
        if (!configureFixture(root, &error)) {
            run.error = QStringLiteral("无法配置 CMake 工程：%1").arg(error);
            return run;
        }
    }

    // 命令放行清单：run_build / run_tests 会先做会话预放行，这里不该再弹确认框
    CommandAllowList allowList;
    allowList.setProjectRoot(root);

    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl + QLatin1Char('/') + scenario + QStringLiteral("/v1");
    config.apiKey = QStringLiteral("test-key");
    config.model = QStringLiteral("mock-model");
    config.stream = false;
    config.enableTools = true;
    config.allowEdits = true;
    config.allowCommands = true;
    config.maxRetries = 0;
    config.maxToolRounds = 12;
    config.timeoutSec = 30;
    config.contextTokens = contextTokens;
    provider.setConfig(config);
    provider.setCommandAllowList(&allowList);
    if (totalTimeoutMs > 0)
        provider.setTotalTimeoutForTesting(totalTimeoutMs);

    QEventLoop loop;
    QObject::connect(&provider, &AiProvider::chunk, &loop,
                     [&run](const QString &text) { run.text += text; });
    QObject::connect(&provider, &AiProvider::notice, &loop,
                     [&run](const QString &message) { run.notices << message; });
    QObject::connect(&provider, &AiProvider::editsProposed, &loop,
                     [&run](const QVector<EditProposal> &edits) {
                         ++run.proposalsCount;
                         run.proposalEdits = edits.size();
                         run.proposalPaths.clear();
                         run.proposalContents.clear();
                         for (const EditProposal &edit : edits) {
                             run.proposalPaths << edit.path;
                             run.proposalContents << edit.content;
                         }
                     });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&run, &loop]() {
        run.finished = true;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop,
                     [&run, &loop](const QString &message) {
                         run.error = message;
                         loop.quit();
                     });

    // 同轮提交确认：与 MainWindow 一样走排队连接，避免在工具回调栈里再进下一轮
    QObject::connect(
        &provider, &OpenAiCompatProvider::commitApprovalRequested, &loop,
        [&run, &provider, mode, root](const QVector<EditProposal> &edits, const QString &,
                                      const QString &) {
            ++run.commitRequests;
            if (mode == CommitMode::Decline) {
                provider.resolveCommit(false, QStringLiteral("probe: user declined"));
                return;
            }
            if (mode == CommitMode::FailWrite) {
                provider.resolveCommit(false, QStringLiteral("probe: disk write failed"));
                return;
            }
            // 应用：等价于 AiController::applyEditsSync 落盘成功
            int added = 0;
            int removed = 0;
            QString error;
            for (const EditProposal &edit : edits) {
                const QString absolute = QDir(root).absoluteFilePath(edit.path);
                writeFile(absolute, edit.content);
                if (readFile(absolute) != edit.content) {
                    error = QStringLiteral("probe: write failed");
                    break;
                }
                ++added;
            }
            provider.resolveCommit(error.isEmpty(), error, added, removed);
        },
        Qt::QueuedConnection);

    QObject::connect(
        &provider, &OpenAiCompatProvider::commandApprovalRequested, &loop,
        [&run, &provider](const QString &, const QString &, const QString &, int, const QString &,
                          const QString &) {
            ++run.commandApprovals;
            provider.resolveCommand(true); // 兜底：真被问到时也放行，避免整条链路卡死
        },
        Qt::QueuedConnection);

    AiRequest request;
    request.prompt = QStringLiteral("probe");
    request.projectRoot = root;
    QTimer::singleShot(waitMs, &loop, &QEventLoop::quit);

    provider.send(request);
    loop.exec();
    run.record = provider.lastRunRecord();
    provider.cancel(); // 超时兜底：别让命令行进程留在后台
    return run;
}

// 跨回答证据摘要：第一次回答读文件，第二次回答应直接出现在 system 提示里，
// 且明确标注该文件未变化，模型无需再调用 read_file。
struct EvidenceRun
{
    QString root;
    QString firstText;
    QString secondText;
    QString error;
    int finished = 0;
    std::unique_ptr<QTemporaryDir> dir;
};

EvidenceRun runEvidenceScenario(const QString &baseUrl)
{
    EvidenceRun run;
    run.dir = std::make_unique<QTemporaryDir>();
    if (!run.dir->isValid()) {
        run.error = QStringLiteral("无法创建临时工程目录");
        return run;
    }
    run.root = QFileInfo(run.dir->path()).canonicalFilePath();
    seedMainSource(run.root);

    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl + QStringLiteral("/tool-evidence/v1");
    config.apiKey = QStringLiteral("test-key");
    config.model = QStringLiteral("mock-model");
    config.stream = false;
    config.enableTools = true;
    config.allowEdits = false;
    config.allowCommands = false;
    config.maxRetries = 0;
    config.maxToolRounds = 8;
    config.timeoutSec = 30;
    config.contextTokens = 32768;
    provider.setConfig(config);

    QEventLoop loop;
    QObject::connect(&provider, &AiProvider::chunk, &loop, [&run](const QString &text) {
        if (run.finished == 0)
            run.firstText += text;
        else
            run.secondText += text;
    });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&run, &loop]() {
        ++run.finished;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop,
                     [&run, &loop](const QString &message) {
                         run.error = message;
                         loop.quit();
                     });
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);

    AiRequest first;
    first.prompt = QStringLiteral("first");
    first.projectRoot = run.root;
    provider.send(first);
    loop.exec();
    if (!run.error.isEmpty() || run.finished != 1)
        return run;

    AiRequest second;
    second.prompt = QStringLiteral("second");
    second.projectRoot = run.root;
    second.history = QVector<AiHistoryEntry>{
        {QStringLiteral("user"), QStringLiteral("first"), QString(), {}},
        {QStringLiteral("assistant"), run.firstText, QString(), {}}};
    provider.send(second);
    loop.exec();
    provider.cancel();
    return run;
}

// T5：跨回答读覆盖。第一次回答读文件后把状态序列化；用全新 Provider 只凭
// 会话状态重建，第二次读取必须返回短桩；force=true 带理由取回正文并计入
// reread_ratio，缺理由则直接拒绝。最后验证状态能经 AiSessionStore 落盘往返。
struct CoverageRun
{
    QString root;
    QVector<QString> texts;
    QString error;
    int finished = 0;
    std::unique_ptr<QTemporaryDir> dir;
};

CoverageRun runReadCoverageScenario(const QString &baseUrl)
{
    CoverageRun run;
    run.dir = std::make_unique<QTemporaryDir>();
    if (!run.dir->isValid()) {
        run.error = QStringLiteral("无法创建临时工程目录");
        return run;
    }
    run.root = QFileInfo(run.dir->path()).canonicalFilePath();
    seedMainSource(run.root);

    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl + QStringLiteral("/tool-read-coverage/v1");
    config.apiKey = QStringLiteral("test-key");
    config.model = QStringLiteral("mock-model");
    config.stream = false;
    config.enableTools = true;
    config.allowEdits = false;
    config.allowCommands = false;
    config.maxRetries = 0;
    config.maxToolRounds = 8;
    config.timeoutSec = 30;
    config.contextTokens = 32768;

    auto sendOnce = [&run](OpenAiCompatProvider &provider, const AiRequest &request) {
        run.texts.append(QString());
        QEventLoop loop;
        bool done = false;
        const auto chunkConn = QObject::connect(
            &provider, &AiProvider::chunk, &loop,
            [&run](const QString &text) { run.texts.last() += text; });
        const auto finishedConn = QObject::connect(
            &provider, &AiProvider::finished, &loop,
            [&run, &loop, &done]() {
                ++run.finished;
                done = true;
                loop.quit();
            });
        const auto failedConn = QObject::connect(
            &provider, &AiProvider::failed, &loop,
            [&run, &loop, &done](const QString &message) {
                run.error = message;
                done = true;
                loop.quit();
            });
        QTimer::singleShot(60000, &loop, &QEventLoop::quit);
        provider.send(request);
        if (!done)
            loop.exec();
        QObject::disconnect(chunkConn);
        QObject::disconnect(finishedConn);
        QObject::disconnect(failedConn);
    };

    QVector<AiHistoryEntry> history;
    auto buildRequest = [&run, &history](const QString &prompt) {
        AiRequest request;
        request.prompt = prompt;
        request.projectRoot = run.root;
        request.history = history;
        return request;
    };
    auto remember = [&run, &history](const QString &prompt) {
        history.append({QStringLiteral("user"), prompt, QString(), {}});
        history.append({QStringLiteral("assistant"), run.texts.last(), QString(), {}});
    };

    // 第一次回答：真实读磁盘，产生读覆盖与证据。
    OpenAiCompatProvider first;
    first.setConfig(config);
    first.setSessionContext(QStringLiteral("coverage-session"), QString());
    sendOnce(first, buildRequest(QStringLiteral("first")));
    remember(QStringLiteral("first"));
    const QString state = first.toolStateJson();
    check(!state.isEmpty() && state.contains(QLatin1String("read_coverage"))
              && state.contains(QLatin1String("src/app.c")),
          QStringLiteral("读覆盖：第一次回答后状态可序列化（%1 字节）").arg(state.size()));
    first.cancel();

    // 模拟重启：全新 Provider 只注入会话里落盘的状态。
    OpenAiCompatProvider second;
    second.setConfig(config);
    second.setSessionContext(QStringLiteral("coverage-session"), state);
    sendOnce(second, buildRequest(QStringLiteral("second")));
    remember(QStringLiteral("second"));
    check(run.texts.at(1).trimmed() == QLatin1String("COVERAGE_STUB_OK"),
          QStringLiteral("读覆盖：第二次回答对已读未变化区间返回短桩（= %1）")
              .arg(run.texts.at(1).trimmed()));
    check(second.lastReadStats().totalBytes == 0,
          QStringLiteral("读覆盖：短桩不下发正文字节（= %1）")
              .arg(second.lastReadStats().totalBytes));

    // 第三次：force=true + 理由，必须取回正文并计入 reread_ratio。
    AiRequest forced = buildRequest(QStringLiteral("third"));
    sendOnce(second, forced);
    remember(QStringLiteral("third"));
    check(run.texts.at(2).trimmed() == QLatin1String("COVERAGE_FORCE_OK"),
          QStringLiteral("读覆盖：force 带理由可取回正文（= %1）")
              .arg(run.texts.at(2).trimmed()));
    const ReadStats forcedStats = second.lastReadStats();
    check(forcedStats.forceReasons.contains(
              QStringLiteral("need exact lines to build a patch")),
          QStringLiteral("读覆盖：force 理由被记录（= %1 条）")
              .arg(forcedStats.forceReasons.size()));
    check(forcedStats.totalBytes > 0 && forcedStats.rereadBytes == forcedStats.totalBytes
              && second.lastRereadRatio() > 0.99,
          QStringLiteral("读覆盖：强制复读计入 reread_ratio（= %1 / %2）")
              .arg(forcedStats.rereadBytes)
              .arg(forcedStats.totalBytes));

    // 第四次：force 但缺理由，必须拒绝且不产生字节。
    sendOnce(second, buildRequest(QStringLiteral("fourth")));
    check(run.texts.at(3).trimmed() == QLatin1String("COVERAGE_REASON_OK"),
          QStringLiteral("读覆盖：force 缺理由被拒绝（= %1）")
              .arg(run.texts.at(3).trimmed()));
    check(second.lastReadStats().totalBytes == 0,
          QStringLiteral("读覆盖：被拒绝的 force 不产生读取字节"));

    // 会话落盘往返：工具状态写进 ai_sessions.json 后重新载入仍等价。
    AiSessionStore store;
    const QString sessionPath =
        run.root + QStringLiteral("/.handhammer/probe_sessions.json");
    store.setFilePath(sessionPath);
    store.load();
    store.setCurrentToolState(state);
    store.save();
    AiSessionStore reloaded;
    reloaded.setFilePath(sessionPath);
    reloaded.load();
    check(QJsonDocument::fromJson(reloaded.currentToolState().toUtf8()).object()
              == QJsonDocument::fromJson(state.toUtf8()).object(),
          QStringLiteral("读覆盖：工具状态随会话落盘并可原样载入"));

    second.cancel();
    return run;
}

// 用 CMake 配置一个最小 C 工程，供 run_build 真正编译
bool configureFixture(const QString &root, QString *error)
{
    QProcess process;
    process.setWorkingDirectory(root);
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.start(QStringLiteral(HANDHAMMER_CMAKE_COMMAND),
                  QStringList{QStringLiteral("-S"), root, QStringLiteral("-B"),
                              root + QStringLiteral("/build")});
    if (!process.waitForStarted(15000)) {
        *error = QStringLiteral("cmake 无法启动");
        return false;
    }
    if (!process.waitForFinished(180000)) {
        *error = QStringLiteral("cmake 配置超时");
        process.kill();
        return false;
    }
    if (process.exitCode() != 0) {
        *error = QString::fromLocal8Bit(process.readAllStandardError()).simplified();
        return false;
    }
    return true;
}

// 触发 length 截断的场景要求暂存里仍有未提交的改动，用于证明「已提交的留下、未提交的丢弃」
void seedMainSource(const QString &root)
{
    writeFile(root + QStringLiteral("/src/app.c"),
              QStringLiteral("int main(void)\n{\n    return 0;\n}\n"));
    writeFile(root + QStringLiteral("/src/extra.c"),
              QStringLiteral("int extra(void) { return 0; }\n"));
}

// 语义重复/覆盖复用场景的 git fixture：先提交基线，再改工作区制造完整 diff。
void seedGitDiffFixture(const QString &root)
{
    QStringList lines;
    for (int i = 1; i <= 30; ++i)
        lines << QStringLiteral("line %1").arg(i);
    lines[9] = QStringLiteral("repeatmark base");
    writeFile(root + QStringLiteral("/notes.txt"), lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
    const auto git = [&root](const QStringList &args) {
        QProcess process;
        process.setWorkingDirectory(root);
        process.start(QStringLiteral("git"), args);
        process.waitForFinished(15000);
    };
    git(QStringList{QStringLiteral("init"), QStringLiteral("-q")});
    git(QStringList{QStringLiteral("-c"), QStringLiteral("user.email=probe@example.com"),
                    QStringLiteral("-c"), QStringLiteral("user.name=Probe"),
                    QStringLiteral("add"), QStringLiteral("notes.txt")});
    git(QStringList{QStringLiteral("-c"), QStringLiteral("user.email=probe@example.com"),
                    QStringLiteral("-c"), QStringLiteral("user.name=Probe"),
                    QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"),
                    QStringLiteral("base")});
    lines[9] = QStringLiteral("repeatmark changed");
    lines[15] = QStringLiteral("line 16 changed for diff budget");
    writeFile(root + QStringLiteral("/notes.txt"), lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
}

bool anyNoticeContains(const StagedRun &run, const QString &needle)
{
    for (const QString &notice : run.notices) {
        if (notice.contains(needle))
            return true;
    }
    return false;
}

// Provider 级挂起→恢复：首次运行在总时长到点前暂存一笔补丁并挂起，
// 然后从 run 快照恢复，验证历史续上、证据与暂存补丁都恢复，
// 且未确认的补丁不会因为恢复后正常结束就落盘。
void checkProviderResumeScenario(const QString &baseUrl)
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        check(false, QStringLiteral("provider 恢复：无法创建临时工程目录"));
        return;
    }
    const QString root = QFileInfo(dir.path()).canonicalFilePath();
    seedMainSource(root);

    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl + QStringLiteral("/tool-resume-staged/v1");
    config.apiKey = QStringLiteral("test-key");
    config.model = QStringLiteral("mock-model");
    config.stream = false;
    config.enableTools = true;
    config.allowEdits = true;
    config.allowCommands = true;
    config.maxRetries = 0;
    config.maxToolRounds = 12;
    config.timeoutSec = 30;
    config.contextTokens = 32768;
    provider.setConfig(config);
    // 压到 1 秒：mock 在第三轮拖慢 2 秒，确保活跃时长在请求在途时到点
    provider.setTotalTimeoutForTesting(1000);

    QString text;
    QString error;
    int finishedCount = 0;
    int proposalsCount = 0;
    QStringList proposalPaths;
    QStringList notices;

    QEventLoop loop;
    QObject::connect(&provider, &AiProvider::chunk, &loop,
                     [&text](const QString &chunk) { text += chunk; });
    QObject::connect(&provider, &AiProvider::notice, &loop,
                     [&notices](const QString &message) { notices << message; });
    QObject::connect(&provider, &AiProvider::editsProposed, &loop,
                     [&proposalsCount, &proposalPaths](const QVector<EditProposal> &edits) {
                         ++proposalsCount;
                         proposalPaths.clear();
                         for (const EditProposal &edit : edits)
                             proposalPaths << edit.path;
                     });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&finishedCount, &loop]() {
        ++finishedCount;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop,
                     [&error, &loop](const QString &message) {
                         error = message;
                         loop.quit();
                     });

    auto waitFinished = [&loop](int waitMs) {
        QTimer::singleShot(waitMs, &loop, &QEventLoop::quit);
        loop.exec();
    };
    // 最近一次落盘的 run 快照（按修改时间取第一个）
    auto latestRun = [&root]() -> QJsonObject {
        const QFileInfoList files =
            QDir(root + QStringLiteral("/.handhammer/runs"))
                .entryInfoList(QStringList() << QStringLiteral("*.json"), QDir::Files, QDir::Time);
        if (files.isEmpty())
            return QJsonObject();
        QFile file(files.first().absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    };

    AiRequest request;
    request.prompt = QStringLiteral("PROVIDER_RESUME_BASE");
    request.projectRoot = root;

    provider.send(request);
    waitFinished(30000);
    check(finishedCount == 1 && error.isEmpty(),
          QStringLiteral("provider 恢复：首次运行按超时收尾（= %1）")
              .arg(error.isEmpty() ? QStringLiteral("finished") : error));

    const QJsonObject suspended = latestRun();
    check(suspended.value(QStringLiteral("status")).toString() == QLatin1String("suspended"),
          QStringLiteral("provider 恢复：首次运行落盘为 suspended（= %1）")
              .arg(suspended.value(QStringLiteral("status")).toString()));
    check(suspended.value(QStringLiteral("schema")).toInt() == RunStore::kSchemaVersion,
          QStringLiteral("provider 恢复：快照带 schema 版本（= %1）")
              .arg(suspended.value(QStringLiteral("schema")).toInt()));
    const QString runId = suspended.value(QStringLiteral("run_id")).toString();
    check(!suspended.value(QStringLiteral("pending_patches")).toArray().isEmpty(),
          QStringLiteral("provider 恢复：挂起快照保留了暂存补丁"));
    check(!suspended.value(QStringLiteral("evidence")).toArray().isEmpty(),
          QStringLiteral("provider 恢复：挂起快照保留了证据台账"));

    RunStore store(root);
    QVector<RunRecord> resumable;
    check(store.list(&resumable, true), QStringLiteral("RunStore 列表：读取可继续运行"));
    check(resumable.size() == 1 && resumable.first().runId == runId,
          QStringLiteral("RunStore 列表：挂起 run 可被发现（= %1 条）")
              .arg(resumable.size()));
    check(store.filePath(QStringLiteral("../escape")).isEmpty(),
          QStringLiteral("RunStore 校验：拒绝带路径分隔符的 run_id"));

    // RunStore 往返：逐轮 token 明细随快照落盘并能读回
    {
        QTemporaryDir roundDir;
        RunStore roundStore(roundDir.path());
        RunRecord record;
        record.runId = QStringLiteral("round-usage-roundtrip");
        record.projectRoot = roundDir.path();
        record.status = QStringLiteral("suspended");
        record.startedAt = QDateTime::currentDateTimeUtc();
        record.updatedAt = record.startedAt;
        record.roundUsage = QJsonArray{
            QJsonObject{{QStringLiteral("round"), 1},
                        {QStringLiteral("prompt_tokens"), 1200},
                        {QStringLiteral("completion_tokens"), 34}}};
        record.promptTokens = 2000;
        record.cachedTokens = 1500;
        QString roundError;
        check(roundStore.save(record, &roundError),
              QStringLiteral("RunStore 往返：保存逐轮明细（%1）").arg(roundError));
        RunRecord loaded;
        check(roundStore.load(record.runId, &loaded),
              QStringLiteral("RunStore 往返：读回逐轮明细"));
        check(loaded.roundUsage.size() == 1
                  && loaded.roundUsage.first().toObject()
                             .value(QStringLiteral("prompt_tokens"))
                             .toInt()
                         == 1200,
              QStringLiteral("RunStore 往返：逐轮 prompt_tokens 保持一致（= %1 条）")
                  .arg(loaded.roundUsage.size()));
        check(loaded.cachedTokens == 1500,
              QStringLiteral("RunStore 往返：缓存命中 token 保持一致（= %1）")
                  .arg(loaded.cachedTokens));
        QFile snapshot(roundStore.filePath(record.runId));
        check(snapshot.open(QIODevice::ReadOnly),
              QStringLiteral("RunStore 往返：快照文件可读取"));
        const QJsonObject saved =
            QJsonDocument::fromJson(snapshot.readAll()).object();
        check(qAbs(saved.value(QStringLiteral("cache_hit_pct")).toDouble() - 75.0) < 0.01,
              QStringLiteral("RunStore 往返：cache_hit_pct 按 1500/2000 派生（= %1）")
                  .arg(saved.value(QStringLiteral("cache_hit_pct")).toDouble()));
    }

    // 模拟进程被 kill：先彻底停掉旧 Provider，再用全新实例只凭磁盘快照恢复。
    provider.cancel();
    provider.shutdown();

    OpenAiCompatProvider resumedProvider;
    resumedProvider.setConfig(config);
    resumedProvider.setTotalTimeoutForTesting(30000);
    QObject::connect(&resumedProvider, &AiProvider::chunk, &loop,
                     [&text](const QString &chunk) { text += chunk; });
    QObject::connect(&resumedProvider, &AiProvider::notice, &loop,
                     [&notices](const QString &message) { notices << message; });
    QObject::connect(&resumedProvider, &AiProvider::editsProposed, &loop,
                     [&proposalsCount, &proposalPaths](const QVector<EditProposal> &edits) {
                         ++proposalsCount;
                         proposalPaths.clear();
                         for (const EditProposal &edit : edits)
                             proposalPaths << edit.path;
                     });
    QObject::connect(&resumedProvider, &AiProvider::finished, &loop,
                     [&finishedCount, &loop]() {
                         ++finishedCount;
                         loop.quit();
                     });
    QObject::connect(&resumedProvider, &AiProvider::failed, &loop,
                     [&error, &loop](const QString &message) {
                         error = message;
                         loop.quit();
                     });

    text.clear();
    error.clear();
    finishedCount = 0;
    QString resumeError;
    check(resumedProvider.resumeRun(request, runId, &resumeError),
          QStringLiteral("provider 恢复：新实例 resumeRun 接受快照（%1）").arg(resumeError));
    waitFinished(30000);

    check(finishedCount == 1 && error.isEmpty(),
          QStringLiteral("provider 恢复：续跑正常结束（= %1）")
              .arg(error.isEmpty() ? QStringLiteral("finished") : error));
    check(text.trimmed() == QLatin1String("PROVIDER_RESUME_OK"),
          QStringLiteral("provider 恢复：续跑后仍能读到恢复的暂存补丁（= %1）").arg(text.trimmed()));
    check(proposalsCount == 1
              && proposalPaths == QStringList{QStringLiteral("src/app.c")},
          QStringLiteral("provider 恢复：正常结束会重新确认恢复的暂存补丁（= %1 次 / %2）")
              .arg(proposalsCount)
              .arg(proposalPaths.join(QStringLiteral(", "))));
    check(!readFile(root + QStringLiteral("/src/app.c"))
               .contains(QStringLiteral("PROVIDER_RESUME_MARK")),
          QStringLiteral("provider 恢复：未经确认的暂存补丁不会落盘"));

    const QJsonObject resumed = latestRun();
    check(resumed.value(QStringLiteral("parent_run_id")).toString() == runId,
          QStringLiteral("provider 恢复：续跑快照记录了 parent_run_id"));
    check(resumed.value(QStringLiteral("status")).toString() == QLatin1String("finished"),
          QStringLiteral("provider 恢复：续跑快照状态为 finished（= %1）")
              .arg(resumed.value(QStringLiteral("status")).toString()));

    // 保留策略：终态记录按数量上限清理，挂起/运行中的记录必须保留下来。
    const int pruned = store.prune(0, 0);
    check(pruned >= 1, QStringLiteral("RunStore 清理：终态记录被移除（= %1 条）").arg(pruned));
    QVector<RunRecord> remaining;
    const bool listed = store.list(&remaining, true);
    check(listed && remaining.size() == 1 && remaining.first().runId == runId,
          QStringLiteral("RunStore 清理：挂起 run 保留（= %1 条）").arg(remaining.size()));

    provider.cancel();
}

} // namespace

// 返回失败项数，由 agent_loop_probe 汇总
int runStagedToolScenarios(const QString &baseUrl)
{
    QTextStream out(stdout);
    out << QStringLiteral("\n暂存 / 同轮提交（commit_edits）端到端\n");
    out.flush();

    // 场景 1：暂存 → 读暂存 → run_build 被拒 → 同轮提交 → 读磁盘
    {
        const StagedRun run = runScenario(baseUrl, QStringLiteral("tool-staged"), seedMainSource,
                                          CommitMode::Accept);
        // 暂存内容与拒绝文案都由 mock 侧对着真实工具结果判定，这里只核对判定串
        check(run.finished && run.error.isEmpty(), QStringLiteral("暂存链路：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("STAGED_OK"),
              QStringLiteral("暂存链路：暂存读/拒绝构建/同轮提交均符合预期（= %1）")
                  .arg(run.text.trimmed()));
        check(run.commitRequests == 1,
              QStringLiteral("暂存链路：只弹一次提交确认（= %1）").arg(run.commitRequests));
        check(run.commandApprovals == 0,
              QStringLiteral("暂存链路：run_build 走会话预放行，没有弹命令确认（= %1）")
                  .arg(run.commandApprovals));
        check(run.proposalsCount == 0,
              QStringLiteral("暂存链路：已提交的改动不会在回答结束时再确认一遍（= %1）")
                  .arg(run.proposalsCount));
        check(readFile(run.root + QStringLiteral("/src/app.c")).contains(QStringLiteral("STAGED_MARK")),
              QStringLiteral("暂存链路：提交后磁盘上确实是新内容"));
    }

    // 场景 2：提交后继续打补丁 —— 回答结束时只再弹一次批量确认
    {
        const StagedRun run = runScenario(baseUrl, QStringLiteral("tool-after-commit"),
                                          seedMainSource, CommitMode::Accept);
        check(run.finished && run.error.isEmpty(), QStringLiteral("提交后再改：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("AFTER_COMMIT_OK"),
              QStringLiteral("提交后再改：两次 apply_patch 都是暂存语义（= %1）")
                  .arg(run.text.trimmed()));
        check(run.commitRequests == 1,
              QStringLiteral("提交后再改：提交确认仍只有一次（= %1）").arg(run.commitRequests));
        check(run.proposalsCount == 1 && run.proposalEdits == 1,
              QStringLiteral("提交后再改：回答结束只弹一次批量确认且只含后一批（= %1 次 / %2 项）")
                  .arg(run.proposalsCount)
                  .arg(run.proposalEdits));
        check(run.proposalPaths == QStringList{QStringLiteral("src/extra.c")},
              QStringLiteral("提交后再改：批量确认里只剩已提交之外的文件（= %1）")
                  .arg(run.proposalPaths.join(QStringLiteral(", "))));
        check(readFile(run.root + QStringLiteral("/src/app.c"))
                  .contains(QStringLiteral("FIRST_BATCH")),
              QStringLiteral("提交后再改：已提交的那一批在磁盘上"));
        check(!readFile(run.root + QStringLiteral("/src/extra.c"))
                   .contains(QStringLiteral("return 7")),
              QStringLiteral("提交后再改：第二批仍只是暂存，未确认前不落盘"));
    }

    // 场景 3：提交后立刻 run_build，必须编译到新代码（§11.5-1 的真实断言）
    {
        const StagedRun run = runScenario(baseUrl, QStringLiteral("tool-commit-build"),
                                          [](const QString &root) {
            writeFile(root + QStringLiteral("/CMakeLists.txt"),
                      QStringLiteral("cmake_minimum_required(VERSION 3.10)\n"
                                     "project(staged_fixture C)\n"
                                     "add_executable(staged_fixture main.c)\n"));
            writeFile(root + QStringLiteral("/main.c"),
                      QStringLiteral("int main(void) { return 0; }\n"));
        }, CommitMode::Accept, 90000, true);
        check(run.finished && run.error.isEmpty(), QStringLiteral("提交后构建：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("COMMIT_BUILD_OK"),
              QStringLiteral("提交后构建：run_build 编译到了新代码（= %1）").arg(run.text.trimmed()));
        check(run.commitRequests == 1,
              QStringLiteral("提交后构建：只弹一次提交确认（= %1）").arg(run.commitRequests));
        check(run.commandApprovals == 0,
              QStringLiteral("提交后构建：run_build 没有弹命令确认（= %1）")
                  .arg(run.commandApprovals));
        check(readFile(run.root + QStringLiteral("/main.c"))
                  .contains(QStringLiteral("STAGED_BUILD_MARK")),
              QStringLiteral("提交后构建：main.c 上的 #error 探针确实已落盘"));
    }

    // 场景 4：提交后被 length 截断 —— 已提交的保留，未提交的丢弃并提示
    {
        StagedRun run = runScenario(baseUrl, QStringLiteral("tool-commit-trunc"), seedMainSource,
                                    CommitMode::Accept);
        // 这里不断言最终正文：截断后的收尾由 AgentLoop 的重试逻辑决定，
        // 关键是「落盘了什么」与「丢了什么」。
        check(run.finished, QStringLiteral("提交后截断：请求正常结束（= %1）")
                                .arg(run.error.isEmpty() ? QStringLiteral("finished")
                                                         : run.error));
        check(run.commitRequests == 1,
              QStringLiteral("提交后截断：提交确认只弹一次（= %1）").arg(run.commitRequests));
        check(anyNoticeContains(run, QStringLiteral("truncated")),
              QStringLiteral("提交后截断：给出了截断提示（= %1）")
                  .arg(run.notices.join(QStringLiteral(" | "))));
        check(run.proposalsCount == 0,
              QStringLiteral("提交后截断：未提交的暂存被丢弃，没有残留批量确认（= %1）")
                  .arg(run.proposalsCount));
        const QString app = readFile(run.root + QStringLiteral("/src/app.c"));
        const QString extra = readFile(run.root + QStringLiteral("/src/extra.c"));
        check(app.contains(QStringLiteral("KEPT_MARK")),
              QStringLiteral("提交后截断：截断前已提交的改动保留在磁盘上"));
        check(!extra.contains(QStringLiteral("DROPPED_MARK")),
              QStringLiteral("提交后截断：截断前未提交的暂存没有落盘"));
    }

    // 场景 5：提交写入失败 —— 暂存不丢，错误回给模型，回答结束仍会批量确认
    {
        const StagedRun run = runScenario(baseUrl, QStringLiteral("tool-commit-fail"),
                                          seedMainSource, CommitMode::FailWrite);
        check(run.finished && run.error.isEmpty(), QStringLiteral("提交失败：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("COMMIT_FAIL_OK"),
              QStringLiteral("提交失败：错误回填给模型且标记了 staged（= %1）")
                  .arg(run.text.trimmed()));
        check(run.commitRequests == 1,
              QStringLiteral("提交失败：提交确认只弹一次（= %1）").arg(run.commitRequests));
        check(run.proposalsCount == 1 && run.proposalPaths == QStringList{QStringLiteral("src/app.c")},
              QStringLiteral("提交失败：暂存没丢，回答结束仍会批量确认（= %1 次 / %2）")
                  .arg(run.proposalsCount)
                  .arg(run.proposalPaths.join(QStringLiteral(", "))));
        check(!readFile(run.root + QStringLiteral("/src/app.c"))
                   .contains(QStringLiteral("KEPT_AFTER_FAIL")),
              QStringLiteral("提交失败：未经确认的暂存不会自己落到磁盘上"));
    }

    // 场景 6：跨回答证据摘要 —— 第二个回答的 system 提示列出上次读过且未变化的文件
    {
        const EvidenceRun run = runEvidenceScenario(baseUrl);
        check(run.finished == 2 && run.error.isEmpty(),
              QStringLiteral("证据摘要：两次回答都正常结束（= %1 次 / %2）")
                  .arg(run.finished)
                  .arg(run.error.isEmpty() ? QStringLiteral("finished") : run.error));
        check(run.firstText.trimmed() == QLatin1String("FIRST_DONE"),
              QStringLiteral("证据摘要：第一次回答完成文件读取（= %1）")
                  .arg(run.firstText.trimmed()));
        check(run.secondText.trimmed() == QLatin1String("LEDGER_OK"),
              QStringLiteral("证据摘要：第二个回答看到「src/app.c 未变化」并直接复用（= %1）")
                  .arg(run.secondText.trimmed()));
    }

    // 场景 6b：跨回答读覆盖 —— 短桩、force 理由、reread_ratio、会话落盘
    {
        const CoverageRun run = runReadCoverageScenario(baseUrl);
        check(run.finished == 4 && run.error.isEmpty(),
              QStringLiteral("读覆盖：四次回答都正常结束（= %1 次 / %2）")
                  .arg(run.finished)
                  .arg(run.error.isEmpty() ? QStringLiteral("finished") : run.error));
    }

    // 场景 7：run_tests 的构建目录校验与 0 套测试判定
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-run-tests"),
            [](const QString &root) {
                writeFile(root + QStringLiteral("/CMakeLists.txt"),
                          QStringLiteral("cmake_minimum_required(VERSION 3.10)\n"
                                         "project(run_tests_fixture C)\n"
                                         "enable_testing()\n"
                                         "add_executable(run_tests_fixture main.c)\n"));
                writeFile(root + QStringLiteral("/main.c"),
                          QStringLiteral("int main(void) { return 0; }\n"));
            },
            CommitMode::Accept, 90000, true);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("run_tests：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("RUN_TESTS_OK"),
              QStringLiteral("run_tests：不存在的目录报错、0 套测试不算通过（= %1）")
                  .arg(run.text.trimmed()));
        check(run.commandApprovals == 0,
              QStringLiteral("run_tests：走会话预放行，没有弹命令确认（= %1）")
                  .arg(run.commandApprovals));
    }

    // 场景 8：workdir 三类错误 + list_files 文件/目录分流
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-path-errors"),
            [](const QString &root) {
                writeFile(root + QStringLiteral("/README.md"), QStringLiteral("# fixture\n"));
                writeFile(root + QStringLiteral("/build/.keep"), QString());
                writeFile(root + QStringLiteral("/src/main.c"),
                          QStringLiteral("int main(void) { return 0; }\n"));
            },
            CommitMode::Accept, 90000, false);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("路径错误：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("PATH_ERRORS_OK"),
              QStringLiteral("路径错误：workdir 分流与 list_files 目录模式（= %1）")
                  .arg(run.text.trimmed()));
        check(run.commandApprovals == 0,
              QStringLiteral("路径错误：无效 workdir 不弹命令确认（= %1）")
                  .arg(run.commandApprovals));
    }

    // 场景 9：只读命令标记 read_only，避免工具缓存被整批清空
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-read-only-cache"),
            [](const QString &root) {
                writeFile(root + QStringLiteral("/README.md"), QStringLiteral("# fixture\n"));
            },
            CommitMode::Accept, 90000, false);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("read_only：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("READ_ONLY_CACHE_OK"),
              QStringLiteral("read_only：只读命令保留缓存（= %1）")
                  .arg(run.text.trimmed()));
    }

    // 场景 10：整文件复读在不同 limit 写法下复用缓存，并在第 3 次后注入收敛提示
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-whole-file-cache"),
            [](const QString &root) {
                writeFile(root + QStringLiteral("/data.txt"),
                          QStringLiteral("line1\nline2\nline3\nline4\nline5\n"));
            },
            CommitMode::Accept, 90000, false);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("整文件缓存：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("WHOLE_FILE_CACHE_OK"),
              QStringLiteral("整文件缓存：不同 limit 复用且重复读触发收敛（= %1）")
                  .arg(run.text.trimmed()));
    }

    // 场景 11（P3 回归）：glob "**" 归一化 + shell 操作符只认引号外
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-glob-shell"),
            [](const QString &root) {
                writeFile(root + QStringLiteral("/app.txt"), QStringLiteral("needle here\n"));
            },
            CommitMode::Accept, 90000, false);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("glob/shell：请求正常结束"));
        check(run.text.trimmed() == QLatin1String("GLOB_SHELL_OK"),
              QStringLiteral("glob/shell：\"**\" 作用于全部文件、引号内管道不误判（= %1）")
                  .arg(run.text.trimmed()));
    }

    // 场景 11b（阶段二）：语义重复统计与 git_diff 覆盖复用
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-semantic-repeat"), seedGitDiffFixture,
            CommitMode::Accept, 90000, false);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("语义重复：请求正常结束（%1）").arg(run.error));
        check(run.text.trimmed() == QLatin1String("SEMANTIC_REPEAT_OK"),
              QStringLiteral("语义重复：git_diff 覆盖复用与重叠 read_file（= %1）")
                  .arg(run.text.trimmed()));
        check(run.record.repeatedTargetCalls == 3,
              QStringLiteral("语义重复：参数微调也记 3 次目标重复（= %1）")
                  .arg(run.record.repeatedTargetCalls));
        check(run.record.repeatedTargetBytes > 0 && run.record.overlapReadBytes > 0,
              QStringLiteral("语义重复：重复字节与重叠读取字节已累计（= %1 / %2）")
                  .arg(run.record.repeatedTargetBytes)
                  .arg(run.record.overlapReadBytes));
        check(run.record.duplicateCalls == 0,
              QStringLiteral("语义重复：参数不同故 duplicate_calls 仍为 0（= %1）")
                  .arg(run.record.duplicateCalls));
    }

    // 场景 12：老化后仍能正确 patch（A 失败回填 + B 热文件不老化 + C 原子多段）
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-aged-patch"),
            [](const QString &root) {
                QStringList lines;
                for (int i = 1; i <= 120; ++i) {
                    if (i == 5)
                        lines << QStringLiteral("MARKER_A = 1;");
                    else if (i == 6)
                        lines << QStringLiteral("MARKER_B = 1;");
                    else if (i == 10)
                        lines << QStringLiteral("// UNIQUE_READ_TOKEN_7f3a");
                    else if (i == 20)
                        lines << QStringLiteral("MARKER_C = 1;");
                    else if (i == 21)
                        lines << QStringLiteral("MARKER_D = 1;");
                    else
                        lines << QStringLiteral("// padding %1: the quick brown fox jumps over the "
                                                "lazy dog")
                                     .arg(i);
                }
                writeFile(root + QStringLiteral("/src/target.c"),
                          lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
                writeFile(root + QStringLiteral("/src/filler.c"), QStringLiteral("filler\n"));
            },
            CommitMode::Decline, 90000, false);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("老化后 patch：请求正常结束（%1）").arg(run.error));
        check(run.text.trimmed() == QLatin1String("PATCH_AGED_OK"),
              QStringLiteral("老化后 patch：热文件读取未被老化、原子失败回填并修正成功（= %1）")
                  .arg(run.text.trimmed()));
        const QString staged =
            run.proposalContents.isEmpty() ? QString() : run.proposalContents.first();
        check(staged.contains(QStringLiteral("MARKER_A = 2;"))
                  && staged.contains(QStringLiteral("MARKER_B = 2;"))
                  && staged.contains(QStringLiteral("MARKER_C = 2;"))
                  && staged.contains(QStringLiteral("MARKER_D = 2;"))
                  && staged.contains(QStringLiteral("UNIQUE_READ_TOKEN_7f3a")),
              QStringLiteral("老化后 patch：最终暂存内容包含全部修改且未破坏原文"));
    }

    // 场景 13：滚动压缩后仍能用原文 patch（最近读取被保留并钉住）
    {
        const StagedRun run = runScenario(
            baseUrl, QStringLiteral("tool-c1-patch"),
            [](const QString &root) {
                QStringList target;
                target << QStringLiteral("// UNIQUE_COMPACT_TOKEN_9c21")
                       << QStringLiteral("MARKER_E = 1;");
                for (int i = 3; i <= 200; ++i)
                    target << QStringLiteral("// padding %1").arg(i);
                writeFile(root + QStringLiteral("/src/target.c"),
                          target.join(QLatin1Char('\n')) + QLatin1Char('\n'));
                // 超过 256KB：read_file 对大文件按 100 行分页，才能用多轮小页稳定制造压力。
                QStringList filler;
                for (int i = 1; i <= 5000; ++i)
                    filler << QStringLiteral("// filler %1: the quick brown fox jumps over the "
                                             "lazy dog")
                                  .arg(i);
                writeFile(root + QStringLiteral("/src/filler.c"),
                          filler.join(QLatin1Char('\n')) + QLatin1Char('\n'));
            },
            CommitMode::Decline, 90000, false, 0, 16384);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("压缩后 patch：请求正常结束（%1）").arg(run.error));
        check(run.text.trimmed() == QLatin1String("C1_PATCH_OK"),
              QStringLiteral("压缩后 patch：读取原文仍在上下文，未触发 old_text 猜测（= %1）")
                  .arg(run.text.trimmed()));
        const QString staged =
            run.proposalContents.isEmpty() ? QString() : run.proposalContents.first();
        check(staged.contains(QStringLiteral("MARKER_E = 2;")),
              QStringLiteral("压缩后 patch：暂存内容包含修改"));
    }

    // 场景 14：总时长到点收尾时，已暂存的补丁不得提交
    {
        StagedRun run = runScenario(baseUrl, QStringLiteral("tool-timeout-staged"),
                                    seedMainSource, CommitMode::Accept, 90000, false, 800);
        check(run.finished && run.error.isEmpty(),
              QStringLiteral("超时抑制提交：请求正常结束（%1）").arg(run.error));
        check(anyNoticeContains(run, QStringLiteral("not committed")),
              QStringLiteral("超时抑制提交：给出未提交提示"));
        check(run.commitRequests == 0,
              QStringLiteral("超时抑制提交：没有发起提交确认（= %1）").arg(run.commitRequests));
        const QString app = readFile(run.root + QStringLiteral("/src/app.c"));
        check(app.contains(QStringLiteral("return 0;"))
                  && !app.contains(QStringLiteral("TIMEOUT_STAGED_MARK")),
              QStringLiteral("超时抑制提交：磁盘文件保持原样"));

        // suspend() 落盘：run 快照状态为 suspended，且保留挂起原因与历史
        const QFileInfoList runFiles =
            QDir(run.root + QStringLiteral("/.handhammer/runs"))
                .entryInfoList(QStringList() << QStringLiteral("*.json"), QDir::Files, QDir::Time);
        check(!runFiles.isEmpty(), QStringLiteral("超时抑制提交：已落盘运行记录"));
        bool suspended = false;
        bool hasReason = false;
        bool hasHistory = false;
        if (!runFiles.isEmpty()) {
            QFile file(runFiles.first().absoluteFilePath());
            if (file.open(QIODevice::ReadOnly)) {
                const QJsonObject record = QJsonDocument::fromJson(file.readAll()).object();
                suspended = record.value(QStringLiteral("status")).toString()
                            == QLatin1String("suspended");
                hasReason = record.value(QStringLiteral("reason"))
                                .toString()
                                .contains(QStringLiteral("active-time"));
                hasHistory = !record.value(QStringLiteral("history")).toArray().isEmpty();
            }
        }
        check(suspended, QStringLiteral("超时抑制提交：run 记录状态为 suspended"));
        check(hasReason, QStringLiteral("超时抑制提交：run 记录保留挂起原因"));
        check(hasHistory, QStringLiteral("超时抑制提交：run 记录保留历史"));
    }

    // 场景 14：Provider 级挂起 → 从快照恢复（历史 / 证据 / 暂存补丁）
    checkProviderResumeScenario(baseUrl);

    out.flush();
    return gStagedFailures;
}