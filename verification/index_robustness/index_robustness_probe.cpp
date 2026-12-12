// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 场景探针：验证索引的健壮性。
//   场景 1：正常建索引，结果会被应用
//   场景 2：索引进行中关闭目录，迟到的索引结果必须被丢弃
//   场景 3：进度条文字与分子/分母
//   场景 4：多语言 mock 工程的符号解析与跳转
//   场景 5：逐文件实时落盘、关窗取消、下次打开续做
//   场景 6：选择"否"放弃未完成的索引
//   场景 7：「添加索引」中途退出后续做并并入主索引
//   场景 8：索引中切换到另一个目录，旧任务被取消
//   场景 9：跳过后缀像源码、内容却是二进制的文件
//   场景 10：更新索引后清除二进制文件的旧关键词
//
// 用法：QT_QPA_PLATFORM=offscreen ./index_robustness_probe

#include "CodeEditor.h"
#include "IndexBuilder.h"
#include "MainWindow.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPair>
#include <QProgressBar>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>

#include <functional>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

// 驱动主事件循环，直到 cond 成立或超时
static bool waitFor(const std::function<bool()> &cond, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!cond()) {
        if (timer.elapsed() > timeoutMs)
            return false;
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
}

// 空转事件循环一会儿，让收尾的后台扫描等任务跑完，避免退出时线程池被拖住
static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
}

// m_indexProgress 是主窗口里唯一的进度条
static QProgressBar *indexProgress(MainWindow *window)
{
    return window->findChild<QProgressBar *>();
}

static QAction *findAction(MainWindow *window, const QString &text)
{
    const QList<QAction *> actions = window->findChildren<QAction *>();
    for (QAction *action : actions) {
        if (action->text().contains(text))
            return action;
    }
    return nullptr;
}

// 左侧工程目录树：单列且隐藏表头（其余 QTreeWidget 是符号面板/搜索结果）
static QTreeWidget *projectTree(MainWindow *window)
{
    const QList<QTreeWidget *> trees = window->findChildren<QTreeWidget *>();
    for (QTreeWidget *tree : trees) {
        if (tree->columnCount() == 1 && tree->isHeaderHidden())
            return tree;
    }
    return nullptr;
}

// 状态栏里所有标签的文本拼起来（含永久 widget 与临时消息）
static QString statusBarText(MainWindow *window)
{
    QString text = window->statusBar()->currentMessage();
    const QList<QLabel *> labels = window->statusBar()->findChildren<QLabel *>();
    for (QLabel *label : labels) {
        if (!label->text().isEmpty())
            text += QLatin1Char('|') + label->text();
    }
    return text;
}

static QTreeWidgetItem *findTreeItem(QTreeWidgetItem *parent, const QString &needle)
{
    if (!parent)
        return nullptr;
    if (parent->text(0).contains(needle))
        return parent;
    for (int i = 0; i < parent->childCount(); ++i) {
        if (QTreeWidgetItem *hit = findTreeItem(parent->child(i), needle))
            return hit;
    }
    return nullptr;
}

static QTreeWidgetItem *findTreeMark(QTreeWidget *tree, const QString &needle)
{
    if (!tree)
        return nullptr;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        if (QTreeWidgetItem *hit = findTreeItem(tree->topLevelItem(i), needle))
            return hit;
    }
    return nullptr;
}

// 按绝对路径递归查找目录树节点
static QTreeWidgetItem *findTreeItemByPath(QTreeWidgetItem *item, const QString &absPath)
{
    if (!item)
        return nullptr;
    if (QDir(item->data(0, Qt::UserRole).toString()).absolutePath() == absPath)
        return item;
    for (int i = 0; i < item->childCount(); ++i) {
        if (QTreeWidgetItem *hit = findTreeItemByPath(item->child(i), absPath))
            return hit;
    }
    return nullptr;
}

// 打开某目录节点的右键菜单，记录每项的「文字 + 是否可用」后关闭
static QList<QPair<QString, bool>> contextMenuItems(MainWindow *window, const QString &dirPath)
{
    QList<QPair<QString, bool>> items;
    QTreeWidget *tree = projectTree(window);
    if (!tree)
        return items;

    const QString abs = QDir(dirPath).absolutePath();
    QTreeWidgetItem *target = nullptr;
    for (int i = 0; i < tree->topLevelItemCount() && !target; ++i)
        target = findTreeItemByPath(tree->topLevelItem(i), abs);
    if (!target)
        return items;

    if (QTreeWidgetItem *parent = target->parent())
        tree->expandItem(parent);
    tree->scrollToItem(target);
    const QPoint pos = tree->visualItemRect(target).center();

    QTimer::singleShot(100, [&items]() {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu)
            return;
        for (QAction *action : menu->actions())
            items.append({action->text(), action->isEnabled()});
        menu->close();
    });
    QMetaObject::invokeMethod(window, "showTreeContextMenu", Qt::DirectConnection,
                              Q_ARG(QPoint, pos));
    return items;
}

// 打开某目录节点的右键菜单并取第一项文字（菜单随即关闭）
static QString contextMenuFirstItem(MainWindow *window, const QString &dirPath)
{
    const QList<QPair<QString, bool>> items = contextMenuItems(window, dirPath);
    return items.isEmpty() ? QString() : items.first().first;
}

// 预置一个空的落盘索引，使「重建索引」菜单项可用（projectHasIndex() 为真）
static void seedIndexFile(const QString &dir)
{
    IndexBuilder::writeProjectIndex(dir, ProjectIndex());
}

static void populateProjectDir(const QString &dir, int fileCount)
{
    QDir().mkpath(dir);
    for (int i = 0; i < fileCount; ++i) {
        QFile file(QDir(dir).filePath(QStringLiteral("mod%1.c").arg(i)));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            continue;
        file.write(QStringLiteral("#include <stdio.h>\n"
                                  "int func%1(int x) { return x + %1; }\n"
                                  "struct S%1 { int a; };\n")
                       .arg(i)
                       .toUtf8());
        file.close();
    }
}

