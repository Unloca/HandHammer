// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 会话级模型来源探针：
//   A. 旧模型配置没有 id：加载时补齐并立即落盘，重复 id 重新生成，重载后保持稳定
//   B. 会话文件里的 ai_backend / ai_profile_id / ai_model 往返不丢，未使用时省略
//   C. 切换会话时静默恢复该会话上次使用的后端与模型；无记录的旧会话保持当前选择
//   D. 重启后当前会话的模型记忆仍然生效（覆盖「面板加载早于信号连接」的启动路径）
//   E. 切换工程目录后恢复新工程当前会话的模型
//   F. 「继续运行」先切会话再强制 API 后端，不会被会话恢复切回外部命令
//   G. 发送请求前记录实际生效的 profile id 与模型
//
// 用法：QT_QPA_PLATFORM=offscreen ./session_ai_source_probe

#include "AiModelStore.h"
#include "AiPanel.h"
#include "AiSessionStore.h"
#include "ExternalCommandProvider.h"
#include "MainWindow.h"
#include "OpenAiCompatProvider.h"
#include "RunStore.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

// 探针入口：读取 MainWindow 实际生效的后端/模型，以及模拟一次「继续运行」。
QString aiProbeActiveBackend(const MainWindow &window)
{
    return window.m_aiBackend;
}

QString aiProbeActiveModel(const MainWindow &window)
{
    if (window.m_aiBackend == QLatin1String("openai"))
        return window.m_httpProvider ? window.m_httpProvider->config().model.trimmed()
                                     : QString();
    return window.m_externalProvider
        ? window.m_externalProvider->config().model.trimmed()
        : QString();
}

void aiProbeResumeRun(MainWindow &window, const QString &runId)
{
    window.resumeAiRun(runId);
}

void aiProbeRecordAiSource(MainWindow &window)
{
    window.recordAiSourceForRequest();
}

void aiProbeSwitchBackend(MainWindow &window, const QString &id)
{
    window.switchAiBackend(id);
}

static int gFailures = 0;

static QTextStream &probeOut()
{
    static QTextStream stream(stdout);
    return stream;
}

static void check(bool ok, const QString &what)
{
    QTextStream &out = probeOut();
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(1);
}

// 会话落盘有 1.2s 防抖：判断「已写入」时必须等过这个窗口
static void settle()
{
    pump(1600);
}

static QString readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

static void writeFile(const QString &path, const QString &text)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(text.toUtf8());
}

static QJsonArray modelsArray(QSettings &settings)
{
    return QJsonDocument::fromJson(
               settings.value(QStringLiteral("ai/models")).toString().toUtf8())
        .array();
}

static void storeModels(QSettings &settings, const QJsonArray &models)
{
    settings.setValue(QStringLiteral("ai/models"),
                      QString::fromUtf8(
                          QJsonDocument(models).toJson(QJsonDocument::Compact)));
    settings.sync();
}

static QJsonObject modelProfile(const QString &id, const QString &name, const QString &baseUrl,
                                const QString &model)
{
    QJsonObject profile;
    profile.insert(QStringLiteral("id"), id);
    profile.insert(QStringLiteral("name"), name);
    profile.insert(QStringLiteral("baseUrl"), baseUrl);
    profile.insert(QStringLiteral("model"), model);
    return profile;
}

