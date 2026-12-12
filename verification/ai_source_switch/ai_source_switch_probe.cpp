// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 探针：验证「使用过程中更改 AI 后端」会被记进会话记录。
//   场景 1：启动过程本身不写记录
//   场景 2：还没提问的空会话里切换来源不写记录（两个方向）
//   场景 3：提问后切换来源，直到下一次请求才写一条，文案写明「从哪来 → 到哪去」
//   场景 4：重复选择同一来源不再写（净变化为零）
//   场景 5：同一后端下换模型也要写（switchAiBackend 早退的那条路径）
//   场景 6：跨配置切换要写
//   场景 7：记录里既没有接口地址也没有 API 密钥
//   场景 8：这条记录不进 historyForRequest（不污染模型上下文）
//   场景 9：这条记录显示在会话视图里
//   场景 10：沙箱开关不算「来源变更」
//   场景 11：重启（关掉窗口重开工程）后分界线仍在
//   场景 12：外部命令改名也算「来源变更」，改回也算；只动与来源无关的设置项不写
//   场景 13：TRAE CLI 换内置模型也算「来源变更」
//   场景 14：空会话里怎么切都不写；第一问时写一条「AI 后端：…」，之后不再重复
//   场景 15：确认判定：空会话 / 关闭提醒时不弹，有请求且开启提醒时才弹
//   场景 16：有请求后选择取消不切换；选择「新建会话并切换」会先创建干净的会话
//   场景 17：真实 QMessageBox 能弹出，且提供「取消」「新建会话并切换」，取消后不切换
//   场景 18：真实下拉弹窗选择后取消，模型与记录都保持不变
//   场景 19：第一级后端下拉取消，不留下切换记录
//   场景 20：手动输入模型名回车会先弹确认框；取消后模型与记录都不变
//   场景 21：模型框输入未回车就切后端，输入被丢弃，取消后不留下记录
//
// 用法：QT_QPA_PLATFORM=offscreen ./ai_source_switch_probe

#include "AiPanel.h"
#include "AiSessionStore.h"
#include "ExternalCommandProvider.h"
#include "MainWindow.h"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QAbstractItemView>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QJsonObject>
#include <QMessageBox>
#include <QPair>
#include <QPushButton>
#include <QSettings>
#include <QStringList>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QVector>

// MainWindow 只对这几个入口授出友元（见 src/MainWindow.h）。
// 这些转发存在的理由：它们对应的槽是 private slots，没有公开信号可替代。
// 其余检查一律走公开接口：findChild<AiPanel*>() 之后用面板信号/公开槽。
void aiProbeApplyExternalConfig(MainWindow &window, const ExternalCommandProvider::Config &config)
{
    window.applyAiExternalConfig(config);
}

void aiProbeSwitchBackend(MainWindow &window, const QString &id)
{
    window.switchAiBackend(id);
}

void aiProbeSwitchModel(MainWindow &window, int index)
{
    window.switchAiModel(index);
}

void aiProbeSwitchHttpModel(MainWindow &window, const QString &model)
{
    window.switchAiHttpModel(model);
}

void aiProbeCancelRequest(MainWindow &window)
{
    window.cancelAiRequest();
}

bool aiProbeConfirmAiSourceSwitch(MainWindow &window, const QString &targetLabel)
{
    return window.confirmAiSourceSwitch(targetLabel);
}

// 模拟「下一次请求发出前」的来源判定：延迟合并逻辑挂在 startAiRequest 里，
// 探针不真发网络请求，只调这个入口验证净变化与写入时机。
void aiProbeRecordAiSource(MainWindow &window)
{
    window.recordAiSourceForRequest();
}

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

// 空转事件循环：让打开工程、扫描、渲染、落盘等任务跑完
static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(1);
}

// 会话落盘有 1.2s 防抖：判断「没有写入」时必须等过这个窗口才有意义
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

// 会话文件里「当前会话」的全部消息（role, text）
static QVector<QPair<QString, QString>> currentSessionMessages(const QString &path)
{
    QVector<QPair<QString, QString>> messages;
    const QJsonDocument doc = QJsonDocument::fromJson(readAll(path).toUtf8());
    if (!doc.isObject())
        return messages;

    const QJsonObject root = doc.object();
    const QJsonArray sessions = root.value(QStringLiteral("sessions")).toArray();
    const int current = root.value(QStringLiteral("current")).toInt(-1);
    if (current < 0 || current >= sessions.size())
        return messages;

    const QJsonArray entries =
        sessions.at(current).toObject().value(QStringLiteral("messages")).toArray();
    for (const QJsonValue &value : entries) {
        const QJsonObject message = value.toObject();
        messages.append(qMakePair(message.value(QStringLiteral("role")).toString(),
                                  message.value(QStringLiteral("text")).toString()));
    }
    return messages;
}

static QStringList noticeTexts(const QString &path)
{
    QStringList texts;
    for (const QPair<QString, QString> &message : currentSessionMessages(path)) {
        if (message.first == QLatin1String("notice"))
            texts.append(message.second);
    }
    return texts;
}