// 场景 1：正向对照 —— 正常建索引，结果落地，"关闭目录"全程可用性正确
static void scenarioIndexCompletes(MainWindow *window, const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 1：正常建索引会应用结果（正向对照）\n");
    out.flush();

    seedIndexFile(dir);
    window->openProjectDirectory(dir);

    QAction *closeDir = findAction(window, QStringLiteral("Close Directory"));
    check(closeDir != nullptr, QStringLiteral("找到「关闭目录」菜单项"));
    check(closeDir && closeDir->isEnabled(), QStringLiteral("打开目录后「关闭目录」可用"));

    // 用真实入口（「重建索引」菜单项）触发建索引
    QAction *rebuild = findAction(window, QStringLiteral("Rebuild Index"));
    check(rebuild && rebuild->isEnabled(), QStringLiteral("「重建索引」可用"));
    if (rebuild)
        rebuild->trigger();
    check(closeDir && !closeDir->isEnabled(), QStringLiteral("索引期间「关闭目录」被禁用"));

    // 索引期间：目录节点旁显示"正在创建索引"，窗口底部显示目录完整路径
    QTreeWidget *tree = projectTree(window);
    QTreeWidgetItem *rootItem = tree ? tree->topLevelItem(0) : nullptr;
    const QString absDir = QDir(dir).absolutePath();
    check(rootItem && rootItem->text(0).contains(QStringLiteral("Creating index")),
          QStringLiteral("索引期间根节点显示「正在创建索引」：")
              + (rootItem ? rootItem->text(0) : QStringLiteral("<无>")));
    check(statusBarText(window).contains(absDir),
          QStringLiteral("索引期间窗口底部显示目录完整路径：") + statusBarText(window));

    const bool done = waitFor([window]() {
        QProgressBar *bar = indexProgress(window);
        return bar && !bar->isVisible();
    }, 60000);
    check(done, QStringLiteral("索引任务在超时前结束"));

    check(rootItem && !rootItem->text(0).contains(QStringLiteral("Creating index")),
          QStringLiteral("索引结束后节点标记被清除：")
              + (rootItem ? rootItem->text(0) : QStringLiteral("<无>")));
    check(!statusBarText(window).contains(absDir),
          QStringLiteral("索引结束后底部不再显示该路径：") + statusBarText(window));

    check(contextMenuFirstItem(window, dir) == QStringLiteral("Update Index"),
          QStringLiteral("已建索引的目录，右键菜单首项为「更新索引」"));

    // 进度条隐藏与完成状态写入是两个先后事件，等状态栏落定再断言，避免采样早于写入
    waitFor([window]() {
        return window->statusBar()->currentMessage().contains(QStringLiteral("Index complete"));
    }, 5000);
    check(window->statusBar()->currentMessage().contains(QStringLiteral("Index complete")),
          QStringLiteral("状态栏报告索引完成：") + window->statusBar()->currentMessage());
    check(closeDir && closeDir->isEnabled(), QStringLiteral("索引结束后「关闭目录」恢复可用"));
}

// 场景 2：索引进行中关闭目录 —— 迟到的结果必须被丢弃，且状态能正常复位
static void scenarioCloseDuringIndexing(MainWindow *window, const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 2：索引中关闭目录，迟到的结果被丢弃\n");
    out.flush();

    seedIndexFile(dir);
    window->openProjectDirectory(dir);

    QAction *closeDir = findAction(window, QStringLiteral("Close Directory"));
    check(closeDir && closeDir->isEnabled(), QStringLiteral("打开目录后「关闭目录」可用"));

    // 用真实入口（「重建索引」菜单项）触发建索引
    QAction *rebuild = findAction(window, QStringLiteral("Rebuild Index"));
    if (rebuild)
        rebuild->trigger();
    check(closeDir && !closeDir->isEnabled(), QStringLiteral("索引期间「关闭目录」被禁用"));

    // 模拟竞态：直接调用槽（绕过被禁用的菜单项），在任务完成前关闭目录
    check(QMetaObject::invokeMethod(window, "closeDirectory"), QStringLiteral("Close Directory"));

    const bool done = waitFor([window]() {
        QProgressBar *bar = indexProgress(window);
        return bar && !bar->isVisible();
    }, 60000);
    check(done, QStringLiteral("索引任务在超时前结束（状态已复位，不卡在“正在建立索引”）"));

    const QString message = window->statusBar()->currentMessage();
    check(!message.contains(QStringLiteral("Index complete")),
          QStringLiteral("迟到的索引结果未被应用：") + message);
    check(window->windowTitle() == QStringLiteral("HandHammer"),
          QStringLiteral("窗口标题已复位：") + window->windowTitle());
    check(closeDir && !closeDir->isEnabled(), QStringLiteral("无目录时「关闭目录」保持禁用"));
}

// 场景 3：索引进度 —— 进度条应从"不确定型"切换为确定型，数值随文件推进
static void scenarioProgress(MainWindow *window, const QString &dir, int expectedFiles)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 3：索引进度\n");
    out.flush();

    seedIndexFile(dir);
    window->openProjectDirectory(dir);

    QAction *rebuild = findAction(window, QStringLiteral("Rebuild Index"));
    if (rebuild)
        rebuild->trigger();

    QProgressBar *bar = indexProgress(window);
    check(bar != nullptr, QStringLiteral("找到进度条"));

    bool determinate = false;   // 是否出现过确定型区间
    bool advanced = false;      // 数值是否真的推进过
    int seenMaximum = -1;
    int lastValue = -1;
    bool monotonic = true;
    QString determinateText;

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 120000) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        if (!bar)
            break;

        if (bar->isVisible() && bar->maximum() > 0) {
            determinate = true;
            seenMaximum = bar->maximum();
            if (determinateText.isEmpty() || bar->value() > 0)
                determinateText = bar->text();
            if (bar->value() > 0)
                advanced = true;
            if (bar->value() < lastValue)
                monotonic = false;
            lastValue = bar->value();
        }
        if (determinate && bar->value() >= bar->maximum())
            break;
        if (!bar->isVisible() && determinate)
            break;
    }

    check(determinate, QStringLiteral("进度条切换为确定型（最大值 > 0）"));
    check(seenMaximum == expectedFiles,
          QStringLiteral("总数等于待解析文件数（= %1，期望 %2）").arg(seenMaximum).arg(expectedFiles));
    check(advanced, QStringLiteral("进度数值随解析推进（最大 %1）").arg(lastValue));
    check(monotonic, QStringLiteral("进度只增不减"));
    check(bar && bar->isTextVisible(), QStringLiteral("进度条内显示文字"));
    check(determinateText.contains(QStringLiteral("/ %1").arg(expectedFiles)),
          QStringLiteral("文字包含分子/分母文件数：") + determinateText);
    // 同样等状态栏写入完成状态后再断言
    waitFor([window]() {
        return window->statusBar()->currentMessage().contains(QStringLiteral("Index complete"));
    }, 5000);
    check(window->statusBar()->currentMessage().contains(QStringLiteral("Index complete")),
          QStringLiteral("完成后报告索引完成：") + window->statusBar()->currentMessage());
}

#ifndef HANDHAMMER_SOURCE_DIR
#define HANDHAMMER_SOURCE_DIR "."
#endif

// mock 工程位于源码树的 verification/mixed_languages/mockproj
static QString mixedProjectFixture()
{
    return QStringLiteral(HANDHAMMER_SOURCE_DIR "/verification/mixed_languages/mockproj");
}

static bool copyDirectory(const QString &source, const QString &target)
{
    const QDir src(source);
    if (!src.exists())
        return false;

    QDir().mkpath(target);
    bool ok = true;
    const QFileInfoList entries =
        src.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : entries) {
        const QString dest = QDir(target).filePath(entry.fileName());
        if (entry.isDir())
            ok = copyDirectory(entry.absoluteFilePath(), dest) && ok;
        else
            ok = QFile::copy(entry.absoluteFilePath(), dest) && ok;
    }
    return ok;
}

// 关键词列表是四列（名称/类型/文件/行）的 QTreeView
static QTreeView *keywordView(MainWindow *window)
{
    const QList<QTreeView *> views = window->findChildren<QTreeView *>();
    for (QTreeView *view : views) {
        if (view->model() && view->model()->columnCount() == 4)
            return view;
    }
    return nullptr;
}