// A. 模型配置 id 的迁移、去重与稳定落盘
static void checkModelProfileIds()
{
    QTextStream &out = probeOut();
    out << QStringLiteral("\nA. 模型配置 id 迁移与去重\n");

    QSettings settings;
    settings.clear();
    settings.sync();

    QJsonArray legacy;
    legacy.append(modelProfile(QString(), QStringLiteral("旧配置 A"),
                               QStringLiteral("https://a.example/v1"),
                               QStringLiteral("model-a")));
    legacy.append(modelProfile(QString(), QStringLiteral("旧配置 B"),
                               QStringLiteral("https://b.example/v1"),
                               QStringLiteral("model-b")));
    storeModels(settings, legacy);

    AiModelStore first;
    first.load();
    check(first.profiles().size() == 2, QStringLiteral("旧配置加载为两条记录"));
    const QString idA = first.profiles().value(0).id;
    const QString idB = first.profiles().value(1).id;
    check(!idA.isEmpty() && !idB.isEmpty() && idA != idB,
          QStringLiteral("缺失 id 被补齐且互不相同"));

    const QJsonArray persisted = modelsArray(settings);
    check(persisted.at(0).toObject().value(QStringLiteral("id")).toString() == idA
              && persisted.at(1).toObject().value(QStringLiteral("id")).toString() == idB,
          QStringLiteral("补齐的 id 立即写入配置"));

    AiModelStore reloaded;
    reloaded.load();
    check(reloaded.profiles().value(0).id == idA && reloaded.profiles().value(1).id == idB,
          QStringLiteral("重新加载后 id 保持不变"));

    // 复制配置会带重复 id：加载时重新生成，避免会话定位到错误的条目
    QJsonArray duplicated = persisted;
    duplicated[1] = duplicated[0];
    storeModels(settings, duplicated);
    AiModelStore deduped;
    deduped.load();
    check(deduped.profiles().value(0).id != deduped.profiles().value(1).id,
          QStringLiteral("重复 id 被重新生成"));
    check(!deduped.profiles().value(1).id.isEmpty(),
          QStringLiteral("重新生成后的 id 非空"));
    const QJsonArray dedupedPersisted = modelsArray(settings);
    check(dedupedPersisted.at(0).toObject().value(QStringLiteral("id")).toString()
              != dedupedPersisted.at(1).toObject().value(QStringLiteral("id")).toString(),
          QStringLiteral("去重结果已落盘"));

    // setProfiles 是设置对话框保存路径：新条目也要补 id
    AiModelStore assigned;
    AiModelProfile profile;
    profile.name = QStringLiteral("新配置");
    profile.baseUrl = QStringLiteral("https://c.example/v1");
    profile.model = QStringLiteral("model-c");
    assigned.setProfiles({profile}, 0);
    check(!assigned.current().id.isEmpty(), QStringLiteral("setProfiles 补齐 id"));
    check(assigned.save(), QStringLiteral("保存补过 id 的配置"));
    AiModelStore assignedReloaded;
    assignedReloaded.load();
    check(!assignedReloaded.current().id.isEmpty(), QStringLiteral("补齐的 id 可往返"));
}

// B. 会话字段往返与省略
static void checkSessionStoreRoundTrip(const QString &dirPath)
{
    QTextStream &out = probeOut();
    out << QStringLiteral("\nB. 会话模型来源字段往返\n");

    const QString path = QDir(dirPath).filePath(QStringLiteral("roundtrip.json"));
    {
        AiSessionStore store;
        store.setFilePath(path);
        store.load(); // 空文件会自动建一个当前会话
        AiSession *session = store.current();
        check(session != nullptr, QStringLiteral("会话存储有当前会话"));
        if (!session)
            return;
        session->aiBackend = QStringLiteral("openai");
        session->aiProfileId = QStringLiteral("profile-a");
        session->aiModel = QStringLiteral("deepseek-r1");
        store.markDirty();
        check(store.save(), QStringLiteral("保存带模型来源的会话"));
    }

    const QString raw = readAll(path);
    check(raw.contains(QStringLiteral("\"ai_backend\""))
              && raw.contains(QStringLiteral("\"ai_profile_id\""))
              && raw.contains(QStringLiteral("\"ai_model\"")),
          QStringLiteral("三个字段都写入会话 JSON"));

    AiSessionStore reloaded;
    reloaded.setFilePath(path);
    reloaded.load();
    const AiSession *session = reloaded.current();
    check(session && session->aiBackend == QLatin1String("openai")
              && session->aiProfileId == QLatin1String("profile-a")
              && session->aiModel == QLatin1String("deepseek-r1"),
          QStringLiteral("重新加载后来源字段不变"));

    const QString emptyPath = QDir(dirPath).filePath(QStringLiteral("empty.json"));
    {
        AiSessionStore empty;
        empty.setFilePath(emptyPath);
        empty.load();
        check(empty.save(), QStringLiteral("未使用的会话也能保存"));
    }
    check(!readAll(emptyPath).contains(QStringLiteral("ai_backend")),
          QStringLiteral("未记录的会话不写来源字段"));
}