// 失败请求的重试/报错也是 notice：判断来源记录一律按前缀筛，不看总条数
static int countNoticesWithPrefix(const QString &path, const QString &prefix)
{
    int count = 0;
    for (const QString &text : noticeTexts(path)) {
        if (text.startsWith(prefix))
            ++count;
    }
    return count;
}

static QString lastNoticeWithPrefix(const QString &path, const QString &prefix)
{
    QString found;
    for (const QString &text : noticeTexts(path)) {
        if (text.startsWith(prefix))
            found = text;
    }
    return found;
}

// 等到以 prefix 开头的 notice 条数等于 expected（超时返回当时的条数）
static int awaitNoticeCount(const QString &path, const QString &prefix, int expected,
                            int timeoutMs = 8000)
{
    QElapsedTimer timer;
    timer.start();
    int count = countNoticesWithPrefix(path, prefix);
    while (count != expected && timer.elapsed() < timeoutMs) {
        pump(100);
        count = countNoticesWithPrefix(path, prefix);
    }
    return count;
}

// 等到落盘后的 notice 条数等于 expected（超时返回当时的条数，由调用方判定）
static int awaitNotices(const QString &path, int expected, int timeoutMs = 8000)
{
    QElapsedTimer timer;
    timer.start();
    int count = noticeTexts(path).size();
    while (count != expected && timer.elapsed() < timeoutMs) {
        pump(100);
        count = noticeTexts(path).size();
    }
    return count;
}

static QTextBrowser *sessionView(AiPanel *panel)
{
    return panel ? panel->findChild<QTextBrowser *>() : nullptr;
}