static QModelIndex findKeyword(QTreeView *view, const QString &name, const QString &file, int line)
{
    QAbstractItemModel *model = view ? view->model() : nullptr;
    if (!model)
        return QModelIndex();

    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->index(row, 0).data().toString() != name)
            continue;
        if (model->index(row, 2).data().toString() != file)
            continue;
        if (model->index(row, 3).data().toInt() != line)
            continue;
        return model->index(row, 0);
    }
    return QModelIndex();
}

static CodeEditor *visibleEditor(MainWindow *window)
{
    const QList<CodeEditor *> editors = window->findChildren<CodeEditor *>();
    for (CodeEditor *editor : editors) {
        if (editor->isVisible())
            return editor;
    }
    return nullptr;
}

static void checkJump(MainWindow *window, const QString &root, const QString &file, int line,
                      const QString &label)
{
    CodeEditor *editor = visibleEditor(window);
    const QString actualFile =
        editor ? QFileInfo(editor->filePath()).absoluteFilePath() : QStringLiteral("<无>");
    const int actualLine = editor ? editor->textCursor().blockNumber() + 1 : 0;
    const bool ok = editor
        && actualFile == QFileInfo(QDir(root).absoluteFilePath(file)).absoluteFilePath()
        && actualLine == line;
    check(ok, QStringLiteral("跳转到 %1 → %2:%3（实际 %4:%5）")
                  .arg(label, file)
                  .arg(line)
                  .arg(editor ? QDir(root).relativeFilePath(editor->filePath())
                              : QStringLiteral("<无>"))
                  .arg(actualLine));
}

// 「当前文件符号」面板是三列（名称/类型/行）且首列表头为“名称”的 QTreeWidget
static QTreeWidget *symbolPanel(MainWindow *window)
{
    const QList<QTreeWidget *> trees = window->findChildren<QTreeWidget *>();
    for (QTreeWidget *tree : trees) {
        if (tree->columnCount() == 3 && tree->headerItem()
            && tree->headerItem()->text(0) == QStringLiteral("Name"))
            return tree;
    }
    return nullptr;
}

static QTreeWidgetItem *findSymbolItem(QTreeWidget *tree, const QString &name)
{
    if (!tree)
        return nullptr;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = tree->topLevelItem(i);
        if (item->text(0) == name)
            return item;
    }
    return nullptr;
}

// 场景 4：多语言 mock 工程的符号解析与跳转
static void scenarioMixedProject(MainWindow *window, const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 4：多语言 mock 工程的符号解析与跳转\n");
    out.flush();

    const QString fixture = mixedProjectFixture();
    check(QDir(fixture).exists(), QStringLiteral("找到 mock 工程：") + fixture);
    check(copyDirectory(fixture, dir), QStringLiteral("复制 mock 工程到临时目录"));

    seedIndexFile(dir);
    window->openProjectDirectory(dir);

    QAction *rebuild = findAction(window, QStringLiteral("Rebuild Index"));
    if (rebuild)
        rebuild->trigger();

    // 落盘索引从空变为有记录，说明重建结果已写入
    const bool done = waitFor([window, &dir]() {
        return window->statusBar()->currentMessage().contains(QStringLiteral("Index complete"))
            && !IndexBuilder::readProjectIndex(dir).records.isEmpty();
    }, 60000);
    check(done, QStringLiteral("多语言工程索引在超时前完成"));

    const ProjectIndex index = IndexBuilder::readProjectIndex(dir);
    const auto has = [&index](const QString &name, const QString &kind) {
        for (const KeywordRecord &record : index.records) {
            if (record.name != name)
                continue;
            if (kind.isEmpty() || record.kind == kind)
                return true;
        }
        return false;
    };

    struct Expect {
        const char *name;
        const char *kind;
    };
    const QVector<Expect> expects = {
        {"OrderService", "Class"},   {"total", "Method"},        {"reset", "Method"},
        {"build_order", "Function"}, {"OrderApp", "Class"},      {"run", "Function"},
        {"Order", "Class"},          {"__init__", "Function"},    {"sum", "Function"},
        {"Cart", "Class"},           {"add", "Method"},           {"renderCart", "Function"},
        {"formatPrice", "Function"}, {"Server", "Struct"},        {"NewServer", "Function"},
        {"Start", "Function"},       {"legacy_add", ""},
    };
    for (const Expect &expect : expects) {
        const QString name = QString::fromLatin1(expect.name);
        const QString kind = QString::fromLatin1(expect.kind);
        check(has(name, kind), QStringLiteral("索引到 %1（%2）")
                                   .arg(name, kind.isEmpty() ? QStringLiteral("任意类型") : kind));
    }

    // ---- 从关键词列表双击跳转（走真实的 openKeyword 连接）----
    QTreeView *keywords = keywordView(window);
    check(keywords != nullptr, QStringLiteral("找到关键词列表"));

    struct Jump {
        const char *name;
        const char *file;
        int line;
    };
    const QVector<Jump> jumps = {
        {"build_order", "python/app/main.py", 4},
        {"OrderService", "java/com/example/OrderService.java", 5},
        {"reset", "java/com/example/OrderService.java", 16},
        {"Start", "go/main.go", 13},
        {"renderCart", "js/src/index.js", 17},
        {"legacy_add", "c/legacy.c", 3},
    };
    for (const Jump &jump : jumps) {
        const QString name = QString::fromLatin1(jump.name);
        const QString file = QString::fromLatin1(jump.file);
        const QModelIndex index = findKeyword(keywords, name, file, jump.line);
        check(index.isValid(), QStringLiteral("关键词列表包含 %1").arg(name));
        if (!index.isValid())
            continue;

        keywords->doubleClicked(index);
        pump(200);
        checkJump(window, dir, file, jump.line, name);
    }

    // ---- 「当前文件符号」面板：列出本文件符号，双击可跳转 ----
    const QModelIndex classIndex =
        findKeyword(keywords, QStringLiteral("OrderService"),
                    QStringLiteral("java/com/example/OrderService.java"), 5);
    if (classIndex.isValid()) {
        keywords->doubleClicked(classIndex);
        pump(300);
    }

    QTreeWidget *symbols = symbolPanel(window);
    check(symbols != nullptr, QStringLiteral("找到“当前文件符号”面板"));
    check(findSymbolItem(symbols, QStringLiteral("total")) != nullptr,
          QStringLiteral("符号面板列出 total"));
    check(findSymbolItem(symbols, QStringLiteral("reset")) != nullptr,
          QStringLiteral("符号面板列出 reset"));

    QTreeWidgetItem *totalItem = findSymbolItem(symbols, QStringLiteral("total"));
    check(totalItem && totalItem->text(2) == QStringLiteral("8"),
          QStringLiteral("total 行号为 8"));
    if (totalItem) {
        symbols->itemDoubleClicked(totalItem, 0);
        pump(200);
        checkJump(window, dir, QStringLiteral("java/com/example/OrderService.java"), 8,
                  QStringLiteral("符号面板 total"));
    }
}

// 「索引未完成」询问框的自动应答：gResumePromptSeen 记录是否真的弹过框
static bool gResumePromptSeen = false;
static QList<QTimer *> gPromptTimers;