int main(int argc, char *argv[])
{
    QTemporaryDir settingsDir;
    QTemporaryDir homeDir;
    QTemporaryDir projectDir;
    QTemporaryDir projectDir2;
    QTemporaryDir sessionDir;
    if (!settingsDir.isValid() || !homeDir.isValid() || !projectDir.isValid()
        || !projectDir2.isValid() || !sessionDir.isValid()) {
        QTextStream(stdout) << QStringLiteral("无法创建临时目录\n");
        return 1;
    }

    // 默认会话文件走 XDG_DATA_HOME；连同 HOME 一起重定向，探针绝不碰用户真实历史
    qputenv("XDG_DATA_HOME", homeDir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", homeDir.path().toUtf8());
    qputenv("HOME", homeDir.path().toUtf8());

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("HandHammer"));
    QApplication::setOrganizationName(QStringLiteral("HandHammer"));
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());

    QTextStream &out = probeOut();

    checkModelProfileIds();
    checkSessionStoreRoundTrip(sessionDir.path());

    writeFile(QDir(projectDir.path()).filePath(QStringLiteral("main.cpp")),
              QStringLiteral("int main() { return 0; }\n"));
    writeFile(QDir(projectDir2.path()).filePath(QStringLiteral("main.cpp")),
              QStringLiteral("int main() { return 1; }\n"));

    // 两条带稳定 id 的 API 配置；全局默认停在 TRAE CLI，用来观察会话恢复
    {
        QJsonArray profiles;
        profiles.append(modelProfile(QStringLiteral("profile-a"), QStringLiteral("腾讯云 DeepSeek"),
                                     QStringLiteral("https://api.example.test/v1"),
                                     QStringLiteral("deepseek-v3")));
        profiles.append(modelProfile(QStringLiteral("profile-b"), QStringLiteral("Local Ollama"),
                                     QStringLiteral("http://127.0.0.1:1/v1"),
                                     QStringLiteral("qwen2.5-coder")));
        QJsonObject first = profiles.at(0).toObject();
        first.insert(QStringLiteral("apiKey"), QStringLiteral("sk-PROBE-SECRET-DO-NOT-LEAK"));
        first.insert(QStringLiteral("models"),
                     QJsonArray{QStringLiteral("deepseek-v3"), QStringLiteral("deepseek-r1")});
        profiles[0] = first;

        QSettings settings;
        settings.clear();
        storeModels(settings, profiles);
        settings.setValue(QStringLiteral("ai/currentModel"), 0);
        settings.setValue(QStringLiteral("ai/backend"), QStringLiteral("external"));
        settings.setValue(QStringLiteral("ai/external/command"),
                          QStringLiteral("traecli exec --color never -"));
        settings.setValue(QStringLiteral("ai/openai/maxRetries"), 0);
        settings.setValue(QStringLiteral("ai/openai/timeout"), 5);
        settings.sync();
    }

    // D. 启动：默认会话文件里的当前会话记录要在窗口构造时恢复
    out << QStringLiteral("\nD. 启动时恢复当前会话的模型\n");
    const QString defaultSessionPath = AiSessionStore::defaultFilePath();
    check(!defaultSessionPath.isEmpty(), QStringLiteral("拿到默认会话文件路径"));
    {
        AiSessionStore store;
        store.setFilePath(defaultSessionPath);
        store.load();
        AiSession *session = store.current();
        if (session) {
            session->aiBackend = QStringLiteral("openai");
            session->aiProfileId = QStringLiteral("profile-a");
            session->aiModel = QStringLiteral("startup-model");
            store.markDirty();
            check(store.save(), QStringLiteral("预置默认会话的模型记录"));
        }
    }
    {
        MainWindow window;
        window.show();
        pump(400);
        check(aiProbeActiveBackend(window) == QLatin1String("openai"),
              QStringLiteral("启动后恢复 API 后端"));
        check(aiProbeActiveModel(window) == QLatin1String("startup-model"),
              QStringLiteral("启动后恢复会话记录的模型"));
    }

    // C/F/G. 真实窗口内的切换、恢复、继续运行与记录
    out << QStringLiteral("\nC. 切换会话恢复模型来源\n");
    {
        MainWindow window;
        window.show();
        pump(200);
        window.openProjectDirectory(projectDir.path());
        pump(900);

        AiPanel *panel = window.findChild<AiPanel *>();
        check(panel != nullptr, QStringLiteral("找到 AI 面板"));
        if (!panel) {
            out << QStringLiteral("\n失败 1 项\n");
            return 1;
        }

        const QString idA = panel->currentSessionId();
        panel->setCurrentAiSource(QStringLiteral("openai"), QStringLiteral("profile-a"),
                                  QStringLiteral("deepseek-r1"));
        panel->newSession();
        const QString idB = panel->currentSessionId();
        check(!idA.isEmpty() && !idB.isEmpty() && idA != idB,
              QStringLiteral("准备两个不同的会话"));

        check(panel->switchSessionById(idA), QStringLiteral("切回会话 A"));
        check(aiProbeActiveBackend(window) == QLatin1String("openai"),
              QStringLiteral("切回 A 后恢复 API 后端"));
        check(aiProbeActiveModel(window) == QLatin1String("deepseek-r1"),
              QStringLiteral("切回 A 后恢复会话记录的模型"));

        check(panel->switchSessionById(idB), QStringLiteral("切到没有记录的会话 B"));
        check(aiProbeActiveBackend(window) == QLatin1String("openai")
                  && aiProbeActiveModel(window) == QLatin1String("deepseek-r1"),
              QStringLiteral("没有记录的会话保持当前选择"));

        // G. 发请求前的记录：应从后端实际配置取 profile id 与模型
        aiProbeRecordAiSource(window);
        check(panel->currentAiBackend() == QLatin1String("openai")
                  && panel->currentAiProfileId() == QLatin1String("profile-a")
                  && panel->currentAiModel() == QLatin1String("deepseek-r1"),
              QStringLiteral("发送前记录实际生效的配置与模型"));

        // B 会话改记录为外部命令；切走再切回应恢复 CLI 模型
        panel->setCurrentAiSource(QStringLiteral("external"), QString(),
                                  QStringLiteral("cli-model-x"));
        check(panel->switchSessionById(idA), QStringLiteral("再次切回会话 A"));
        check(aiProbeActiveBackend(window) == QLatin1String("openai")
                  && aiProbeActiveModel(window) == QLatin1String("deepseek-r1"),
              QStringLiteral("A 再次恢复 API 来源"));
        check(panel->switchSessionById(idB), QStringLiteral("再切回会话 B"));
        check(aiProbeActiveBackend(window) == QLatin1String("external"),
              QStringLiteral("B 恢复外部命令后端"));
        check(aiProbeActiveModel(window) == QLatin1String("cli-model-x"),
              QStringLiteral("B 恢复 CLI 模型"));

        // 配置被删除：保持当前选择，不能静默切到别的配置
        panel->newSession();
        const QString idGhost = panel->currentSessionId();
        panel->setCurrentAiSource(QStringLiteral("openai"), QStringLiteral("ghost-profile"),
                                  QStringLiteral("ghost-model"));
        check(panel->switchSessionById(idA), QStringLiteral("切到会话 A"));
        aiProbeSwitchBackend(window, QStringLiteral("external"));
        const QString beforeBackend = aiProbeActiveBackend(window);
        const QString beforeModel = aiProbeActiveModel(window);
        check(panel->switchSessionById(idGhost), QStringLiteral("切到配置已删除的会话"));
        check(aiProbeActiveBackend(window) == beforeBackend
                  && aiProbeActiveModel(window) == beforeModel,
              QStringLiteral("配置已删除时保持当前选择"));

        // F. 继续运行：目标会话记录的是外部命令，但恢复流程必须落在 API 后端
        out << QStringLiteral("\nF. 继续运行不被会话恢复切回外部命令\n");
        panel->newSession();
        const QString idResume = panel->currentSessionId();
        panel->setCurrentAiSource(QStringLiteral("external"), QString(),
                                  QStringLiteral("resume-cli"));
        check(panel->switchSessionById(idA), QStringLiteral("切到非目标会话"));
        aiProbeSwitchBackend(window, QStringLiteral("openai"));

        RunRecord record;
        record.runId = QStringLiteral("probe-resume-1");
        record.sessionId = idResume;
        record.projectRoot = projectDir.path();
        record.providerId = QStringLiteral("openai");
        record.status = QStringLiteral("suspended");
        record.startedAt = QDateTime::currentDateTimeUtc();
        record.updatedAt = record.startedAt;
        // 空 history：恢复流程会在切会话、切后端之后立即失败，不发起网络请求
        QString error;
        check(RunStore(projectDir.path()).save(record, &error),
              QStringLiteral("写入可继续的运行快照"));
        aiProbeResumeRun(window, record.runId);
        check(aiProbeActiveBackend(window) == QLatin1String("openai"),
              QStringLiteral("继续运行后仍是 API 后端"));
        pump(200);
    }

    // E. 切换工程：新工程当前会话的模型也要恢复
    out << QStringLiteral("\nE. 切换工程恢复新工程当前会话的模型\n");
    {
        const QString p2Session = AiSessionStore::projectFilePath(projectDir2.path());
        {
            AiSessionStore store;
            store.setFilePath(p2Session);
            store.load();
            AiSession *session = store.current();
            if (session) {
                session->aiBackend = QStringLiteral("openai");
                session->aiProfileId = QStringLiteral("profile-b");
                session->aiModel = QStringLiteral("qwen2.5-coder");
                store.markDirty();
                check(store.save(), QStringLiteral("预置第二个工程的会话记录"));
            }
        }

        MainWindow window;
        window.show();
        pump(200);
        window.openProjectDirectory(projectDir.path());
        pump(900);
        // 先让当前配置停在 A 的模型，便于确认切工程后发生了变化
        AiPanel *panel = window.findChild<AiPanel *>();
        check(panel != nullptr, QStringLiteral("找到 AI 面板"));
        if (panel) {
            const QString idA = panel->currentSessionId();
            panel->setCurrentAiSource(QStringLiteral("openai"), QStringLiteral("profile-a"),
                                      QStringLiteral("deepseek-r1"));
            panel->switchSessionById(idA);
            pump(200);
        }
        window.openProjectDirectory(projectDir2.path());
        pump(1200);
        check(aiProbeActiveBackend(window) == QLatin1String("openai"),
              QStringLiteral("切工程后恢复 API 后端"));
        check(aiProbeActiveModel(window) == QLatin1String("qwen2.5-coder"),
              QStringLiteral("切工程后恢复新工程会话的模型"));
        settle();
    }

    out << (gFailures == 0 ? QStringLiteral("\nRESULT: PASS\n")
                           : QStringLiteral("\nRESULT: FAIL (%1)\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