int main(int argc, char *argv[])
{
    QTemporaryDir settingsDir;
    QTemporaryDir projectDir;
    QTemporaryDir projectDir2; // 场景 14：一个全新的空会话
    if (!settingsDir.isValid() || !projectDir.isValid() || !projectDir2.isValid()) {
        QTextStream(stdout) << QStringLiteral("无法创建临时目录\n");
        return 1;
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("HandHammer"));
    QApplication::setOrganizationName(QStringLiteral("HandHammer"));
    // 设置与会话都落在临时目录：探针绝不碰用户真实配置和历史
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    // The assertions below compare Chinese UI text, so pin the language instead of
    // inheriting whatever locale the machine running the probe happens to use.
    QSettings().setValue(QStringLiteral("language"), QStringLiteral("en"));

    QTextStream out(stdout);

    // ---- 场景 15：确认判定是纯函数 ----
    out << QStringLiteral("\n场景 15：来源切换确认判定\n");
    check(!aiSourceSwitchNeedsConfirm(false, true), QStringLiteral("空会话不弹确认"));
    check(!aiSourceSwitchNeedsConfirm(true, false), QStringLiteral("关闭提醒后不弹确认"));
    check(aiSourceSwitchNeedsConfirm(true, true), QStringLiteral("有请求且开启提醒时确认"));

    // 后续场景会直接触发面板信号：默认自动选择「切换」，只有专门测试时才覆盖
    MainWindow::setAiSourceSwitchPromptForTest(
        [](const QString &, const QString &) { return AiSourceSwitchChoice::Switch; });

    writeFile(QDir(projectDir.path()).filePath(QStringLiteral("main.cpp")),
              QStringLiteral("int main() { return 0; }\n"));
    writeFile(QDir(projectDir2.path()).filePath(QStringLiteral("main.cpp")),
              QStringLiteral("int main() { return 1; }\n"));

    // 两条模型配置：一条用来验证「同后端换模型」，另一条验证「跨配置切换」
    {
        QJsonObject first;
        first.insert(QStringLiteral("name"), QStringLiteral("腾讯云 DeepSeek"));
        first.insert(QStringLiteral("baseUrl"), QStringLiteral("https://api.example.test/v1"));
        first.insert(QStringLiteral("apiKey"), QStringLiteral("sk-PROBE-SECRET-DO-NOT-LEAK"));
        first.insert(QStringLiteral("model"), QStringLiteral("deepseek-v3"));
        first.insert(QStringLiteral("models"),
                     QJsonArray{QStringLiteral("deepseek-v3"), QStringLiteral("deepseek-r1")});

        QJsonObject second;
        second.insert(QStringLiteral("name"), QStringLiteral("Local Ollama"));
        second.insert(QStringLiteral("baseUrl"), QStringLiteral("http://127.0.0.1:1/v1"));
        second.insert(QStringLiteral("model"), QStringLiteral("qwen2.5-coder"));

        QJsonArray profiles;
        profiles.append(first);
        profiles.append(second);

        QSettings settings;
        settings.setValue(QStringLiteral("ai/models"),
                          QString::fromUtf8(
                              QJsonDocument(profiles).toJson(QJsonDocument::Compact)));
        settings.setValue(QStringLiteral("ai/currentModel"), 0);
        settings.setValue(QStringLiteral("ai/backend"), QStringLiteral("external"));
        // 真实默认值：外部命令是 traecli，来源标识才会显示成「TRAE CLI」
        settings.setValue(QStringLiteral("ai/external/command"),
                          QStringLiteral("traecli exec --color never -"));
        // 接口指向不可用端口：请求会立刻失败，且不许重试，探针才不会等退避
        settings.setValue(QStringLiteral("ai/openai/maxRetries"), 0);
        settings.setValue(QStringLiteral("ai/openai/timeout"), 5);
        settings.sync();
    }

    const QString sessionPath = AiSessionStore::projectFilePath(projectDir.path());
    out << QStringLiteral("会话文件：") << sessionPath << "\n";

    {
        MainWindow window;
        window.show();
        pump(200);
        window.openProjectDirectory(projectDir.path());
        pump(800);

        AiPanel *panel = window.findChild<AiPanel *>();
        check(panel != nullptr, QStringLiteral("找到 AI 面板"));
        if (!panel) {
            out << QStringLiteral("\n失败 1 项\n");
            return 1;
        }

        // ---- 场景 1：启动不写记录 ----
        out << QStringLiteral("\n场景 1：启动过程不写记录\n");
        settle();
        check(noticeTexts(sessionPath).isEmpty(), QStringLiteral("启动后会话里没有来源记录"));

        // ---- 场景 2：空会话切换不写 ----
        out << QStringLiteral("\n场景 2：空会话切换不写记录\n");
        aiProbeSwitchBackend(window, QStringLiteral("openai"));
        settle();
        check(noticeTexts(sessionPath).isEmpty(), QStringLiteral("还没提问时切到 API 模型不写记录"));
        aiProbeSwitchBackend(window, QStringLiteral("external"));
        settle();
        check(noticeTexts(sessionPath).isEmpty(), QStringLiteral("切回 TRAE CLI 也不写记录"));

        // ---- 场景 3：提问后切换，下一次请求才写一条 ----
        out << QStringLiteral("\n场景 3：提问后切换来源，下一次请求写一条记录\n");
        panel->beginExchange(QStringLiteral("解释一下 main.cpp"));
        pump(100);
        aiProbeSwitchBackend(window, QStringLiteral("openai"));
        settle();
        check(noticeTexts(sessionPath).isEmpty(),
              QStringLiteral("切换来源后不立即写，等下一次请求"));
        aiProbeRecordAiSource(window); // 模拟下一次请求发出前的来源判定
        check(awaitNotices(sessionPath, 1) == 1, QStringLiteral("下一次请求前恰好写一条记录"));
        const QStringList afterSwitch = noticeTexts(sessionPath);
        const QString firstNotice = afterSwitch.value(0);
        check(firstNotice.contains(QStringLiteral("AI backend switched")),
              QStringLiteral("记录文案是「已切换 AI 后端」"));
        check(firstNotice.contains(QStringLiteral("TRAE CLI")),
              QStringLiteral("记录写明变更前的来源"));
        check(firstNotice.contains(QStringLiteral("deepseek-v3")),
              QStringLiteral("记录写明变更后的模型"));
        const QVector<QPair<QString, QString>> ordered = currentSessionMessages(sessionPath);
        check(ordered.size() == 2 && ordered.value(0).first == QLatin1String("user")
                  && ordered.value(1).first == QLatin1String("notice"),
              QStringLiteral("分界线排在提问之后"));

        // ---- 场景 4：重复选择同一来源不写 ----
        out << QStringLiteral("\n场景 4：重复选择同一来源不写记录\n");
        aiProbeSwitchBackend(window, QStringLiteral("openai"));
        settle();
        aiProbeRecordAiSource(window);
        settle();
        check(noticeTexts(sessionPath).size() == 1, QStringLiteral("再选同一个来源不再写"));

        // ---- 场景 5：同一后端换模型要写 ----
        out << QStringLiteral("\n场景 5：同一后端下换模型也要写\n");
        aiProbeSwitchHttpModel(window, QStringLiteral("deepseek-r1")); // 第二级下拉：同配置换模型
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, 2) == 2, QStringLiteral("换模型在下一次请求写第二条记录"));
        check(noticeTexts(sessionPath).value(1).contains(QStringLiteral("deepseek-r1")),
              QStringLiteral("第二条记录写明新模型"));

        // ---- 场景 6：跨配置切换要写 ----
        out << QStringLiteral("\n场景 6：跨配置切换要写\n");
        aiProbeSwitchModel(window, 2); // 行 2 = 本地 Ollama（第一条配置在本后端下为首项后的第 2 行）
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, 3) == 3, QStringLiteral("跨配置切换写第三条记录"));
        check(noticeTexts(sessionPath).value(2).contains(QStringLiteral("Local Ollama")),
              QStringLiteral("第三条记录写明新配置"));

        // ---- 场景 7：不落接口地址与密钥 ----
        out << QStringLiteral("\n场景 7：记录不含接口地址与密钥\n");
        const QString raw = readAll(sessionPath);
        check(!raw.contains(QStringLiteral("sk-PROBE-SECRET-DO-NOT-LEAK")),
              QStringLiteral("会话文件里没有 API 密钥"));
        check(!raw.contains(QStringLiteral("api.example.test")),
              QStringLiteral("会话文件里没有接口地址"));

        // ---- 场景 8：不污染回放上下文 ----
        out << QStringLiteral("\n场景 8：来源记录不回放给模型\n");
        const QVector<AiHistoryEntry> history = panel->historyForRequest();
        bool replayed = false;
        for (const AiHistoryEntry &entry : history) {
            if (entry.text.contains(QStringLiteral("AI backend switched")))
                replayed = true;
        }
        check(!replayed, QStringLiteral("historyForRequest 跳过来源记录"));
        check(history.size() == 1, QStringLiteral("回放上下文只含那条提问"));

        // ---- 场景 9：分界线显示在会话视图里 ----
        out << QStringLiteral("\n场景 9：分界线显示在会话视图里\n");
        pump(400);
        QTextBrowser *view = sessionView(panel);
        check(view != nullptr, QStringLiteral("找到会话输出视图"));
        check(view && view->toPlainText().contains(QStringLiteral("AI backend switched")),
              QStringLiteral("会话视图里能看到分界线"));

        // ---- 场景 10：沙箱档位不算来源变更 ----
        out << QStringLiteral("\n场景 10：沙箱档位不算来源变更\n");
        const int beforeSandbox = noticeTexts(sessionPath).size();
        panel->sandboxModeChanged(QStringLiteral("danger-full-access")); // 等同于用户在底栏切换
        settle();
        aiProbeRecordAiSource(window);
        settle();
        check(noticeTexts(sessionPath).size() == beforeSandbox,
              QStringLiteral("切换沙箱档位不写来源记录"));
    }

    // ---- 场景 11：重启后分界线仍在 ----
    out << QStringLiteral("\n场景 11：重启后分界线仍在\n");
    {
        MainWindow window;
        window.show();
        pump(200);
        window.openProjectDirectory(projectDir.path());
        pump(800);

        check(noticeTexts(sessionPath).size() == 3, QStringLiteral("重开工程后 3 条分界线仍在"));
        check(awaitNotices(sessionPath, 3) == 3, QStringLiteral("重开过程本身不新增记录"));
        AiPanel *panel = window.findChild<AiPanel *>();
        QTextBrowser *view = sessionView(panel);
        check(view && view->toPlainText().contains(QStringLiteral("AI backend switched")),
              QStringLiteral("重启后分界线仍显示在会话里"));
    }

    // ---- 场景 12：外部命令改名也算来源变更 ----
    out << QStringLiteral("\n场景 12：外部命令改名算来源变更\n");
    {
        MainWindow window;
        window.show();
        pump(200);
        window.openProjectDirectory(projectDir.path());
        pump(800);

        // 上一轮停在 API 模型：先切回外部命令，此时来源标识是 TRAE CLI
        const int beforeSwitch = noticeTexts(sessionPath).size();
        aiProbeSwitchBackend(window, QStringLiteral("external"));
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, beforeSwitch + 1) == beforeSwitch + 1,
              QStringLiteral("切回外部命令写一条记录"));

        ExternalCommandProvider::Config config;
        config.command = QStringLiteral("mycli exec --color never -");
        aiProbeApplyExternalConfig(window, config);
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, beforeSwitch + 2) == beforeSwitch + 2,
              QStringLiteral("只把命令改个名也写一条记录"));
        const QString renamed = noticeTexts(sessionPath).value(beforeSwitch + 1);
        check(renamed.contains(QStringLiteral("External command · mycli")),
              QStringLiteral("记录写明改名后的程序"));
        check(renamed.contains(QStringLiteral("TRAE CLI")),
              QStringLiteral("记录写明改名前的来源"));
        check(!renamed.contains(QStringLiteral("mycli exec")),
              QStringLiteral("记录只带程序名，不带整条命令行"));

        // 改回默认 traecli：同样是一次真实变更
        config.command = QStringLiteral("traecli exec --color never -");
        aiProbeApplyExternalConfig(window, config);
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, beforeSwitch + 3) == beforeSwitch + 3,
              QStringLiteral("改回 traecli 也写一条记录"));
        check(noticeTexts(sessionPath).value(beforeSwitch + 2).contains(QStringLiteral("TRAE CLI")),
              QStringLiteral("改回后的记录写明 TRAE CLI"));

        // 只动与来源无关的设置项（超时）：不写
        ExternalCommandProvider::Config unrelated = config;
        unrelated.timeoutSec = 3600;
        aiProbeApplyExternalConfig(window, unrelated);
        settle();
        aiProbeRecordAiSource(window);
        settle();
        check(noticeTexts(sessionPath).size() == beforeSwitch + 3,
              QStringLiteral("与来源无关的设置项不写记录"));

        // ---- 场景 13：TRAE CLI 换内置模型也算来源变更 ----
        out << QStringLiteral("\n场景 13：TRAE CLI 换内置模型算来源变更\n");
        AiPanel *panel = window.findChild<AiPanel *>();
        check(panel != nullptr, QStringLiteral("找到 AI 面板"));
        if (!panel) {
            out << QStringLiteral("\n失败 1 项\n");
            return 1;
        }

        panel->traecliModelChanged(QStringLiteral("deepseek-v3"));
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, beforeSwitch + 4) == beforeSwitch + 4,
              QStringLiteral("换 TRAE CLI 内置模型写一条记录"));
        check(noticeTexts(sessionPath).value(beforeSwitch + 3)
                  .contains(QStringLiteral("TRAE CLI · deepseek-v3")),
              QStringLiteral("记录写明新的内置模型"));

        panel->traecliModelChanged(QString()); // 回到 CLI 默认模型
        settle();
        aiProbeRecordAiSource(window);
        check(awaitNotices(sessionPath, beforeSwitch + 5) == beforeSwitch + 5,
              QStringLiteral("换回默认模型也写一条记录"));
        check(noticeTexts(sessionPath).value(beforeSwitch + 4).endsWith(QStringLiteral("TRAE CLI")),
              QStringLiteral("换回默认后标识回到 TRAE CLI"));
    }

    // ---- 场景 14：空会话第一问写下来源，之后不再重复 ----
    out << QStringLiteral("\n场景 14：空会话第一问写下来源，之后不重复\n");
    {
        MainWindow window;
        window.show();
        pump(200);
        window.openProjectDirectory(projectDir2.path());
        pump(800);

        AiPanel *panel = window.findChild<AiPanel *>();
        check(panel != nullptr, QStringLiteral("找到 AI 面板（空会话）"));
        if (!panel) {
            out << QStringLiteral("\n失败 1 项\n");
            return 1;
        }
        const QString emptySession = AiSessionStore::projectFilePath(projectDir2.path());

        // 空会话（还没发送任何请求）：确认流程直接放行，不调用弹框钩子
        int emptyPromptCalls = 0;
        MainWindow::setAiSourceSwitchPromptForTest(
            [&emptyPromptCalls](const QString &, const QString &) {
                ++emptyPromptCalls;
                return AiSourceSwitchChoice::Cancel;
            });
        check(aiProbeConfirmAiSourceSwitch(window, QStringLiteral("测试来源")),
              QStringLiteral("空会话直接放行切换"));
        check(emptyPromptCalls == 0, QStringLiteral("空会话不调用确认框"));
        MainWindow::setAiSourceSwitchPromptForTest(
            [](const QString &, const QString &) { return AiSourceSwitchChoice::Switch; });

        // 空会话里来回换来源、换模型：一条都不写
        aiProbeSwitchModel(window, 2); // 本地 Ollama（端口故意不可用，失败得最快）
        settle();
        aiProbeSwitchBackend(window, QStringLiteral("external"));
        settle();
        aiProbeSwitchModel(window, 2); // 切回本地 Ollama，停在 API 后端
        settle();
        check(noticeTexts(emptySession).isEmpty(),
              QStringLiteral("空会话里来回切换不写任何记录"));

        // 记下「请求结束」：运行中切换会被兜底拦掉，那会污染后面的断言。
        // 失败请求同样会先发 runningChanged(false)，所以用「结束次数」计数而不是布尔标志：
        // 否则上一轮残留的 false 会被算进下一轮，导致空等满 20s 或提前通过。
        bool running = false;
        int settledCount = 0;
        const QMetaObject::Connection watcher =
            QObject::connect(panel, &AiPanel::runningChanged,
                             [&running, &settledCount](bool isRunning) {
                                 running = isRunning;
                                 if (!isRunning)
                                     ++settledCount;
                             });
        // 等第 expected 次「请求结束」；超时返回 false，由调用方判定
        const auto awaitSettled = [&running, &settledCount](int expected) {
            QElapsedTimer waiter;
            waiter.start();
            while ((settledCount < expected || running) && waiter.elapsed() < 20000)
                pump(100);
            return settledCount >= expected && !running;
        };

        panel->setPrompt(QStringLiteral("解释一下 main.cpp"));
        panel->sendRequested();
        check(awaitNoticeCount(emptySession, QStringLiteral("AI backend: "), 1) == 1,
              QStringLiteral("第一问只写一条「AI 后端：…」"));
        const QString marker = lastNoticeWithPrefix(emptySession, QStringLiteral("AI backend: "));
        check(marker.contains(QStringLiteral("Local Ollama")),
              QStringLiteral("写的正是提问时生效的来源"));
        const QVector<QPair<QString, QString>> ordered = currentSessionMessages(emptySession);
        check(ordered.size() >= 2 && ordered.value(0).first == QLatin1String("notice")
                  && ordered.value(1).first == QLatin1String("user"),
              QStringLiteral("来源标记排在提问之前"));

        check(awaitSettled(1), QStringLiteral("第一轮请求已结束"));

        // 同一来源再问一次：标记不重复（失败请求的重试/报错同样是 notice，一律按前缀筛）
        panel->setPrompt(QStringLiteral("再看看 main.cpp"));
        panel->sendRequested();
        check(awaitSettled(2), QStringLiteral("第二轮请求已结束"));
        settle();
        check(countNoticesWithPrefix(emptySession, QStringLiteral("AI backend: ")) == 1,
              QStringLiteral("第二次提问不再写来源标记"));
        int userMessages = 0;
        for (const QPair<QString, QString> &message : currentSessionMessages(emptySession)) {
            if (message.first == QLatin1String("user"))
                ++userMessages;
        }
        check(userMessages == 2, QStringLiteral("第二次提问确实发了出去"));

        // 已经有对话了：换来源走「已切换」，且同样要等下一次请求才写
        aiProbeSwitchModel(window, 1); // 腾讯云 DeepSeek（其模型已在上面的场景里选为 deepseek-r1）
        settle();
        check(countNoticesWithPrefix(emptySession, QStringLiteral("AI backend switched: ")) == 0,
              QStringLiteral("有对话后换来源也不立即写"));
        aiProbeRecordAiSource(window);
        check(awaitNoticeCount(emptySession, QStringLiteral("AI backend switched: "), 1) == 1,
              QStringLiteral("下一次请求写一条「已切换 AI 后端」"));
        check(countNoticesWithPrefix(emptySession, QStringLiteral("AI backend: ")) == 1,
              QStringLiteral("换来源没有多写「AI 后端」"));

        // ---- 场景 16：有请求后取消切换 / 新建会话并切换 ----
        out << QStringLiteral("\n场景 16：确认框的取消与新建会话选项\n");
        int cancelPromptCalls = 0;
        MainWindow::setAiSourceSwitchPromptForTest(
            [&cancelPromptCalls](const QString &, const QString &) {
                ++cancelPromptCalls;
                return AiSourceSwitchChoice::Cancel;
            });
        const QString sessionBeforeCancel = panel->currentSessionId();
        check(!aiProbeConfirmAiSourceSwitch(window, QStringLiteral("测试来源")),
              QStringLiteral("选择取消时不继续切换"));
        check(cancelPromptCalls == 1, QStringLiteral("有请求时会调用确认框"));
        check(panel->currentSessionId() == sessionBeforeCancel,
              QStringLiteral("取消后仍停留在原会话"));

        MainWindow::setAiSourceSwitchPromptForTest(
            [](const QString &, const QString &) { return AiSourceSwitchChoice::NewSession; });
        const QString sessionBeforeNew = panel->currentSessionId();
        check(aiProbeConfirmAiSourceSwitch(window, QStringLiteral("测试来源")),
              QStringLiteral("选择新建会话后继续切换"));
        check(panel->currentSessionId() != sessionBeforeNew,
              QStringLiteral("切换前已创建新会话"));
        check(!panel->sessionHasUserMessage(), QStringLiteral("新会话没有继承旧提问"));
        MainWindow::setAiSourceSwitchPromptForTest(
            [](const QString &, const QString &) { return AiSourceSwitchChoice::Switch; });

        // ---- 场景 17：真实确认框可正常弹出并取消 ----
        out << QStringLiteral("\n场景 17：真实确认框的按钮与取消路径\n");
        panel->beginExchange(QStringLiteral("确认框测试"));
        pump(100);
        const QString sessionBeforeDialog = panel->currentSessionId();
        const int noticesBeforeDialog = noticeTexts(emptySession).size();
        bool sawDialog = false;
        bool sawCancel = false;
        bool sawNewSession = false;
        MainWindow::setAiSourceSwitchPromptForTest({}); // 不设钩子：走真实的 QMessageBox
        QTimer::singleShot(0, [&sawDialog, &sawCancel, &sawNewSession]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box)
                return;
            sawDialog = true;
            QPushButton *cancel = nullptr;
            for (QAbstractButton *button : box->buttons()) {
                if (button->text() == QStringLiteral("Cancel"))
                    cancel = qobject_cast<QPushButton *>(button);
                else if (button->text() == QStringLiteral("New session and switch"))
                    sawNewSession = true;
            }
            sawCancel = cancel != nullptr;
            if (cancel)
                cancel->click();
            else
                box->reject(); // 兜底：别让探针卡在模态循环里
        });
        panel->modelChanged(2); // 触发主窗口的确认逻辑（当前配置 → 本地 Ollama）
        pump(100);
        check(sawDialog, QStringLiteral("切换来源时确实弹出确认框"));
        check(sawCancel && sawNewSession, QStringLiteral("确认框提供「取消」与「新建会话并切换」"));
        check(panel->currentSessionId() == sessionBeforeDialog,
              QStringLiteral("确认框取消后没有新建会话"));
        check(noticeTexts(emptySession).size() == noticesBeforeDialog,
              QStringLiteral("确认框取消后来源没有变化"));

        // ---- 场景 18：真实下拉弹窗选择 + 取消后不留记录 ----
        out << QStringLiteral("\n场景 18：真实下拉选择取消后不留切换记录\n");
        {
            // 切到含两个模型的配置，第二级下拉才有可选项
            panel->modelChanged(1);
            settle();
            QComboBox *httpBox = nullptr;
            for (QComboBox *combo : panel->findChildren<QComboBox *>()) {
                if (combo->isEditable() && combo->toolTip().contains(QStringLiteral("model name")))
                    httpBox = combo;
            }
            check(httpBox != nullptr, QStringLiteral("找到第二级模型下拉"));
            if (httpBox) {
                for (QTabWidget *tabs : window.findChildren<QTabWidget *>()) {
                    if (tabs->indexOf(panel) >= 0) {
                        tabs->setCurrentWidget(panel);
                        break;
                    }
                }
                window.activateWindow();
                window.raise();
                QApplication::setActiveWindow(&window);
                pump(100);
                const QString beforeModel = httpBox->currentText().trimmed();
                const int noticesBefore = noticeTexts(emptySession).size();
                bool probeSawDialog = false;
                httpBox->showPopup();
                pump(100);
                QWidget *popup = QApplication::activePopupWidget();
                check(popup != nullptr, QStringLiteral("下拉弹窗已打开"));
                QWidget *popupFocus = QApplication::focusWidget();
                QTimer::singleShot(0, [&probeSawDialog]() {
                    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!box)
                        return;
                    probeSawDialog = true;
                    for (QAbstractButton *button : box->buttons()) {
                        if (button->text() == QStringLiteral("Cancel")) {
                            button->click();
                            return;
                        }
                    }
                    box->reject();
                });
                if (auto *view = qobject_cast<QAbstractItemView *>(popupFocus)) {
                    const QModelIndex first = view->model()->index(0, 0);
                    const QPoint center = view->visualRect(first).center();
                    const QPoint global = view->viewport()->mapToGlobal(center);
                    QMouseEvent press(QEvent::MouseButtonPress, center, global,
                                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(view->viewport(), &press);
                    QMouseEvent release(QEvent::MouseButtonRelease, center, global,
                                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(view->viewport(), &release);
                }
                pump(100);
                check(probeSawDialog, QStringLiteral("真实下拉选择会弹出确认框"));
                check(httpBox->currentText().trimmed() == beforeModel,
                      QStringLiteral("取消后模型下拉回到原值"));
                settle();
                check(noticeTexts(emptySession).size() == noticesBefore,
                      QStringLiteral("取消后没有留下切换记录"));
            }
        }

        // ---- 场景 19：第一级后端下拉取消不留下记录 ----
        out << QStringLiteral("\n场景 19：第一级后端下拉取消不留下切换记录\n");
        {
            QComboBox *backBox = nullptr;
            for (QComboBox *combo : panel->findChildren<QComboBox *>()) {
                if (!combo->isEditable() && combo->count() > 1
                    && combo->itemText(0) == QStringLiteral("TRAE CLI"))
                    backBox = combo;
            }
            check(backBox != nullptr, QStringLiteral("找到第一级后端下拉"));
            if (backBox) {
                for (QTabWidget *tabs : window.findChildren<QTabWidget *>()) {
                    if (tabs->indexOf(panel) >= 0) {
                        tabs->setCurrentWidget(panel);
                        break;
                    }
                }
                window.activateWindow();
                window.raise();
                QApplication::setActiveWindow(&window);
                pump(100);
                const int beforeIndex = backBox->currentIndex();
                const int noticesBefore = noticeTexts(emptySession).size();
                bool probeSawDialog = false;
                backBox->showPopup();
                pump(100);
                QWidget *popupFocus = QApplication::focusWidget();
                QTimer::singleShot(0, [&probeSawDialog]() {
                    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!box)
                        return;
                    probeSawDialog = true;
                    for (QAbstractButton *button : box->buttons()) {
                        if (button->text() == QStringLiteral("Cancel")) {
                            button->click();
                            return;
                        }
                    }
                    box->reject();
                });
                if (auto *view = qobject_cast<QAbstractItemView *>(popupFocus)) {
                    const QModelIndex first = view->model()->index(0, 0);
                    const QPoint center = view->visualRect(first).center();
                    const QPoint global = view->viewport()->mapToGlobal(center);
                    QMouseEvent press(QEvent::MouseButtonPress, center, global,
                                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(view->viewport(), &press);
                    QMouseEvent release(QEvent::MouseButtonRelease, center, global,
                                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(view->viewport(), &release);
                }
                pump(100);
                check(probeSawDialog, QStringLiteral("第一级下拉选择会弹出确认框"));
                check(backBox->currentIndex() == beforeIndex,
                      QStringLiteral("取消后第一级下拉回到原值"));
                settle();
                check(noticeTexts(emptySession).size() == noticesBefore,
                      QStringLiteral("第一级取消后没有留下切换记录"));
            }
        }

        // ---- 场景 20：手动输入模型名后回车，先确认再切换 ----
        out << QStringLiteral("\n场景 20：手动输入模型名回车取消\n");
        {
            QComboBox *httpBox = nullptr;
            for (QComboBox *combo : panel->findChildren<QComboBox *>()) {
                if (combo->isEditable() && combo->toolTip().contains(QStringLiteral("model name")))
                    httpBox = combo;
            }
            if (httpBox) {
                for (QTabWidget *tabs : window.findChildren<QTabWidget *>()) {
                    if (tabs->indexOf(panel) >= 0) {
                        tabs->setCurrentWidget(panel);
                        break;
                    }
                }
                window.activateWindow();
                window.raise();
                QApplication::setActiveWindow(&window);
                pump(100);
                const QString beforeModel = httpBox->currentText().trimmed();
                const int noticesBefore = noticeTexts(emptySession).size();
                httpBox->lineEdit()->setFocus();
                pump(50);
                httpBox->lineEdit()->clear();
                for (const QChar ch : QStringLiteral("probe-typed-model")) {
                    QKeyEvent press(QEvent::KeyPress, ch.unicode(), Qt::NoModifier,
                                    QString(ch));
                    QApplication::sendEvent(httpBox->lineEdit(), &press);
                }
                pump(50);
                int editedCount = 0;
                const QMetaObject::Connection editedWatcher =
                    QObject::connect(panel, &AiPanel::httpModelEdited,
                                     [&editedCount](const QString &) { ++editedCount; });
                bool probeSawDialog = false;
                QTimer::singleShot(0, [&probeSawDialog]() {
                    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!box)
                        return;
                    probeSawDialog = true;
                    for (QAbstractButton *button : box->buttons()) {
                        if (button->text() == QStringLiteral("Cancel")) {
                            button->click();
                            return;
                        }
                    }
                    box->reject();
                });
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier,
                                QStringLiteral("\r"));
                QApplication::sendEvent(httpBox->lineEdit(), &enter);
                pump(200);
                check(probeSawDialog, QStringLiteral("回车会弹出确认框"));
                check(editedCount == 1, QStringLiteral("回车只提交一次模型变更"));
                settle();
                check(httpBox->currentText().trimmed() == beforeModel,
                      QStringLiteral("取消后模型下拉回到原值（回车）"));
                check(noticeTexts(emptySession).size() == noticesBefore,
                      QStringLiteral("取消后没有留下切换记录（回车）"));
                QObject::disconnect(editedWatcher);
            }
        }

        // ---- 场景 21：模型框输入未回车就切后端，输入被丢弃 ----
        out << QStringLiteral("\n场景 21：模型框输入后点后端下拉并取消\n");
        {
            QComboBox *httpBox = nullptr;
            QComboBox *backBox = nullptr;
            for (QComboBox *combo : panel->findChildren<QComboBox *>()) {
                if (combo->isEditable() && combo->toolTip().contains(QStringLiteral("model name")))
                    httpBox = combo;
                else if (!combo->isEditable() && combo->count() > 1
                         && combo->itemText(0) == QStringLiteral("TRAE CLI"))
                    backBox = combo;
            }
            if (httpBox && backBox) {
                for (QTabWidget *tabs : window.findChildren<QTabWidget *>()) {
                    if (tabs->indexOf(panel) >= 0) {
                        tabs->setCurrentWidget(panel);
                        break;
                    }
                }
                window.activateWindow();
                window.raise();
                QApplication::setActiveWindow(&window);
                pump(100);
                const QString beforeModel = httpBox->currentText().trimmed();
                const int noticesBefore = noticeTexts(emptySession).size();
                httpBox->lineEdit()->setFocus();
                pump(50);
                httpBox->lineEdit()->clear();
                for (const QChar ch : QStringLiteral("probe-typed-two")) {
                    QKeyEvent press(QEvent::KeyPress, ch.unicode(), Qt::NoModifier,
                                    QString(ch));
                    QApplication::sendEvent(httpBox->lineEdit(), &press);
                }
                pump(50);
                bool probeSawDialog = false;
                backBox->showPopup();
                pump(100);
                QWidget *popupFocus = QApplication::focusWidget();
                QTimer::singleShot(0, [&probeSawDialog]() {
                    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!box)
                        return;
                    probeSawDialog = true;
                    for (QAbstractButton *button : box->buttons()) {
                        if (button->text() == QStringLiteral("Cancel")) {
                            button->click();
                            return;
                        }
                    }
                    box->reject();
                });
                if (auto *view = qobject_cast<QAbstractItemView *>(popupFocus)) {
                    const QModelIndex first = view->model()->index(0, 0);
                    const QPoint center = view->visualRect(first).center();
                    const QPoint global = view->viewport()->mapToGlobal(center);
                    QMouseEvent press(QEvent::MouseButtonPress, center, global,
                                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(view->viewport(), &press);
                    QMouseEvent release(QEvent::MouseButtonRelease, center, global,
                                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(view->viewport(), &release);
                }
                pump(200);
                check(probeSawDialog, QStringLiteral("切换后端时会弹出确认框"));
                check(httpBox->currentText().trimmed() == beforeModel,
                      QStringLiteral("未回车的模型输入在失焦后被丢弃"));
                settle();
                check(noticeTexts(emptySession).size() == noticesBefore,
                      QStringLiteral("取消后端切换后没有留下切换记录"));
            }
        }

        aiProbeCancelRequest(window); // 别让请求在窗口析构时还挂着
        QObject::disconnect(watcher);
        pump(200);
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}