static void armResumePromptAnswer(const QString &buttonText)
{
    gResumePromptSeen = false;

    // 清掉上一轮遗留的应答定时器：否则它们可能在后续场景的弹框上误点按钮或关闭弹框
    for (QTimer *timer : gPromptTimers) {
        timer->stop();
        timer->deleteLater();
    }
    gPromptTimers.clear();

    const auto arm = [buttonText](int delayMs, bool closeFallback) {
        auto *timer = new QTimer(qApp);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, qApp, [buttonText, closeFallback, timer]() {
            gPromptTimers.removeAll(timer);
            timer->deleteLater();

            QWidget *modal = QApplication::activeModalWidget();
            if (closeFallback) {
                // 兜底：万一没答上，别让探针卡死在模态框里
                if (modal)
                    modal->close();
                return;
            }

            auto *box = qobject_cast<QMessageBox *>(modal);
            if (!box)
                return;
            gResumePromptSeen = true;

            const QList<QAbstractButton *> buttons = box->buttons();
            for (QAbstractButton *button : buttons) {
                if (button->text() == buttonText) {
                    button->click();
                    return;
                }
            }
            box->reject();
        });
        gPromptTimers.append(timer);
        timer->start(delayMs);
    };

    arm(100, false);
    arm(500, false);
    arm(1500, false);
    arm(5000, true);
}

// 触发重建，并等待索引真正开始逐文件落盘（至少 minFiles 个文件块完成）
static bool triggerAndWaitPartial(MainWindow *window, const QString &dir, int minFiles)
{
    QAction *rebuild = findAction(window, QStringLiteral("Rebuild Index"));
    if (!rebuild || !rebuild->isEnabled())
        return false;
    rebuild->trigger();

    return waitFor([&dir, minFiles]() {
        const ProjectIndex partial = IndexBuilder::readProjectIndex(dir);
        return partial.exists && !partial.complete
            && partial.completedFiles.size() >= minFiles;
    }, 120000);
}

// 场景 5：索引逐文件实时落盘；索引中途关窗应尽快收尾；下次打开选择"是"续做
static void scenarioRealtimeAndResume(const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 5：索引实时落盘 + 关窗取消 + 下次打开续做\n");
    out.flush();

    const int fileCount = 1500;
    populateProjectDir(dir, fileCount);
    seedIndexFile(dir);

    MainWindow cancelWindow;
    cancelWindow.show();
    cancelWindow.openProjectDirectory(dir);

    const bool partial = triggerAndWaitPartial(&cancelWindow, dir, 10);
    check(partial, QStringLiteral("索引过程中已实时落盘（未完成 + 已有完整文件块）"));
    if (!partial) {
        cancelWindow.close();
        return;
    }

    const ProjectIndex before = IndexBuilder::readProjectIndex(dir);
    check(!before.complete, QStringLiteral("中途的索引被标记为未完成"));
    check(!before.records.isEmpty(),
          QStringLiteral("中途已落盘 %1 条关键词").arg(before.records.size()));
    check(before.completedFiles.size() < fileCount,
          QStringLiteral("索引尚未跑完（已完成 %1 / %2）")
              .arg(before.completedFiles.size())
              .arg(fileCount));

    // 点窗口右上角 X：先协作式取消后台索引，收尾后窗口才真正隐藏
    QElapsedTimer closeTimer;
    closeTimer.start();
    cancelWindow.close();
    const bool hidden = waitFor([&cancelWindow]() { return !cancelWindow.isVisible(); }, 30000);
    check(hidden, QStringLiteral("关窗后窗口在超时前隐藏（索引已取消收尾）"));
    check(closeTimer.elapsed() < 30000,
          QStringLiteral("取消并收尾耗时 %1 ms").arg(closeTimer.elapsed()));

    const ProjectIndex afterCancel = IndexBuilder::readProjectIndex(dir);
    check(afterCancel.exists && !afterCancel.complete,
          QStringLiteral("取消后索引仍为未完成状态，已完成部分保留"));
    check(afterCancel.completedFiles.size() < fileCount,
          QStringLiteral("取消确实中断了索引（已完成 %1 / %2）")
              .arg(afterCancel.completedFiles.size())
              .arg(fileCount));

    // 下次打开：应询问"上次创建索引未完成，是否继续？"，选择"是"后从断点续做
    MainWindow resumeWindow;
    resumeWindow.show();
    armResumePromptAnswer(QStringLiteral("Yes"));
    resumeWindow.openProjectDirectory(dir);
    check(gResumePromptSeen, QStringLiteral("打开未完成索引的目录时弹出续做询问"));
    check(resumeWindow.statusBar()->currentMessage().contains(QStringLiteral("Continuing indexing")),
          QStringLiteral("状态栏提示继续建立索引：")
              + resumeWindow.statusBar()->currentMessage());

    // 续做期间后台工程扫描也刚启动：进度条右侧不应再出现扫描提示
    const QString resumeStatus = statusBarText(&resumeWindow);
    check(resumeStatus.contains(QStringLiteral("Creating index: "))
              && !resumeStatus.contains(QStringLiteral("Scanning files")),
          QStringLiteral("续做索引时进度条右侧不再显示提示语：") + resumeStatus);

    const bool finished = waitFor([&dir, &resumeWindow]() {
        return resumeWindow.statusBar()->currentMessage().contains(QStringLiteral("Index complete"))
            && IndexBuilder::readProjectIndex(dir).complete;
    }, 180000);
    check(finished, QStringLiteral("续做在超时前完成，索引标记为完整"));

    const ProjectIndex resumed = IndexBuilder::readProjectIndex(dir);
    check(resumed.files.size() == fileCount,
          QStringLiteral("完成后的文件清单为 %1 个（期望 %2）")
              .arg(resumed.files.size())
              .arg(fileCount));
    check(!resumed.records.isEmpty(), QStringLiteral("续做后索引有 %1 条关键词")
                                          .arg(resumed.records.size()));

    // 续做不能把已完成文件的记录重复追加
    QSet<QString> keys;
    bool duplicate = false;
    for (const KeywordRecord &record : resumed.records) {
        const QString key = QStringLiteral("%1|%2|%3|%4")
                                .arg(record.name, record.kind)
                                .arg(record.file)
                                .arg(record.line);
        if (keys.contains(key))
            duplicate = true;
        keys.insert(key);
    }
    check(!duplicate, QStringLiteral("续做后没有重复记录"));

    // 取消前已完成的文件，其记录必须原样保留
    if (!before.completedFiles.isEmpty()) {
        const QString sample = before.completedFiles.first();
        bool found = false;
        for (const KeywordRecord &record : resumed.records) {
            if (record.file == sample) {
                found = true;
                break;
            }
        }
        check(found, QStringLiteral("取消前已完成的 %1 记录仍在索引中").arg(sample));
    }

    resumeWindow.close();
}

// 场景 6：询问框选择"否"应放弃未完成的索引（删除文件、不载入任何关键词）
static void scenarioAbandonIncompleteIndex(const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 6：选择“否”放弃未完成的索引\n");
    out.flush();

    populateProjectDir(dir, 600);
    seedIndexFile(dir);

    MainWindow cancelWindow;
    cancelWindow.show();
    cancelWindow.openProjectDirectory(dir);
    const bool partial = triggerAndWaitPartial(&cancelWindow, dir, 5);
    check(partial, QStringLiteral("索引已开始落盘，可制造未完成状态"));
    cancelWindow.close();
    waitFor([&cancelWindow]() { return !cancelWindow.isVisible(); }, 30000);

    const ProjectIndex partialIndex = IndexBuilder::readProjectIndex(dir);
    check(partialIndex.exists && !partialIndex.complete,
          QStringLiteral("准备出未完成的索引"));

    MainWindow window;
    window.show();
    armResumePromptAnswer(QStringLiteral("No"));
    window.openProjectDirectory(dir);
    check(gResumePromptSeen, QStringLiteral("打开未完成索引的目录时弹出续做询问"));
    check(!QFileInfo::exists(IndexBuilder::indexPathFor(dir)),
          QStringLiteral("选择“否”后未完成的索引文件被删除"));

    QTreeView *keywords = keywordView(&window);
    check(keywords && keywords->model() && keywords->model()->rowCount() == 0,
          QStringLiteral("选择“否”后不载入任何关键词"));
    check(window.statusBar()->currentMessage().contains(QStringLiteral("Discarded the incomplete index")),
          QStringLiteral("状态栏报告已放弃：") + window.statusBar()->currentMessage());

    window.close();
}

// 场景 7：右键「添加索引」中途退出 —— 下次打开应提示续做，选择"是"后并入主索引
static void scenarioResumeAddDirectoryIndex(const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 7：添加索引中途退出后续做\n");
    out.flush();

    const QString subDir = QDir(dir).filePath(QStringLiteral("nuttx"));
    const int subFiles = 800;
    populateProjectDir(subDir, subFiles);
    // 主索引先存在（空索引即可），「添加索引」菜单项才可用
    seedIndexFile(dir);

    MainWindow cancelWindow;
    cancelWindow.show();
    gResumePromptSeen = false;
    cancelWindow.openProjectDirectory(dir);
    check(!gResumePromptSeen, QStringLiteral("主索引完整且无续做任务时不弹续做询问"));
    check(contextMenuFirstItem(&cancelWindow, subDir) == QStringLiteral("Add to Index"),
          QStringLiteral("未建索引的子目录，右键菜单首项为「添加索引」"));

    const bool invoked = QMetaObject::invokeMethod(&cancelWindow, "addDirectoryToIndex",
                                                   Q_ARG(QString, subDir));
    check(invoked, QStringLiteral("已触发「添加索引」"));

    // 添加索引期间：目标子目录节点旁显示"正在创建索引"，窗口底部显示该目录完整路径
    const QString absSubDir = QDir(subDir).absolutePath();
    QTreeWidget *addTree = projectTree(&cancelWindow);
    QTreeWidgetItem *markedItem = findTreeMark(addTree, QStringLiteral("Creating index"));
    check(markedItem != nullptr, QStringLiteral("目标子目录节点旁显示「正在创建索引」：")
                                     + (markedItem ? markedItem->text(0)
                                                   : QStringLiteral("<无>")));
    check(statusBarText(&cancelWindow).contains(absSubDir),
          QStringLiteral("窗口底部显示子目录完整路径：") + statusBarText(&cancelWindow));

    const bool partialWritten = waitFor([&dir]() {
        const PendingIndex pending = IndexBuilder::readPendingIndex(dir);
        return pending.exists && !pending.complete && pending.completedFiles.size() >= 5;
    }, 120000);
    check(partialWritten, QStringLiteral("添加索引已逐文件实时落盘到续做文件"));
    if (!partialWritten) {
        cancelWindow.close();
        return;
    }

    const PendingIndex beforeClose = IndexBuilder::readPendingIndex(dir);
    check(beforeClose.files.size() == subFiles,
          QStringLiteral("续做文件记录了完整任务清单（%1 个文件）").arg(beforeClose.files.size()));
    check(beforeClose.completedFiles.size() < subFiles,
          QStringLiteral("添加索引尚未跑完（已完成 %1 / %2）")
              .arg(beforeClose.completedFiles.size())
              .arg(subFiles));

    // 关窗退出：后台任务被取消，续做文件保留
    cancelWindow.close();
    const bool hidden = waitFor([&cancelWindow]() { return !cancelWindow.isVisible(); }, 30000);
    check(hidden, QStringLiteral("添加索引进行中关窗能及时收尾"));
    check(IndexBuilder::readPendingIndex(dir).exists,
          QStringLiteral("关窗后续做文件仍在，供下次打开续做"));

    // 下次打开：应提示"上次创建索引未完成，是否继续？"，选"是"接着做
    MainWindow resumeWindow;
    resumeWindow.show();
    armResumePromptAnswer(QStringLiteral("Yes"));
    resumeWindow.openProjectDirectory(dir);
    check(gResumePromptSeen, QStringLiteral("打开目录时弹出添加索引的续做询问"));
    check(resumeWindow.statusBar()->currentMessage().contains(QStringLiteral("Continuing indexing")),
          QStringLiteral("状态栏提示继续建立索引：")
              + resumeWindow.statusBar()->currentMessage());

    const QString addResumeStatus = statusBarText(&resumeWindow);
    check(addResumeStatus.contains(QStringLiteral("Creating index: "))
              && !addResumeStatus.contains(QStringLiteral("Scanning files")),
          QStringLiteral("续做添加索引时进度条右侧不再显示提示语：") + addResumeStatus);

    // 续做期间同样显示目标目录的"正在创建索引"标记与完整路径
    QTreeWidget *resumeTree = projectTree(&resumeWindow);
    check(findTreeMark(resumeTree, QStringLiteral("Creating index")) != nullptr,
          QStringLiteral("续做期间目标子目录节点旁显示「正在创建索引」"));
    check(statusBarText(&resumeWindow).contains(absSubDir),
          QStringLiteral("续做期间窗口底部显示子目录完整路径：")
              + statusBarText(&resumeWindow));

    const bool merged = waitFor([&dir, &resumeWindow]() {
        return !IndexBuilder::readPendingIndex(dir).exists
            && resumeWindow.statusBar()->currentMessage().contains(QStringLiteral("Added to index"));
    }, 180000);
    check(merged, QStringLiteral("续做完成后自动并入主索引，续做文件被清理"));

    QTreeWidgetItem *leftMark = findTreeMark(resumeTree, QStringLiteral("Creating index"));
    check(leftMark == nullptr, QStringLiteral("续做完成后「正在创建索引」标记被清除：")
                                  + (leftMark ? leftMark->text(0)
                                              : QStringLiteral("<已清除>")));
    check(!statusBarText(&resumeWindow).contains(absSubDir),
          QStringLiteral("续做完成后底部不再显示该路径：") + statusBarText(&resumeWindow));

    check(contextMenuFirstItem(&resumeWindow, subDir) == QStringLiteral("Update Index"),
          QStringLiteral("已建索引的子目录，右键菜单首项为「更新索引」"));

    const ProjectIndex finalIndex = IndexBuilder::readProjectIndex(dir);
    check(finalIndex.complete, QStringLiteral("主索引仍为完整状态"));
    check(finalIndex.indexedDirs.contains(QStringLiteral("nuttx")),
          QStringLiteral("续做后 nuttx 被标记为已索引目录"));

    int recordsInSubDir = 0;
    for (const KeywordRecord &record : finalIndex.records) {
        if (record.file.startsWith(QStringLiteral("nuttx/")))
            ++recordsInSubDir;
    }
    // 每个 fixture 文件产出 3 条符号：函数、结构体、结构体字段
    check(recordsInSubDir == subFiles * 3,
          QStringLiteral("并入 %1 条 nuttx 关键词（期望 %2）")
              .arg(recordsInSubDir)
              .arg(subFiles * 3));

    resumeWindow.close();
}

// 场景 8：索引进行中打开另一个目录 —— 旧索引任务应被取消，旧索引保留未完成状态
static void scenarioSwitchDirectoryDuringIndex(MainWindow *window, const QString &oldDir,
                                               const QString &newDir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 8：索引中切换到另一个目录，旧任务被取消\n");
    out.flush();

    const int oldFiles = 900;
    populateProjectDir(oldDir, oldFiles);
    populateProjectDir(newDir, 5);
    seedIndexFile(oldDir);
    seedIndexFile(newDir);

    window->openProjectDirectory(oldDir);
    QAction *rebuild = findAction(window, QStringLiteral("Rebuild Index"));
    if (rebuild)
        rebuild->trigger();

    const bool partialWritten = waitFor([&oldDir]() {
        const ProjectIndex partial = IndexBuilder::readProjectIndex(oldDir);
        return partial.exists && !partial.complete && partial.completedFiles.size() >= 5;
    }, 120000);
    check(partialWritten, QStringLiteral("旧目录索引已开始并实时落盘"));
    if (!partialWritten)
        return;

    // 索引仍在跑时打开另一个目录：应先取消旧任务再切换
    QElapsedTimer switchTimer;
    switchTimer.start();
    window->openProjectDirectory(newDir);
    const qint64 elapsed = switchTimer.elapsed();

    check(window->windowTitle().contains(QDir(newDir).absolutePath()),
          QStringLiteral("已切换到新目录：") + window->windowTitle());
    check(elapsed < 30000, QStringLiteral("切换目录在 %1 ms 内完成（旧任务已收尾）").arg(elapsed));

    QProgressBar *bar = indexProgress(window);
    check(bar && !bar->isVisible(), QStringLiteral("旧索引任务的进度条已隐藏"));

    QTreeWidget *tree = projectTree(window);
    check(findTreeMark(tree, QStringLiteral("Creating index")) == nullptr,
          QStringLiteral("新目录树上没有残留的「正在创建索引」标记"));

    const ProjectIndex oldIndex = IndexBuilder::readProjectIndex(oldDir);
    check(oldIndex.exists && !oldIndex.complete,
          QStringLiteral("旧目录索引保持未完成状态，供下次续做"));
    check(oldIndex.completedFiles.size() < oldFiles,
          QStringLiteral("旧索引确实被中断（已完成 %1 / %2）")
              .arg(oldIndex.completedFiles.size())
              .arg(oldFiles));

    // 新目录仍可正常建立索引
    QAction *rebuildNew = findAction(window, QStringLiteral("Rebuild Index"));
    check(rebuildNew && rebuildNew->isEnabled(), QStringLiteral("切换后「重建索引」恢复可用"));
    if (rebuildNew)
        rebuildNew->trigger();
    const bool newDone = waitFor([window]() {
        QProgressBar *progress = indexProgress(window);
        return progress && !progress->isVisible();
    }, 60000);
    check(newDone, QStringLiteral("新目录的索引能正常跑完"));
    check(IndexBuilder::readProjectIndex(newDir).complete,
          QStringLiteral("新目录索引已写入且标记为完整"));
}

// 场景 9：后缀像源码、内容其实是二进制的文件（如加密的 .h）必须跳过
static void scenarioSkipBinaryFiles(const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 9：跳过二进制内容的源码后缀文件\n");
    out.flush();

    QDir().mkpath(dir);
    QFile text(QDir(dir).filePath(QStringLiteral("normal.c")));
    if (text.open(QIODevice::WriteOnly | QIODevice::Text)) {
        text.write("int normalFunc(void) { return 0; }\n");
        text.close();
    }

    QFile binary(QDir(dir).filePath(QStringLiteral("secret_config.h")));
    if (binary.open(QIODevice::WriteOnly)) {
        QByteArray junk(4096, '\0');
        for (int i = 0; i < junk.size(); ++i)
            junk[i] = char((i * 37 + 11) & 0xff);
        binary.write(junk);
        binary.close();
    }

    // 不含 NUL、但控制字符密集的二进制（按控制字符比例判定）
    QFile control(QDir(dir).filePath(QStringLiteral("weird.c")));
    if (control.open(QIODevice::WriteOnly)) {
        QByteArray junk(4096, '\0');
        for (int i = 0; i < junk.size(); ++i)
            junk[i] = char(1 + (i % 30));
        control.write(junk);
        control.close();
    }

    // 正常 UTF-8 文本（含中文）不应被误判为二进制
    QFile notes(QDir(dir).filePath(QStringLiteral("notes.md")));
    if (notes.open(QIODevice::WriteOnly | QIODevice::Text)) {
        notes.write(QStringLiteral("# 说明\n这是一个正常的 UTF-8 文档。\n").toUtf8());
        notes.close();
    }

    check(IndexBuilder::isBinaryFile(QDir(dir).filePath(QStringLiteral("secret_config.h"))),
          QStringLiteral("含 NUL 的 .h 判定为二进制"));
    check(IndexBuilder::isBinaryFile(QDir(dir).filePath(QStringLiteral("weird.c"))),
          QStringLiteral("控制字符密集的 .c 判定为二进制"));
    check(!IndexBuilder::isBinaryFile(QDir(dir).filePath(QStringLiteral("notes.md"))),
          QStringLiteral("正常 UTF-8 文档不判定为二进制"));

    const QStringList files = IndexBuilder::sourceFilesUnder(dir, dir);
    check(files.contains(QStringLiteral("normal.c"))
              && files.contains(QStringLiteral("notes.md")),
          QStringLiteral("正常源码与文档仍被扫描到"));
    check(!files.contains(QStringLiteral("secret_config.h"))
              && !files.contains(QStringLiteral("weird.c")),
          QStringLiteral("二进制内容的文件全部被扫描排除：") + files.join(QLatin1Char(',')));

    const DirectoryIndexResult result = IndexBuilder::build(dir);
    check(result.error.isEmpty(),
          QStringLiteral("建索引成功：") + result.error);

    bool binaryIndexed = false;
    for (const KeywordRecord &record : result.records) {
        if (record.file == QStringLiteral("secret_config.h")
            || record.file == QStringLiteral("weird.c")) {
            binaryIndexed = true;
            break;
        }
    }
    check(!binaryIndexed, QStringLiteral("二进制文件没有产生任何关键词"));

    const ProjectIndex saved = IndexBuilder::readProjectIndex(dir);
    check(saved.complete
              && !saved.files.contains(QStringLiteral("secret_config.h"))
              && !saved.files.contains(QStringLiteral("weird.c")),
          QStringLiteral("落盘索引的文件清单不含二进制文件"));
}

// 场景 10：旧索引里残留的二进制文件关键词，在「更新索引」后必须被清除
static void scenarioUpdateRemovesBinaryRecords(MainWindow *window, const QString &dir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 10：更新索引清除二进制文件的旧关键词\n");
    out.flush();

    const QString subDir = QDir(dir).filePath(QStringLiteral("sub"));
    QDir().mkpath(subDir);

    QFile normal(QDir(subDir).filePath(QStringLiteral("normal.c")));
    if (normal.open(QIODevice::WriteOnly | QIODevice::Text)) {
        normal.write("int freshFunc(void) { return 1; }\n");
        normal.close();
    }

    QFile secret(QDir(subDir).filePath(QStringLiteral("secret.h")));
    if (secret.open(QIODevice::WriteOnly)) {
        QByteArray junk(4096, '\0');
        for (int i = 0; i < junk.size(); ++i)
            junk[i] = char((i * 53 + 7) & 0xff);
        secret.write(junk);
        secret.close();
    }

    // 预置一份"旧版索引"：里面残留了二进制文件的记录
    ProjectIndex stale;
    stale.exists = true;
    stale.complete = true;
    stale.files << QStringLiteral("sub/normal.c") << QStringLiteral("sub/secret.h");
    KeywordRecord leaked;
    leaked.name = QStringLiteral("leaked_symbol");
    leaked.kind = QStringLiteral("Function");
    leaked.file = QStringLiteral("sub/secret.h");
    leaked.line = 3;
    KeywordRecord good;
    good.name = QStringLiteral("freshFunc");
    good.kind = QStringLiteral("Function");
    good.file = QStringLiteral("sub/normal.c");
    good.line = 1;
    stale.records << leaked << good;
    IndexBuilder::sortRecords(stale.records);
    check(IndexBuilder::writeProjectIndex(dir, stale),
          QStringLiteral("预置含二进制记录的旧索引"));

    window->openProjectDirectory(dir);
    QTreeView *keywords = keywordView(window);
    check(keywords && findKeyword(keywords, QStringLiteral("leaked_symbol"),
                                  QStringLiteral("sub/secret.h"), 3).isValid(),
          QStringLiteral("打开目录时载入了旧索引中的二进制关键词"));

    check(QMetaObject::invokeMethod(window, "addDirectoryToIndex", Q_ARG(QString, subDir)),
          QStringLiteral("触发子目录更新索引"));
    const bool done = waitFor([window]() {
        QProgressBar *bar = indexProgress(window);
        return bar && !bar->isVisible();
    }, 60000);
    check(done, QStringLiteral("更新索引在超时前结束"));
    pump(300);

    check(!findKeyword(keywords, QStringLiteral("leaked_symbol"),
                       QStringLiteral("sub/secret.h"), 3).isValid(),
          QStringLiteral("更新后二进制关键词已从列表移除"));
    check(findKeyword(keywords, QStringLiteral("freshFunc"),
                      QStringLiteral("sub/normal.c"), 1).isValid(),
          QStringLiteral("更新后正常源码关键词仍在列表"));

    const ProjectIndex saved = IndexBuilder::readProjectIndex(dir);
    bool leakedSaved = false;
    for (const KeywordRecord &record : saved.records) {
        if (record.file == QStringLiteral("sub/secret.h")) {
            leakedSaved = true;
            break;
        }
    }
    check(!leakedSaved && !saved.files.contains(QStringLiteral("sub/secret.h")),
          QStringLiteral("落盘索引不再包含二进制文件的记录与文件项"));
}

// 场景 11：根目录右键「清空工程索引」 —— 删除落盘索引并清空符号，但保留文件清单
static void scenarioClearProjectIndex(const QString &dir, const QString &freshDir)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 11：清空工程索引\n");
    out.flush();

    populateProjectDir(dir, 20);
    populateProjectDir(freshDir, 3);

    MainWindow window;
    window.show();
    window.openProjectDirectory(dir);

    // 还没有落盘索引时，「重建索引」也应可用（等价于首次建索引）
    QAction *rebuild = findAction(&window, QStringLiteral("Rebuild Index"));
    check(rebuild && rebuild->isEnabled(), QStringLiteral("无索引文件时「重建索引」可用"));
    if (rebuild)
        rebuild->trigger();
    const bool built = waitFor([&window]() {
        QProgressBar *bar = indexProgress(&window);
        return bar && !bar->isVisible();
    }, 60000);
    check(built, QStringLiteral("首次建索引在超时前结束"));
    pump(300);

    const ProjectIndex before = IndexBuilder::readProjectIndex(dir);
    check(before.exists && !before.records.isEmpty(),
          QStringLiteral("建索引后落盘索引非空"));

    // 根目录右键：第二项改成「清空工程索引…」，不再是不能点的「删除该目录索引」
    const auto rootItems = contextMenuItems(&window, dir);
    QStringList texts;
    bool clearEnabled = false;
    for (const auto &item : rootItems) {
        texts.append(item.first);
        if (item.first.startsWith(QStringLiteral("Clear project index")))
            clearEnabled = item.second;
    }
    check(texts.contains(QStringLiteral("Clear project index…")),
          QStringLiteral("根目录菜单提供「清空工程索引…」：") + texts.join(QStringLiteral(" / ")));
    check(!texts.contains(QStringLiteral("Remove This Directory's Index")),
          QStringLiteral("根目录不再显示「删除该目录索引」"));
    check(clearEnabled, QStringLiteral("有索引时「清空工程索引…」可用"));

    // Poll instead of a one-shot timer: the confirmation box may be shown either before or after
    // the first event-loop iteration, and a single fixed delay races with slow disk/CPU.
    bool confirmed = false;
    QTimer confirmTimer;
    confirmTimer.setInterval(20);
    QObject::connect(&confirmTimer, &QTimer::timeout, qApp, [&confirmed, &confirmTimer]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box)
            return;
        if (QAbstractButton *yes = box->button(QMessageBox::Yes)) {
            confirmed = true;
            yes->click();
        } else {
            box->reject();
        }
        confirmTimer.stop();
    });
    confirmTimer.start();
    check(QMetaObject::invokeMethod(&window, "clearProjectIndex", Qt::DirectConnection),
          QStringLiteral("清空工程索引入口可调用"));
    confirmTimer.stop();
    check(confirmed, QStringLiteral("清空操作弹出了确认框"));

    check(!QFileInfo::exists(IndexBuilder::indexPathFor(dir)),
          QStringLiteral("落盘索引文件已删除"));
    const ProjectIndex cleared = IndexBuilder::readProjectIndex(dir);
    check(!cleared.exists && cleared.records.isEmpty(),
          QStringLiteral("重新读取索引为空"));

    QTreeView *keywords = keywordView(&window);
    check(keywords && keywords->model() && keywords->model()->rowCount() == 0,
          QStringLiteral("符号列表已清空"));

    QTreeWidget *tree = projectTree(&window);
    QTreeWidgetItem *rootItem = tree ? tree->topLevelItem(0) : nullptr;
    check(rootItem && !rootItem->text(0).contains(QStringLiteral("[已索引]")),
          QStringLiteral("根节点「已索引」标记已移除：")
              + (rootItem ? rootItem->text(0) : QStringLiteral("<无>")));

    // 文件清单保留：清空符号索引不应连带停用全局搜索
    bool fileListed = false;
    const QList<QListView *> listViews = window.findChildren<QListView *>();
    for (QListView *view : listViews) {
        QAbstractItemModel *model = view->model();
        if (!model)
            continue;
        for (int row = 0; row < model->rowCount(); ++row) {
            if (model->index(row, 0).data().toString().contains(QStringLiteral("mod0.c"))) {
                fileListed = true;
                break;
            }
        }
        if (fileListed)
            break;
    }
    check(fileListed, QStringLiteral("清空后文件清单仍包含工程文件（搜索范围未被清空）"));

    const auto afterItems = contextMenuItems(&window, dir);
    QString firstAfter;
    bool clearAfterEnabled = true;
    for (const auto &item : afterItems) {
        if (firstAfter.isEmpty())
            firstAfter = item.first;
        if (item.first.startsWith(QStringLiteral("Clear project index")))
            clearAfterEnabled = item.second;
    }
    check(firstAfter == QStringLiteral("Add to Index"),
          QStringLiteral("清空后菜单首项回到「添加索引」：") + firstAfter);
    check(!clearAfterEnabled, QStringLiteral("清空后「清空工程索引…」灰显"));

    // 从未建过索引的新工程：「重建索引」同样可用，根目录菜单首项为「添加索引」
    MainWindow fresh;
    fresh.show();
    fresh.openProjectDirectory(freshDir);
    QAction *freshRebuild = findAction(&fresh, QStringLiteral("Rebuild Index"));
    check(freshRebuild && freshRebuild->isEnabled(),
          QStringLiteral("从未建索引的新工程「重建索引」也可用"));
    const auto freshItems = contextMenuItems(&fresh, freshDir);
    check(!freshItems.isEmpty() && freshItems.first().first == QStringLiteral("Add to Index"),
          QStringLiteral("新工程根目录菜单首项为「添加索引」"));
    pump(300);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // 用独立的配置命名空间，避免读写、污染用户真实的 QSettings；
    // 并强制中文界面，使按文案查找菜单项稳定可复现
    QApplication::setOrganizationName(QStringLiteral("HandHammerProbe"));
    QApplication::setApplicationName(QStringLiteral("HandHammerProbe"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QTemporaryDir settingsDir;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings().setValue(QStringLiteral("language"), QStringLiteral("en"));

    QTemporaryDir project1;
    QTemporaryDir project2;
    QTemporaryDir project3;
    QTemporaryDir project4;
    QTemporaryDir project5;
    QTemporaryDir project6;
    QTemporaryDir project7;
    QTemporaryDir project8;
    QTemporaryDir project9;
    QTemporaryDir project10;
    QTemporaryDir project11;
    QTemporaryDir project12;

    // 特殊模式：索引进行中点击窗口关闭按钮，检查进程能否尽快退出（由 run.sh 用 timeout 兜底）
    if (QCoreApplication::arguments().contains(QStringLiteral("--exit-during-index"))) {
        QTextStream modeOut(stdout);
        QTemporaryDir bigProject;
        const QString bigDir = QDir(bigProject.path()).filePath(QStringLiteral("mockproj"));
        const int bigFiles = 1500;
        populateProjectDir(bigDir, bigFiles);
        seedIndexFile(bigDir);

        MainWindow bigWindow;
        bigWindow.show();
        bigWindow.openProjectDirectory(bigDir);
        QAction *rebuild = findAction(&bigWindow, QStringLiteral("Rebuild Index"));
        if (rebuild)
            rebuild->trigger();

        const bool started = waitFor([&bigDir]() {
            const ProjectIndex partial = IndexBuilder::readProjectIndex(bigDir);
            return partial.exists && !partial.complete
                && !partial.completedFiles.isEmpty();
        }, 120000);
        check(started, QStringLiteral("索引已在后台开始并实时落盘"));

        modeOut << QStringLiteral("索引进行中点关闭按钮（相当于右上角 X）...\n");
        modeOut.flush();

        QElapsedTimer closeTimer;
        closeTimer.start();
        bigWindow.close();

        const bool hidden = waitFor([&bigWindow]() { return !bigWindow.isVisible(); }, 60000);
        check(hidden, QStringLiteral("窗口在取消索引收尾后隐藏"));
        modeOut << QStringLiteral("取消并收尾耗时 %1 ms\n").arg(closeTimer.elapsed());

        const ProjectIndex afterClose = IndexBuilder::readProjectIndex(bigDir);
        check(!afterClose.complete,
              QStringLiteral("取消后索引保持未完成（下次打开可续做）"));
        check(afterClose.completedFiles.size() < bigFiles,
              QStringLiteral("取消确实中断了索引（已完成 %1 / %2）")
                  .arg(afterClose.completedFiles.size())
                  .arg(bigFiles));
        modeOut.flush();
        return gFailures == 0 ? 0 : 1;
    }

    populateProjectDir(QDir(project1.path()).filePath(QStringLiteral("mockproj")), 40);
    populateProjectDir(QDir(project2.path()).filePath(QStringLiteral("mockproj")), 40);
    // 进度场景需要足够多的文件，才能观察到进度条在解析过程中推进
    populateProjectDir(QDir(project3.path()).filePath(QStringLiteral("mockproj")), 300);

    MainWindow window;
    window.show();

    scenarioIndexCompletes(&window, QDir(project1.path()).filePath(QStringLiteral("mockproj")));
    scenarioCloseDuringIndexing(&window, QDir(project2.path()).filePath(QStringLiteral("mockproj")));
    scenarioProgress(&window, QDir(project3.path()).filePath(QStringLiteral("mockproj")), 300);
    scenarioMixedProject(&window, QDir(project4.path()).filePath(QStringLiteral("mockproj")));
    scenarioRealtimeAndResume(QDir(project5.path()).filePath(QStringLiteral("mockproj")));
    scenarioAbandonIncompleteIndex(QDir(project6.path()).filePath(QStringLiteral("mockproj")));
    scenarioResumeAddDirectoryIndex(QDir(project7.path()).filePath(QStringLiteral("mockproj")));
    scenarioSwitchDirectoryDuringIndex(&window,
                                       QDir(project8.path()).filePath(QStringLiteral("oldproj")),
                                       QDir(project8.path()).filePath(QStringLiteral("newproj")));
    scenarioSkipBinaryFiles(QDir(project9.path()).filePath(QStringLiteral("binproj")));
    scenarioUpdateRemovesBinaryRecords(&window,
                                       QDir(project10.path()).filePath(QStringLiteral("stale")));
    scenarioClearProjectIndex(QDir(project11.path()).filePath(QStringLiteral("clearproj")),
                              QDir(project12.path()).filePath(QStringLiteral("fresh")));

    pump(500); // 让收尾的后台扫描跑完

    QTextStream out(stdout);
    out << (gFailures == 0 ? QStringLiteral("\nSCENARIOS ALL PASS\n")
                           : QStringLiteral("\nSCENARIOS FAILED: %1\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
