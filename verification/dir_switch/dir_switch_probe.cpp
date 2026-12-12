// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 场景探针：验证切换目录时"先关闭目录、再打开新目录"的完整行为。
//   场景 1：打开目录 A 并打开多个文件，切换到 B 后旧标签页必须全部关闭
//   场景 2：切回 A 时能从会话恢复之前打开的文件
//   场景 3：旧目录有未保存修改时，选择"取消"必须中止切换，保持 A 目录与标签页
//   场景 4：选择"不保存"后继续切换，磁盘内容不被写入
//   场景 5：选择"保存"后继续切换，磁盘内容被写入
//   场景 6：切换完成后新目录的文件可以正常打开
//   场景 7：搜索进行中切换目录，旧目录结果不得写入新目录
//   场景 8：多个未保存文件时取消，所有标签页都保持打开且仍是脏的
//   场景 9：扫描进行中切换目录，旧目录扫描结果不得写入新目录
//   场景 10：同一目录的符号链接路径不视为切换，标签页保持不变
//   场景 11：AI 面板「附带选中代码 / 附带当前文件」按编辑状态灰显
//   场景 12：图片以只读预览打开，并在会话恢复中保持预览器
//   场景 13：F9「原图/预览」、F10 图片/HEX、滚动条、滚轮语义与视图状态保留
//   场景 14：损坏/不支持的图片统一弹窗，询问是否改用十六进制查看
//   场景 15：按"工程/文件"两级状态灰显工具栏
//   场景 16：十六进制编辑器的撤销/重做（含半字节合并与重做分支丢弃）
//   场景 17：F11 用外部浏览器打开 HTML（Firefox 优先、Chrome 次之、系统默认兜底）
//   场景 18：空目录打开后新增文件/子目录，以及空子目录里随后新增文件，左侧目录树实时刷新
//   场景 19：Ctrl+F 把焦点切到"搜索内容"编辑框（保留并全选原搜索词），无工程时该动作灰显
//   场景 20：左右面板宽度按目录分别保存与恢复
//
// 用法：QT_QPA_PLATFORM=offscreen ./dir_switch_probe

#include "Editor.h"
#include "HexEditor.h"
#include "ImageViewer.h"
#include "MainWindow.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <QWheelEvent>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

// 空转事件循环，让打开文件、会话恢复等收尾任务跑完
static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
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

// 中央编辑器标签栏
static QTabWidget *editorTabs(MainWindow *window)
{
    return qobject_cast<QTabWidget *>(window->centralWidget());
}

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

// 通过目录树双击打开文件，走真实入口
static bool openFileFromTree(MainWindow *window, const QString &absPath)
{
    QTreeWidget *tree = projectTree(window);
    if (!tree)
        return false;
    tree->expandAll();
    QApplication::processEvents(QEventLoop::AllEvents, 50);

    QTreeWidgetItem *target = nullptr;
    for (int i = 0; i < tree->topLevelItemCount() && !target; ++i)
        target = findTreeItemByPath(tree->topLevelItem(i), QDir(absPath).absolutePath());
    if (!target)
        return false;

    // itemDoubleClicked 是 Qt5 的公有信号，直接触发等同于用户双击
    tree->itemDoubleClicked(target, 0);
    QApplication::processEvents(QEventLoop::AllEvents, 50);
    return true;
}

static IEditor *editorAt(MainWindow *window, int index)
{
    QTabWidget *tabs = editorTabs(window);
    if (!tabs || index < 0 || index >= tabs->count())
        return nullptr;
    return dynamic_cast<IEditor *>(tabs->widget(index));
}

// 指定文件是否还留在标签栏里
static bool hasTabForFile(MainWindow *window, const QString &path)
{
    QTabWidget *tabs = editorTabs(window);
    if (!tabs)
        return false;
    const QString abs = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < tabs->count(); ++i) {
        if (IEditor *editor = editorAt(window, i)) {
            if (QFileInfo(editor->filePath()).absoluteFilePath() == abs)
                return true;
        }
    }
    return false;
}

// 指定目录下的标签页数量（切回新目录时会恢复它自己的会话，不能用总数判断）
static int countTabsUnderDir(MainWindow *window, const QString &dir)
{
    const QString base = QDir(dir).absolutePath();
    QTabWidget *tabs = editorTabs(window);
    if (!tabs)
        return 0;
    int count = 0;
    for (int i = 0; i < tabs->count(); ++i) {
        if (IEditor *editor = editorAt(window, i)) {
            const QString fileDir = QFileInfo(editor->filePath()).absolutePath();
            if (fileDir == base || fileDir.startsWith(base + QLatin1Char('/')))
                ++count;
        }
    }
    return count;
}

static bool windowShowsDir(MainWindow *window, const QString &dir)
{
    return window->windowTitle().contains(QDir(dir).absolutePath());
}

// 在模态保存提示里点击指定按钮。
// times > 1 时用于连续弹出的多个提示（每个脏标签各弹一次），单击后继续等待下一个。
// 用可停止的轮询定时器：答完立刻停掉，避免兜底定时器泄漏到下一个场景误答。
static void armSavePromptAnswer(const QString &buttonText, int times = 1)
{
    auto *timer = new QTimer(qApp);
    auto *elapsed = new QElapsedTimer;
    auto *remaining = new int(times);
    elapsed->start();
    timer->setInterval(100);
    QObject::connect(timer, &QTimer::timeout, qApp,
                     [timer, elapsed, remaining, buttonText]() {
        auto stop = [timer, elapsed, remaining]() {
            timer->stop();
            timer->deleteLater();
            delete elapsed;
            delete remaining;
        };
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            for (QAbstractButton *button : box->buttons()) {
                if (button->text() == buttonText) {
                    button->click();
                    if (--(*remaining) <= 0) {
                        stop();
                        return;
                    }
                    break;
                }
            }
        }
        if (elapsed->elapsed() > 5000 * qMax(1, *remaining))
            stop();
    });
    timer->start();
}

static void writeFileRaw(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(data);
}

static void writeFile(const QString &path, const QString &text)
{
    writeFileRaw(path, text.toUtf8());
}

// 搜索结果面板：3 列且首列表头为「文件」；符号面板同为 3 列，需靠表头区分
static QTreeWidget *searchResultsTree(MainWindow *window)
{
    const QList<QTreeWidget *> trees = window->findChildren<QTreeWidget *>();
    for (QTreeWidget *tree : trees) {
        if (tree->columnCount() == 3 && tree->headerItem()
            && tree->headerItem()->text(0) == QStringLiteral("Files"))
            return tree;
    }
    return nullptr;
}

static int searchResultCount(MainWindow *window)
{
    QTreeWidget *tree = searchResultsTree(window);
    return tree ? tree->topLevelItemCount() : -1;
}

static QLineEdit *searchEdit(MainWindow *window)
{
    const QList<QLineEdit *> edits = window->findChildren<QLineEdit *>();
    for (QLineEdit *edit : edits) {
        if (edit->placeholderText() == QStringLiteral("Search text"))
            return edit;
    }
    return nullptr;
}

static bool triggerSearch(MainWindow *window, const QString &text)
{
    QLineEdit *edit = searchEdit(window);
    if (!edit)
        return false;
    edit->setText(text);
    edit->returnPressed(); // 等同于用户回车，触发 runSearch()
    return true;
}

// 等待状态栏"正在扫描"文案结束，确保 m_projectFiles 已填充。
// 扫描可能在小目录下快到来不及观察，因此以"持续 600ms 未出现扫描文案"为准。
static bool waitUntilScanFinished(MainWindow *window, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    QElapsedTimer quiet;
    quiet.start();
    while (timer.elapsed() < timeoutMs) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        bool scanning = false;
        for (QLabel *label : window->findChildren<QLabel *>()) {
            if (label->text().contains(QStringLiteral("Scanning"))) {
                scanning = true;
                break;
            }
        }
        if (scanning)
            quiet.restart();
        if (timer.elapsed() > 800 && quiet.elapsed() > 600)
            return true;
        QThread::msleep(10);
    }
    return false;
}

static QString readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(file.readAll());
}

// 往指定文件的编辑器末尾插入文本，并确认进入"已修改"状态
static bool makeDirty(MainWindow *window, const QString &path, const QString &marker)
{
    QTabWidget *tabs = editorTabs(window);
    if (!tabs)
        return false;
    const QString abs = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < tabs->count(); ++i) {
        IEditor *editor = editorAt(window, i);
        if (!editor || QFileInfo(editor->filePath()).absoluteFilePath() != abs)
            continue;
        auto *plain = qobject_cast<QPlainTextEdit *>(tabs->widget(i));
        if (!plain)
            return false;
        plain->moveCursor(QTextCursor::End);
        plain->insertPlainText(marker);
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        return editor->isDirty();
    }
    return false;
}

static QAction *findActionByShortcut(MainWindow *window, const QKeySequence &key)
{
    const QList<QAction *> actions = window->findChildren<QAction *>();
    for (QAction *action : actions) {
        if (action->shortcut() == key)
            return action;
    }
    return nullptr;
}

static QAction *findActionByText(MainWindow *window, const QString &text)
{
    const QList<QAction *> actions = window->findChildren<QAction *>();
    for (QAction *action : actions) {
        if (action->text() == text)
            return action;
    }
    return nullptr;
}

// AI 面板底部的选项复选框（按文案定位）
static QCheckBox *findCheckBox(MainWindow *window, const QString &text)
{
    const QList<QCheckBox *> boxes = window->findChildren<QCheckBox *>();
    for (QCheckBox *box : boxes) {
        if (box->text() == text)
            return box;
    }
    return nullptr;
}

// 指定文件的标签页是否仍是"已修改"状态
static bool isTabDirty(MainWindow *window, const QString &path)
{
    QTabWidget *tabs = editorTabs(window);
    if (!tabs)
        return false;
    const QString abs = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < tabs->count(); ++i) {
        IEditor *editor = editorAt(window, i);
        if (editor && QFileInfo(editor->filePath()).absoluteFilePath() == abs)
            return editor->isDirty();
    }
    return false;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // 独立配置命名空间，避免读写用户真实 QSettings；强制中文界面使按钮文案稳定
    QApplication::setOrganizationName(QStringLiteral("HandHammerProbe"));
    QApplication::setApplicationName(QStringLiteral("HandHammerProbe"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QTemporaryDir settingsDir;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings().setValue(QStringLiteral("language"), QStringLiteral("en"));

    QTemporaryDir tempRoot;
    const QString dirA = QDir(tempRoot.path()).filePath(QStringLiteral("projectA"));
    const QString dirB = QDir(tempRoot.path()).filePath(QStringLiteral("projectB"));
    const QString fileA1 = QDir(dirA).filePath(QStringLiteral("src/a1.cpp"));
    const QString fileA2 = QDir(dirA).filePath(QStringLiteral("src/a2.cpp"));
    const QString fileB1 = QDir(dirB).filePath(QStringLiteral("src/b1.cpp"));

    writeFile(fileA1, QStringLiteral("int alpha() { return 1; }\n"));
    writeFile(fileA2, QStringLiteral("int alpha2() { return 2; }\n"));
    writeFile(fileB1, QStringLiteral("int beta() { return 3; }\n"));

    // 目录 A 里放几张图片：一张小图、一张大于窗口的图，以及两份损坏的 PNG
    const QString imageA = QDir(dirA).filePath(QStringLiteral("assets/logo.png"));
    const QString bigImageA = QDir(dirA).filePath(QStringLiteral("assets/big.png"));
    const QString brokenImageA = QDir(dirA).filePath(QStringLiteral("assets/broken.png"));
    const QString truncatedImageA = QDir(dirA).filePath(QStringLiteral("assets/truncated.png"));
    QDir().mkpath(QFileInfo(imageA).absolutePath());
    {
        QImage image(64, 48, QImage::Format_ARGB32);
        image.fill(QColor(60, 120, 200));
        image.save(imageA, "PNG");

        QImage big(1600, 1200, QImage::Format_ARGB32);
        big.fill(QColor(200, 120, 60));
        big.save(bigImageA, "PNG");

        // 截断的 PNG：文件头能识别（canRead 为真），但解码必然失败
        QFile source(imageA);
        if (source.open(QIODevice::ReadOnly))
            writeFileRaw(truncatedImageA, source.readAll().left(40));
    }
    // 扩展名是 png、内容完全不是图片
    writeFileRaw(brokenImageA, QByteArrayLiteral("this is not a png image"));

    QTextStream out(stdout);
    out << QStringLiteral("工程 A：") << dirA << QStringLiteral("\n");
    out << QStringLiteral("工程 B：") << dirB << QStringLiteral("\n");
    out.flush();

    MainWindow window;
    window.show();
    pump(100);

    QTabWidget *tabs = editorTabs(&window);
    check(tabs != nullptr, QStringLiteral("找到中央编辑器标签栏"));
    if (!tabs)
        return 1;

    // ---- 场景 1：A 打开两个文件，切到 B 后旧标签页全部关闭 ----
    out << QStringLiteral("\n场景 1：切换目录时先关闭旧目录的全部标签页\n");
    out.flush();
    window.openProjectDirectory(dirA);
    pump(200);
    check(windowShowsDir(&window, dirA), QStringLiteral("已打开目录 A"));
    check(openFileFromTree(&window, fileA1), QStringLiteral("目录树中双击打开 a1.cpp"));
    check(openFileFromTree(&window, fileA2), QStringLiteral("目录树中双击打开 a2.cpp"));
    check(tabs->count() == 2, QStringLiteral("目录 A 下有 2 个标签页（实际 %1）").arg(tabs->count()));

    window.openProjectDirectory(dirB);
    pump(300);
    check(windowShowsDir(&window, dirB), QStringLiteral("已切换到目录 B"));
    check(tabs->count() == 0,
          QStringLiteral("切换后旧目录标签页全部关闭（剩余 %1）").arg(tabs->count()));

    QTreeWidget *tree = projectTree(&window);
    check(tree && tree->topLevelItemCount() == 1
              && tree->topLevelItem(0)->text(0).contains(QStringLiteral("projectB")),
          QStringLiteral("目录树已重建为工程 B"));

    // ---- 场景 6 提前验证：新目录文件能正常打开 ----
    out << QStringLiteral("\n场景 6：切换后新目录文件仍可正常打开\n");
    out.flush();
    check(openFileFromTree(&window, fileB1), QStringLiteral("目录树中双击打开 b1.cpp"));
    check(tabs->count() == 1 && editorAt(&window, 0)
              && editorAt(&window, 0)->filePath() == QFileInfo(fileB1).absoluteFilePath(),
          QStringLiteral("当前标签页是 b1.cpp"));

    // ---- 场景 2：切回 A，会话恢复之前的标签页 ----
    out << QStringLiteral("\n场景 2：切回目录 A 时恢复会话标签页\n");
    out.flush();
    window.openProjectDirectory(dirA);
    pump(400);
    check(windowShowsDir(&window, dirA), QStringLiteral("已切回目录 A"));
    check(tabs->count() == 2,
          QStringLiteral("会话恢复了目录 A 的 2 个标签页（实际 %1）").arg(tabs->count()));

    // ---- 场景 3：未保存修改时选择"取消"，必须中止切换 ----
    out << QStringLiteral("\n场景 3：未保存修改选择「取消」时保持当前目录\n");
    out.flush();
    const QString markerCancel = QStringLiteral("\n// cancel-marker\n");
    check(makeDirty(&window, fileA1, markerCancel), QStringLiteral("a1.cpp 进入已修改状态"));

    armSavePromptAnswer(QStringLiteral("Cancel"));
    window.openProjectDirectory(dirB);
    pump(200);
    check(windowShowsDir(&window, dirA), QStringLiteral("仍停留在目录 A"));
    check(tabs->count() == 2, QStringLiteral("标签页没有被关闭（实际 %1）").arg(tabs->count()));
    check(!readFile(fileA1).contains(QStringLiteral("cancel-marker")),
          QStringLiteral("取消后磁盘内容未被写入"));

    // ---- 场景 4：未保存修改时选择"不保存"，继续切换且不写盘 ----
    out << QStringLiteral("\n场景 4：未保存修改选择「不保存」时继续切换\n");
    out.flush();
    armSavePromptAnswer(QStringLiteral("Don't Save"));
    window.openProjectDirectory(dirB);
    pump(300);
    check(windowShowsDir(&window, dirB), QStringLiteral("已切换到目录 B"));
    check(countTabsUnderDir(&window, dirA) == 0 && !hasTabForFile(&window, fileA1),
          QStringLiteral("旧目录 A 的标签页已全部关闭（B 自己的会话标签不受影响）"));
    check(!readFile(fileA1).contains(QStringLiteral("cancel-marker")),
          QStringLiteral("选择不保存后磁盘依然未被写入"));

    // ---- 场景 5：未保存修改时选择"保存"，继续切换且写盘 ----
    out << QStringLiteral("\n场景 5：未保存修改选择「保存」时继续切换\n");
    out.flush();
    window.openProjectDirectory(dirA);
    pump(400);
    const QString markerSave = QStringLiteral("\n// saved-marker\n");
    check(makeDirty(&window, fileA1, markerSave), QStringLiteral("a1.cpp 再次进入已修改状态"));

    armSavePromptAnswer(QStringLiteral("Save"));
    window.openProjectDirectory(dirB);
    pump(300);
    check(windowShowsDir(&window, dirB), QStringLiteral("已切换到目录 B"));
    check(countTabsUnderDir(&window, dirA) == 0 && !hasTabForFile(&window, fileA1),
          QStringLiteral("保存后旧目录 A 的标签页已全部关闭"));
    check(readFile(fileA1).contains(QStringLiteral("saved-marker")),
          QStringLiteral("选择保存后磁盘包含新增内容"));

    // ---- 场景 7：搜索进行中切换目录，旧目录结果不得写入新目录 ----
    out << QStringLiteral("\n场景 7：搜索进行中切换目录\n");
    out.flush();

    // 构造较大的可搜索文件，保证切换发生时搜索线程仍在扫描
    const QByteArray bulkLine(4096, 'x');
    for (int i = 0; i < 12; ++i) {
        QByteArray data;
        data.reserve(2 * 1024 * 1024 + 32);
        for (int chunk = 0; chunk < 512; ++chunk) {
            data.append(bulkLine);
            data.append('\n');
        }
        data.append("\nprobe_needle_xyz\n");
        writeFileRaw(QDir(dirA).filePath(QStringLiteral("bulk/big%1.txt").arg(i)), data);
    }

    window.openProjectDirectory(dirA);
    check(waitUntilScanFinished(&window, 30000), QStringLiteral("目录 A 扫描完成，可搜索文件已就绪"));
    check(searchEdit(&window) != nullptr, QStringLiteral("找到搜索输入框"));

    // 正例：先确认这套 fixture 能被正常搜索到
    check(triggerSearch(&window, QStringLiteral("probe_needle_xyz")),
          QStringLiteral("在目录 A 中发起搜索"));
    bool gotHits = false;
    QElapsedTimer hitTimer;
    hitTimer.start();
    while (hitTimer.elapsed() < 5000) {
        pump(50);
        if (searchResultCount(&window) > 0) {
            gotHits = true;
            break;
        }
    }
    check(gotHits, QStringLiteral("搜索结果面板出现命中（用于确认搜索链路有效）"));

    // 回车搜索成功后会自动定位并打开第一处命中（与 F3 一致），这会在目录 A 下
    // 额外打开一个标签页。后续场景依赖"目录 A 只恢复了 a1/a2 两个标签页"，
    // 这里把这个干净的搜索标签页关掉，避免它的会话记录干扰后面的断言。
    for (int i = tabs->count() - 1; i >= 0; --i) {
        IEditor *editor = editorAt(&window, i);
        if (!editor)
            continue;
        const QString fileDir = QFileInfo(editor->filePath()).absolutePath();
        const QString base = QDir(dirA).absolutePath();
        if (fileDir != base && !fileDir.startsWith(base + QLatin1Char('/')))
            continue;
        const QString abs = QFileInfo(editor->filePath()).absoluteFilePath();
        if (abs == QFileInfo(fileA1).absoluteFilePath() || abs == QFileInfo(fileA2).absoluteFilePath())
            continue;
        tabs->tabCloseRequested(i);
    }
    pump(100);

    // 负例：重新发起搜索后不处理事件，立即切换目录
    check(triggerSearch(&window, QStringLiteral("probe_needle_xyz")),
          QStringLiteral("再次发起搜索"));
    window.openProjectDirectory(dirB);
    pump(3000); // 给旧搜索足够时间结束，若未取消/未校验 root 就会在此写入结果

    check(windowShowsDir(&window, dirB), QStringLiteral("已切换到目录 B"));
    check(searchResultCount(&window) == 0,
          QStringLiteral("旧目录的搜索结果没有写入新目录（当前 %1 条）")
              .arg(searchResultCount(&window)));

    // ---- 场景 8：多个脏标签时选择「取消」，所有标签页都必须保持原样 ----
    out << QStringLiteral("\n场景 8：多个未保存文件时取消，标签页全部保持打开\n");
    out.flush();
    window.openProjectDirectory(dirA);
    pump(400);
    check(windowShowsDir(&window, dirA), QStringLiteral("已切回目录 A"));

    const QString markerMulti1 = QStringLiteral("\n// multi-cancel-1\n");
    const QString markerMulti2 = QStringLiteral("\n// multi-cancel-2\n");
    check(makeDirty(&window, fileA1, markerMulti1), QStringLiteral("a1.cpp 进入已修改状态"));
    check(makeDirty(&window, fileA2, markerMulti2), QStringLiteral("a2.cpp 进入已修改状态"));

    armSavePromptAnswer(QStringLiteral("Cancel"));
    window.openProjectDirectory(dirB);
    pump(200);
    check(windowShowsDir(&window, dirA), QStringLiteral("仍停留在目录 A"));
    check(countTabsUnderDir(&window, dirA) == 2,
          QStringLiteral("两个标签页都还在（实际 %1）").arg(countTabsUnderDir(&window, dirA)));
    check(isTabDirty(&window, fileA1) && isTabDirty(&window, fileA2),
          QStringLiteral("取消后两个标签页仍然是已修改状态"));
    check(!readFile(fileA1).contains(QStringLiteral("multi-cancel-1"))
              && !readFile(fileA2).contains(QStringLiteral("multi-cancel-2")),
          QStringLiteral("取消后磁盘内容未被写入"));

    // 逐个回答「不保存」：每个脏标签会各弹一次提示
    armSavePromptAnswer(QStringLiteral("Don't Save"), 2);
    window.openProjectDirectory(dirB);
    pump(400);
    check(windowShowsDir(&window, dirB), QStringLiteral("回答两次不保存后切换到目录 B"));
    check(countTabsUnderDir(&window, dirA) == 0,
          QStringLiteral("旧目录 A 的标签页已全部关闭（剩余 %1）")
              .arg(countTabsUnderDir(&window, dirA)));
    check(!readFile(fileA1).contains(QStringLiteral("multi-cancel-1"))
              && !readFile(fileA2).contains(QStringLiteral("multi-cancel-2")),
          QStringLiteral("选择不保存后磁盘依然未被写入"));

    // ---- 场景 9：工程扫描进行中切换目录，旧扫描结果不得写入新目录 ----
    out << QStringLiteral("\n场景 9：扫描进行中切换目录\n");
    out.flush();
    // 目录 A 里有 12 个 2MB 文件，扫描不会瞬间结束；不等待扫描完成就直接切到 B
    window.openProjectDirectory(dirA);
    window.openProjectDirectory(dirB);
    check(waitUntilScanFinished(&window, 30000),
          QStringLiteral("目录 B 的扫描已结束"));
    check(windowShowsDir(&window, dirB), QStringLiteral("已切换到目录 B"));

    // 旧目录 A 的扫描结果若迟到并被应用，probe_needle_xyz 就会在新目录被搜到
    check(triggerSearch(&window, QStringLiteral("probe_needle_xyz")),
          QStringLiteral("在目录 B 中搜索旧目录才有的关键字"));
    pump(2500);
    check(searchResultCount(&window) == 0,
          QStringLiteral("旧目录的扫描结果没有写入新目录（当前 %1 条）")
              .arg(searchResultCount(&window)));

    // 反证：新目录自己的文件确实可搜索，排除"搜索根本没跑"的假阳性
    check(triggerSearch(&window, QStringLiteral("beta")),
          QStringLiteral("在目录 B 中搜索本目录关键字"));
    bool foundBeta = false;
    QElapsedTimer betaTimer;
    betaTimer.start();
    while (betaTimer.elapsed() < 5000) {
        pump(50);
        if (searchResultCount(&window) > 0) {
            foundBeta = true;
            break;
        }
    }
    check(foundBeta, QStringLiteral("新目录 B 的搜索结果正常出现"));

    // ---- 场景 10：同一目录的不同路径写法（符号链接）不算切换目录 ----
    out << QStringLiteral("\n场景 10：通过符号链接打开同一目录\n");
    out.flush();
    const QString linkPath = QDir(tempRoot.path()).filePath(QStringLiteral("projectA-link"));
    QFile::link(dirA, linkPath);

    window.openProjectDirectory(dirA);
    pump(400);
    const int tabsInA = countTabsUnderDir(&window, dirA);
    check(tabsInA == 2, QStringLiteral("目录 A 恢复了 2 个标签页（实际 %1）").arg(tabsInA));

    window.openProjectDirectory(linkPath);
    pump(400);
    check(windowShowsDir(&window, linkPath), QStringLiteral("已通过符号链接重新打开同一目录"));
    check(countTabsUnderDir(&window, dirA) == tabsInA,
          QStringLiteral("同一目录的符号链接不会关闭标签页（实际 %1）")
              .arg(countTabsUnderDir(&window, dirA)));

    // ---- 场景 11：AI 面板「附带选中代码 / 附带当前文件」的灰显状态 ----
    out << QStringLiteral("\n场景 11：AI 面板附带选项随编辑状态灰显\n");
    out.flush();
    while (tabs->count() > 0)
        tabs->tabCloseRequested(0); // 文件都是干净的，不会弹保存提示
    pump(100);

    QCheckBox *selectionCheck = findCheckBox(&window, QStringLiteral("Include selected code"));
    QCheckBox *fileCheck = findCheckBox(&window, QStringLiteral("Include current file"));
    check(selectionCheck && fileCheck, QStringLiteral("找到 AI 面板的两个附带选项"));
    if (selectionCheck && fileCheck) {
        check(!fileCheck->isEnabled(), QStringLiteral("没有打开文件时「附带当前文件」灰显"));
        check(!selectionCheck->isEnabled(), QStringLiteral("没有选区时「附带选中代码」灰显"));

        // 目录树是按符号链接路径构建的，双击时也要用链接下的路径
        const QString fileA1ViaLink = QDir(linkPath).filePath(QStringLiteral("src/a1.cpp"));
        check(openFileFromTree(&window, fileA1ViaLink), QStringLiteral("重新打开 a1.cpp"));
        pump(100);
        check(fileCheck->isEnabled(), QStringLiteral("打开文件后「附带当前文件」可用"));
        check(!selectionCheck->isEnabled(), QStringLiteral("未选中代码时「附带选中代码」仍灰显"));

        auto *plain = qobject_cast<QPlainTextEdit *>(tabs->widget(0));
        check(plain != nullptr, QStringLiteral("当前标签页是文本编辑器"));
        if (plain) {
            plain->selectAll();
            pump(50);
            check(selectionCheck->isEnabled(), QStringLiteral("选中代码后「附带选中代码」可用"));

            plain->moveCursor(QTextCursor::End);
            pump(50);
            check(!selectionCheck->isEnabled(), QStringLiteral("取消选区后「附带选中代码」重新灰显"));
        }
    }

    // ---- 场景 12：双击图片进入只读预览，并能在会话中恢复 ----
    out << QStringLiteral("\n场景 12：图片文件以只读预览打开\n");
    out.flush();
    // 目录树是按符号链接路径构建的，这里同样用链接下的路径
    const QString imageViaLink = QDir(linkPath).filePath(QStringLiteral("assets/logo.png"));
    check(openFileFromTree(&window, imageViaLink), QStringLiteral("目录树中双击打开 logo.png"));
    pump(100);

    QWidget *imageTab = tabs->currentWidget();
    check(dynamic_cast<ImageViewer *>(imageTab) != nullptr,
          QStringLiteral("当前标签页是图片预览器"));
    auto *imageEditor = dynamic_cast<IEditor *>(imageTab);
    check(imageEditor && QFileInfo(imageEditor->filePath()).fileName() == QStringLiteral("logo.png"),
          QStringLiteral("图片标签页记录了正确路径"));
    check(imageEditor && !imageEditor->isDirty(),
          QStringLiteral("图片标签页没有脏标记"));
    check(imageEditor && !imageEditor->isHex(),
          QStringLiteral("图片标签页不是十六进制模式"));

    QAction *toggleAction = findActionByShortcut(&window, QKeySequence(Qt::Key_F10));
    QAction *zoomAction = findActionByShortcut(&window, QKeySequence(Qt::Key_F9));
    check(toggleAction && toggleAction->isEnabled()
              && toggleAction->text() == QStringLiteral("HEX(F10)"),
          QStringLiteral("图片标签页上 F10 显示「HEX(F10)」"));
    check(zoomAction && zoomAction->isVisible()
              && zoomAction->text() == QStringLiteral("Actual Pixels(F9)"),
          QStringLiteral("图片标签页上 F9 显示「原图(F9)」"));
    QAction *saveAction = findActionByText(&window, QStringLiteral("Save File"));
    check(saveAction && !saveAction->isEnabled(),
          QStringLiteral("图片标签页上「保存文件」灰显"));
    QAction *closeAction = findActionByText(&window, QStringLiteral("Close File"));
    check(closeAction && closeAction->isEnabled(),
          QStringLiteral("图片标签页上「关闭文件」可用"));

    // 图片是干净的，关闭时不应弹出保存提示
    tabs->tabCloseRequested(tabs->currentIndex());
    pump(100);
    check(!hasTabForFile(&window, imageViaLink),
          QStringLiteral("关闭图片标签页后标签消失"));

    // 重新打开图片，切到 B 再切回同一路径：会话应把它恢复成预览器而不是文本编辑器
    check(openFileFromTree(&window, imageViaLink), QStringLiteral("再次双击打开 logo.png"));
    pump(100);
    window.openProjectDirectory(dirB);
    pump(200);
    window.openProjectDirectory(linkPath);
    pump(500);

    QWidget *restoredImage = nullptr;
    for (int i = 0; i < tabs->count(); ++i) {
        IEditor *editor = editorAt(&window, i);
        if (editor && QFileInfo(editor->filePath()).fileName() == QStringLiteral("logo.png")) {
            restoredImage = tabs->widget(i);
            break;
        }
    }
    check(restoredImage != nullptr, QStringLiteral("会话恢复后重新打开 logo.png"));
    check(dynamic_cast<ImageViewer *>(restoredImage) != nullptr,
          QStringLiteral("会话恢复后仍是图片预览而不是文本编辑器"));

    // ---- 场景 13：F9「原图/预览」、F10 图片/HEX、滚动条与滚轮语义 ----
    out << QStringLiteral("\n场景 13：图片视图模式与滚轮\n");
    out.flush();
    const QString bigViaLink = QDir(linkPath).filePath(QStringLiteral("assets/big.png"));
    check(openFileFromTree(&window, bigViaLink), QStringLiteral("双击打开大图 big.png"));
    pump(100);

    auto *bigViewer = qobject_cast<ImageViewer *>(tabs->currentWidget());
    check(bigViewer != nullptr, QStringLiteral("大图以图片预览打开"));
    QAction *toggle = findActionByShortcut(&window, QKeySequence(Qt::Key_F10));
    QAction *zoom = findActionByShortcut(&window, QKeySequence(Qt::Key_F9));
    check(toggle != nullptr && zoom != nullptr, QStringLiteral("找到 F9/F10 视图按钮"));
    if (bigViewer && toggle && zoom) {
        QScrollBar *vBar = bigViewer->verticalScrollBar();
        QScrollBar *hBar = bigViewer->horizontalScrollBar();

        check(bigViewer->isFitToWindow() && bigViewer->zoomScale() < 1.0,
              QStringLiteral("大图默认适应窗口（当前 %1%）")
                  .arg(int(bigViewer->zoomScale() * 100)));
        check(zoom->isVisible() && zoom->text() == QStringLiteral("Actual Pixels(F9)"),
              QStringLiteral("适应窗口时 F9 显示「原图(F9)」"));
        check(toggle->text() == QStringLiteral("HEX(F10)"),
              QStringLiteral("图片标签页上 F10 显示「HEX(F10)」"));
        check(vBar->maximum() == 0 && hBar->maximum() == 0,
              QStringLiteral("适应窗口时没有可滚动范围"));

        zoom->trigger();
        pump(50);
        check(!bigViewer->isFitToWindow() && qFuzzyCompare(bigViewer->zoomScale(), 1.0),
              QStringLiteral("F9 切到原图 1:1"));
        check(zoom->text() == QStringLiteral("Fit to Window(F9)"),
              QStringLiteral("原图模式下 F9 显示「预览(F9)」"));
        check(vBar->maximum() > 0 && hBar->maximum() > 0,
              QStringLiteral("1:1 后出现水平/垂直滚动范围"));

        // 普通滚轮：缩放（与 Ctrl+滚轮一致），不再上下滚动
        const double wheelBase = bigViewer->zoomScale();
        QWheelEvent wheelUp(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, 120),
                            Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
        QApplication::sendEvent(bigViewer->viewport(), &wheelUp);
        pump(50);
        check(bigViewer->zoomScale() > wheelBase && !bigViewer->isFitToWindow(),
              QStringLiteral("普通滚轮放大（%1 → %2）")
                  .arg(wheelBase, 0, 'f', 2)
                  .arg(bigViewer->zoomScale(), 0, 'f', 2));

        // 触控板：像素增量按阻尼累积，单次事件不跳变
        const double trackpadBefore = bigViewer->zoomScale();
        QWheelEvent trackpad(QPointF(10, 10), QPointF(10, 10), QPoint(0, 40), QPoint(),
                             Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false, Qt::MouseEventNotSynthesized);
        QApplication::sendEvent(bigViewer->viewport(), &trackpad);
        pump(50);
        const double trackpadRatio = bigViewer->zoomScale() / trackpadBefore;
        check(trackpadRatio > 1.0 && trackpadRatio <= 1.3 + 1e-9,
              QStringLiteral("触控板两指滑动按增量缩放且单次不跳变（×%1）")
                  .arg(trackpadRatio, 0, 'f', 3));

        // 向下滚轮缩小到适应窗口后不再变小，并回到"适应窗口"模式
        for (int i = 0; i < 12; ++i) {
            QWheelEvent wheelDown(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, -120),
                                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
            QApplication::sendEvent(bigViewer->viewport(), &wheelDown);
        }
        pump(50);
        check(bigViewer->isFitToWindow() && bigViewer->zoomScale() < 1.0,
              QStringLiteral("滚轮缩小不低于适应窗口（%1%）")
                  .arg(int(bigViewer->zoomScale() * 100)));

        // 回到 1:1，继续验证 Shift/Ctrl 滚轮与状态恢复
        zoom->trigger();
        pump(50);

        // Shift+滚轮：左右滚动
        vBar->setValue(0);
        hBar->setValue(0);
        QWheelEvent wheelShift(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, -120),
                               Qt::NoButton, Qt::ShiftModifier, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
        QApplication::sendEvent(bigViewer->viewport(), &wheelShift);
        pump(50);
        check(hBar->value() > 0, QStringLiteral("Shift+滚轮左右滚动"));

        // Ctrl+滚轮：缩放
        const double scaleBefore = bigViewer->zoomScale();
        QWheelEvent wheelCtrl(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, 120),
                              Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
        QApplication::sendEvent(bigViewer->viewport(), &wheelCtrl);
        pump(50);
        check(bigViewer->zoomScale() > scaleBefore, QStringLiteral("Ctrl+滚轮放大"));
        check(!bigViewer->isFitToWindow() && zoom->text() == QStringLiteral("Fit to Window(F9)"),
              QStringLiteral("自定义缩放后 F9 仍显示「预览(F9)」"));

        zoom->trigger();
        pump(50);
        check(bigViewer->isFitToWindow() && vBar->maximum() == 0,
              QStringLiteral("F9 回到适应窗口并清空滚动范围"));

        // ---- 图片 ↔ 十六进制：来回切换保留缩放与滚动位置 ----
        zoom->trigger(); // 回到 1:1，便于验证比例恢复
        pump(50);
        hBar->setValue(40);
        vBar->setValue(30);
        const int hSaved = hBar->value();
        const int vSaved = vBar->value();

        toggle->trigger(); // 图片 → HEX
        pump(300);
        auto *hexEditor = dynamic_cast<HexEditor *>(tabs->currentWidget());
        check(hexEditor != nullptr, QStringLiteral("F10 从图片切到十六进制"));
        check(toggle->text() == QStringLiteral("Image(F10)"),
              QStringLiteral("十六进制视图上 F10 显示「图片(F10)」"));
        check(zoom != nullptr && !zoom->isVisible(),
              QStringLiteral("十六进制视图上隐藏 F9 缩放按钮"));

        // 在十六进制里挪动光标与首行，供切回来的场景校验
        int hexCursor = 0;
        int hexTop = 0;
        if (hexEditor) {
            hexEditor->gotoOffset(300);
            hexEditor->setTopOffset(100);
            pump(50);
            hexCursor = hexEditor->cursorOffset();
            hexTop = hexEditor->topOffset();
        }

        toggle->trigger(); // HEX → 图片
        pump(300);
        auto *backViewer = qobject_cast<ImageViewer *>(tabs->currentWidget());
        check(backViewer != nullptr, QStringLiteral("F10 从十六进制切回图片预览"));
        if (backViewer) {
            check(!backViewer->isFitToWindow() && qFuzzyCompare(backViewer->zoomScale(), 1.0),
                  QStringLiteral("切回图片后保持原来的 1:1 比例"));
            check(backViewer->horizontalScrollBar()->value() == hSaved
                      && backViewer->verticalScrollBar()->value() == vSaved,
                  QStringLiteral("切回图片后保持原来的滚动位置（%1, %2）")
                      .arg(backViewer->horizontalScrollBar()->value())
                      .arg(backViewer->verticalScrollBar()->value()));
        }
        check(toggle->text() == QStringLiteral("HEX(F10)"),
              QStringLiteral("切回图片后 F10 恢复为「HEX(F10)」"));

        // 再次切回十六进制：首行与光标必须回到离开时的位置
        toggle->trigger();
        pump(300);
        auto *backHex = dynamic_cast<HexEditor *>(tabs->currentWidget());
        check(backHex != nullptr, QStringLiteral("再次切回十六进制"));
        if (backHex) {
            check(backHex->cursorOffset() == hexCursor,
                  QStringLiteral("十六进制光标位置已恢复（%1）").arg(backHex->cursorOffset()));
            check(backHex->topOffset() == hexTop,
                  QStringLiteral("十六进制首行已恢复（%1）").arg(backHex->topOffset()));
        }

        // 再回到图片，确认图片状态同样没有丢
        toggle->trigger();
        pump(300);
        auto *finalViewer = qobject_cast<ImageViewer *>(tabs->currentWidget());
        check(finalViewer != nullptr && !finalViewer->isFitToWindow()
                  && qFuzzyCompare(finalViewer->zoomScale(), 1.0)
                  && finalViewer->horizontalScrollBar()->value() == hSaved
                  && finalViewer->verticalScrollBar()->value() == vSaved,
              QStringLiteral("反复切换后图片比例与滚动位置仍然保持"));

        // ---- 十六进制只滚动、不点击：切回来首行要还原 ----
        toggle->trigger(); // 图片 → HEX
        pump(300);
        auto *scrollHex = dynamic_cast<HexEditor *>(tabs->currentWidget());
        check(scrollHex != nullptr, QStringLiteral("再次进入十六进制"));
        if (scrollHex) {
            scrollHex->gotoOffset(0);
            scrollHex->setTopOffset(0);
            pump(50);
            QWheelEvent wheelHex(QPointF(40, 40), QPointF(40, 40), QPoint(), QPoint(0, -120),
                                 Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
            QApplication::sendEvent(scrollHex->viewport(), &wheelHex);
            pump(100);
            const int topAfterWheel = scrollHex->topOffset();
            check(topAfterWheel > 0,
                  QStringLiteral("滚轮滚动后十六进制首行前移（%1）").arg(topAfterWheel));

            toggle->trigger(); // HEX → 图片
            pump(300);
            toggle->trigger(); // 图片 → HEX
            pump(300);
            auto *restoredHex = dynamic_cast<HexEditor *>(tabs->currentWidget());
            check(restoredHex && restoredHex->topOffset() == topAfterWheel,
                  QStringLiteral("未点击字符时首行还原（%1）")
                      .arg(restoredHex ? restoredHex->topOffset() : -1));
            check(restoredHex && restoredHex->cursorOffset() == 0,
                  QStringLiteral("未点击字符时光标仍停在 0"));

            // ---- 点击一个字符后再滚动离开：首行与光标都要还原 ----
            if (restoredHex) {
                const QPoint clickPos(200, 100);
                QMouseEvent press(QEvent::MouseButtonPress, QPointF(clickPos), Qt::LeftButton,
                                  Qt::LeftButton, Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease, QPointF(clickPos), Qt::LeftButton,
                                    Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(restoredHex->viewport(), &press);
                QApplication::sendEvent(restoredHex->viewport(), &release);
                pump(100);
                const int clickedCursor = restoredHex->cursorOffset();
                check(clickedCursor > 0,
                      QStringLiteral("鼠标点击后光标落到点击的字符（%1）").arg(clickedCursor));

                QApplication::sendEvent(restoredHex->viewport(), &wheelHex);
                pump(100);
                const int clickedTop = restoredHex->topOffset();

                toggle->trigger(); // HEX → 图片
                pump(300);
                toggle->trigger(); // 图片 → HEX
                pump(300);
                auto *clickedHex = dynamic_cast<HexEditor *>(tabs->currentWidget());
                check(clickedHex && clickedHex->cursorOffset() == clickedCursor,
                      QStringLiteral("点击字符后光标还原（%1）")
                          .arg(clickedHex ? clickedHex->cursorOffset() : -1));
                check(clickedHex && clickedHex->topOffset() == clickedTop,
                      QStringLiteral("点击字符后首行还原（%1）")
                          .arg(clickedHex ? clickedHex->topOffset() : -1));
            }
        }

        // ---- 小图片完整显示时，F9 没有实际效果，应当灰显 ----
        const QString logoViaLink = QDir(linkPath).filePath(QStringLiteral("assets/logo.png"));
        check(openFileFromTree(&window, logoViaLink), QStringLiteral("打开小图 logo.png"));
        pump(100);
        auto *smallViewer = qobject_cast<ImageViewer *>(tabs->currentWidget());
        check(smallViewer && smallViewer->isFitToWindow()
                  && qFuzzyCompare(smallViewer->zoomScale(), 1.0),
              QStringLiteral("小图在适应窗口下就是 1:1"));
        check(!zoom->isEnabled() && zoom->text() == QStringLiteral("Actual Pixels(F9)"),
              QStringLiteral("小图完整显示时 F9「原图」灰显"));
        if (smallViewer) {
            smallViewer->zoomToActual();
            pump(50);
            check(!zoom->isEnabled() && zoom->text() == QStringLiteral("Fit to Window(F9)"),
                  QStringLiteral("小图 1:1 时 F9「预览」同样灰显"));
        }

        // 切回文本标签页，F9 隐藏、F10 恢复 TXT/HEX 语义
        check(openFileFromTree(&window, QDir(linkPath).filePath(QStringLiteral("src/a1.cpp"))),
              QStringLiteral("切回文本文件 a1.cpp"));
        pump(50);
        check(toggle->text() == QStringLiteral("HEX(F10)") && !zoom->isVisible(),
              QStringLiteral("文本标签页上 F9 隐藏、F10 为 HEX(F10)"));
    }

    // ---- 场景 14：损坏 / 不支持的图片统一弹窗询问 ----
    out << QStringLiteral("\n场景 14：损坏图片改用十六进制\n");
    out.flush();
    const QString brokenViaLink = QDir(linkPath).filePath(QStringLiteral("assets/broken.png"));
    const QString truncatedViaLink =
        QDir(linkPath).filePath(QStringLiteral("assets/truncated.png"));

    armSavePromptAnswer(QStringLiteral("View as Hex"));
    check(openFileFromTree(&window, brokenViaLink), QStringLiteral("双击损坏的 broken.png"));
    pump(300);
    check(dynamic_cast<HexEditor *>(tabs->currentWidget()) != nullptr,
          QStringLiteral("选择「十六进制查看」后以 HEX 打开"));
    check(hasTabForFile(&window, brokenViaLink), QStringLiteral("损坏图片的 HEX 标签页已创建"));
    tabs->tabCloseRequested(tabs->currentIndex());
    pump(100);

    armSavePromptAnswer(QStringLiteral("View as Hex"));
    check(openFileFromTree(&window, truncatedViaLink), QStringLiteral("双击截断的 truncated.png"));
    pump(300);
    check(dynamic_cast<HexEditor *>(tabs->currentWidget()) != nullptr,
          QStringLiteral("截断图片同样可以改用 HEX 打开"));
    tabs->tabCloseRequested(tabs->currentIndex());
    pump(100);

    // 选择取消：不创建任何标签页
    const int tabsBeforeCancel = tabs->count();
    armSavePromptAnswer(QStringLiteral("Cancel"));
    check(openFileFromTree(&window, brokenViaLink), QStringLiteral("再次双击损坏的 broken.png"));
    pump(300);
    check(tabs->count() == tabsBeforeCancel && !hasTabForFile(&window, brokenViaLink),
          QStringLiteral("选择「取消」后不打开任何标签页"));

    // ---- 场景 15：按"工程/文件"两级状态灰显工具栏 ----
    out << QStringLiteral("\n场景 15：工具栏灰显\n");
    out.flush();
    QAction *searchAction = findActionByText(&window, QStringLiteral("Search (F3)"));
    QAction *replaceAction = findActionByText(&window, QStringLiteral("Replace"));
    QAction *gotoAction = findActionByText(&window, QStringLiteral("Go To (F5)"));
    QAction *toggleButton = findActionByShortcut(&window, QKeySequence(Qt::Key_F10));
    QAction *closeDirAction = findActionByText(&window, QStringLiteral("Close Directory"));
    QLineEdit *searchInput = searchEdit(&window);

    check(openFileFromTree(&window, QDir(linkPath).filePath(QStringLiteral("src/a1.cpp"))),
          QStringLiteral("打开文件 a1.cpp"));
    pump(50);
    check(searchAction && searchAction->isEnabled()
              && replaceAction && replaceAction->isEnabled(),
          QStringLiteral("有目录与文件清单时搜索/替换可用"));
    check(searchInput && searchInput->isEnabled(), QStringLiteral("有目录时搜索输入框可用"));
    check(gotoAction && gotoAction->isEnabled(), QStringLiteral("有文件时跳转可用"));
    check(toggleButton && toggleButton->isEnabled(), QStringLiteral("有文件时 HEX 切换可用"));

    check(closeDirAction && closeDirAction->isEnabled(), QStringLiteral("「关闭目录」可用"));
    closeDirAction->trigger();
    pump(300);
    check(searchAction && !searchAction->isEnabled(), QStringLiteral("无目录时搜索灰显"));
    check(replaceAction && !replaceAction->isEnabled(), QStringLiteral("无目录时替换灰显"));
    check(searchInput && !searchInput->isEnabled(), QStringLiteral("无目录时搜索输入框灰显"));
    check(gotoAction && !gotoAction->isEnabled(), QStringLiteral("无文件时跳转灰显"));
    check(toggleButton && !toggleButton->isEnabled(), QStringLiteral("无文件时 HEX 切换灰显"));

    window.openProjectDirectory(dirB);
    check(waitUntilScanFinished(&window, 8000), QStringLiteral("重新打开目录 B 并扫描完成"));
    check(searchAction && searchAction->isEnabled(), QStringLiteral("扫描完成后搜索恢复可用"));
    // 目录 B 之前有会话记录，可能已恢复出标签页；先全部关闭再验证"无文件"状态
    while (tabs->count() > 0) {
        tabs->tabCloseRequested(0);
        pump(100);
    }
    check(tabs->count() == 0 && gotoAction && !gotoAction->isEnabled(),
          QStringLiteral("未打开文件时跳转保持灰显"));
    check(openFileFromTree(&window, fileB1), QStringLiteral("打开目录 B 中的 b1.cpp"));
    pump(50);
    check(gotoAction && gotoAction->isEnabled(), QStringLiteral("打开文件后跳转恢复可用"));

    pump(300);

    // ---- 场景 16：十六进制编辑器的撤销/重做 ----
    out << QStringLiteral("\n场景 16：十六进制撤销与重做\n");
    out.flush();
    QByteArray binData(64, '\0');
    for (int i = 0; i < binData.size(); ++i)
        binData[i] = static_cast<char>(i);
    const QString undoBin = QDir(dirB).filePath(QStringLiteral("undo.bin"));
    writeFileRaw(undoBin, binData);
    pump(400); // 等目录树监听把新文件同步出来
    check(openFileFromTree(&window, undoBin), QStringLiteral("目录树中双击打开 undo.bin"));
    pump(300);

    auto *hexUndo = dynamic_cast<HexEditor *>(tabs->currentWidget());
    check(hexUndo != nullptr, QStringLiteral("二进制文件以十六进制编辑器打开"));
    if (hexUndo) {
        auto diskByte = [](const QString &path, int index) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return -1;
            const QByteArray data = file.readAll();
            return index < data.size() ? int(static_cast<unsigned char>(data.at(index))) : -1;
        };
        auto typeKey = [hexUndo](Qt::Key key, const QString &text, Qt::KeyboardModifiers mods) {
            QKeyEvent event(QEvent::KeyPress, key, mods, text);
            QApplication::sendEvent(hexUndo, &event);
            pump(20);
        };
        QAction *saveFileAction = findActionByText(&window, QStringLiteral("Save File"));

        hexUndo->gotoOffset(3);
        pump(20);
        check(!hexUndo->canUndo() && !hexUndo->canRedo(),
              QStringLiteral("刚打开时撤销/重做栈为空"));

        typeKey(Qt::Key_A, QStringLiteral("A"), Qt::NoModifier);
        typeKey(Qt::Key_5, QStringLiteral("5"), Qt::NoModifier);
        check(hexUndo->isDirty(), QStringLiteral("输入 A5 后进入已修改状态"));
        check(hexUndo->cursorOffset() == 4,
              QStringLiteral("高低 4 位输入完成后光标后移一个字节（%1）")
                  .arg(hexUndo->cursorOffset()));
        check(hexUndo->canUndo() && !hexUndo->canRedo(),
              QStringLiteral("同一字节的两次半字节输入合并为一步"));

        saveFileAction->trigger();
        pump(100);
        check(diskByte(undoBin, 3) == 0xA5 && !hexUndo->isDirty(),
              QStringLiteral("保存后磁盘字节为 A5（实际 %1）").arg(diskByte(undoBin, 3), 2, 16, QLatin1Char('0')));

        const int savedCursor = hexUndo->cursorOffset();
        typeKey(Qt::Key_Z, QString(), Qt::ControlModifier);
        check(diskByte(undoBin, 3) == 0xA5, QStringLiteral("撤销只改内存，磁盘仍是保存时的 A5"));
        check(hexUndo->canRedo() && hexUndo->isDirty(),
              QStringLiteral("撤销一次后进入可重做且已修改状态"));
        check(hexUndo->cursorOffset() == savedCursor - 1,
              QStringLiteral("撤销后光标回到该字节之前（%1）").arg(hexUndo->cursorOffset()));

        saveFileAction->trigger();
        pump(100);
        check(diskByte(undoBin, 3) == 0x03,
              QStringLiteral("撤销并保存后磁盘字节恢复为 03（实际 %1）")
                  .arg(diskByte(undoBin, 3), 2, 16, QLatin1Char('0')));

        typeKey(Qt::Key_Y, QString(), Qt::ControlModifier);
        check(diskByte(undoBin, 3) == 0x03, QStringLiteral("重做只改内存，磁盘仍是撤销后的 03"));
        saveFileAction->trigger();
        pump(100);
        check(diskByte(undoBin, 3) == 0xA5 && hexUndo->cursorOffset() == savedCursor,
              QStringLiteral("Ctrl+Y 重做并保存后磁盘字节回到 A5（实际 %1，光标 %2）")
                  .arg(diskByte(undoBin, 3), 2, 16, QLatin1Char('0'))
                  .arg(hexUndo->cursorOffset()));

        // 撤销后产生新编辑：重做分支必须被丢弃
        typeKey(Qt::Key_Z, QString(), Qt::ControlModifier);
        typeKey(Qt::Key_1, QStringLiteral("1"), Qt::NoModifier);
        typeKey(Qt::Key_2, QStringLiteral("2"), Qt::NoModifier);
        check(!hexUndo->canRedo(), QStringLiteral("撤销后再编辑会丢弃重做分支"));
        saveFileAction->trigger();
        pump(100);
        check(diskByte(undoBin, 3) == 0x12,
              QStringLiteral("新编辑保存后磁盘字节为 12（实际 %1）")
                  .arg(diskByte(undoBin, 3), 2, 16, QLatin1Char('0')));

        // ASCII 区编辑同样可以撤销
        const int charWidth = hexUndo->fontMetrics().horizontalAdvance(QLatin1Char('0'));
        const int asciiX = 9 * charWidth + 16 * 3 * charWidth + charWidth;
        const QPoint asciiPos(asciiX + 5 * charWidth + 1, 5);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(asciiPos), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(asciiPos), Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(hexUndo->viewport(), &press);
        QApplication::sendEvent(hexUndo->viewport(), &release);
        pump(50);
        typeKey(Qt::Key_Z, QStringLiteral("Z"), Qt::NoModifier);
        saveFileAction->trigger();
        pump(100);
        check(diskByte(undoBin, 5) == 'Z',
              QStringLiteral("ASCII 区输入写入了 Z（实际 %1）").arg(diskByte(undoBin, 5)));
        typeKey(Qt::Key_Z, QString(), Qt::ControlModifier);
        saveFileAction->trigger();
        pump(100);
        check(diskByte(undoBin, 5) == 5 && hexUndo->cursorOffset() == 5,
              QStringLiteral("ASCII 编辑可以撤销回原值（实际 %1，光标 %2）")
                  .arg(diskByte(undoBin, 5))
                  .arg(hexUndo->cursorOffset()));

        // 撤销到底后继续 Ctrl+Z 不应崩溃，也不应改变内容
        typeKey(Qt::Key_Z, QString(), Qt::ControlModifier);
        check(!hexUndo->canUndo() && hexUndo->canRedo(),
              QStringLiteral("撤到最底部后不再可撤销"));
        typeKey(Qt::Key_Z, QString(), Qt::ControlModifier);
        check(diskByte(undoBin, 3) == 0x12 && diskByte(undoBin, 5) == 5,
              QStringLiteral("继续 Ctrl+Z 不改变内容"));
    }

    pump(300);

    // ---- 场景 17：F11 用外部浏览器打开 HTML ----
    out << QStringLiteral("\n场景 17：外部浏览器打开 HTML\n");
    out.flush();
    const QString htmlPage = QDir(dirB).filePath(QStringLiteral("page.html"));
    writeFile(htmlPage, QStringLiteral(
                            "<!doctype html><html><body><h1>probe page</h1></body></html>\n"));
    pump(400); // 等目录树监听同步新文件

    const QString fakeBin = QDir(tempRoot.path()).filePath(QStringLiteral("fakebin"));
    const QString browserLog = QDir(tempRoot.path()).filePath(QStringLiteral("browser_calls.txt"));
    QDir().mkpath(fakeBin);
    auto installFakeBrowser = [&](const QString &name) {
        const QString path = QDir(fakeBin).filePath(name);
        writeFile(path, QStringLiteral("#!/bin/sh\necho \"%1 $*\" >> '%2'\n").arg(name, browserLog));
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner | QFileDevice::ReadUser
                                        | QFileDevice::WriteUser | QFileDevice::ExeUser);
    };
    auto browserCalls = [&]() {
        return readFile(browserLog);
    };
    auto clearBrowserLog = [&]() { QFile::remove(browserLog); };

    const QByteArray oldPath = qgetenv("PATH");
    // 只把 PATH 指向假浏览器目录：避免探测到系统真实安装的 Firefox / Chrome
    qputenv("PATH", fakeBin.toLocal8Bit());
    QFile::remove(browserLog);
    QFile::remove(QDir(fakeBin).filePath(QStringLiteral("google-chrome")));
    QFile::remove(QDir(fakeBin).filePath(QStringLiteral("firefox")));

    QAction *browserAction = findActionByShortcut(&window, QKeySequence(Qt::Key_F11));
    check(browserAction != nullptr, QStringLiteral("找到 F11 浏览器动作"));
    check(openFileFromTree(&window, htmlPage), QStringLiteral("打开 page.html"));
    pump(200);
    check(dynamic_cast<QPlainTextEdit *>(tabs->currentWidget()) != nullptr,
          QStringLiteral("HTML 默认仍以文本编辑器打开"));
    IEditor *htmlEditor = editorAt(&window, tabs->currentIndex());
    check(browserAction && browserAction->isVisible() && browserAction->isEnabled()
              && browserAction->text() == QStringLiteral("Browser (F11)"),
          QStringLiteral("HTML 文件显示「浏览器(F11)」（当前 %1，文案 %2，可见 %3，启用 %4）")
              .arg(htmlEditor ? htmlEditor->filePath() : QStringLiteral("<无>"),
                   browserAction ? browserAction->text() : QStringLiteral("<空>"))
              .arg(browserAction && browserAction->isVisible())
              .arg(browserAction && browserAction->isEnabled()));

    // 只装 Chrome：用 Chrome 打开，并传入本地 file:// 地址
    installFakeBrowser(QStringLiteral("google-chrome"));
    browserAction->trigger();
    pump(300);
    check(browserCalls().contains(QStringLiteral("google-chrome")),
          QStringLiteral("触发 F11 调用了 google-chrome（%1）").arg(browserCalls().trimmed()));
    check(browserCalls().contains(QStringLiteral("file://")) && browserCalls().contains(QStringLiteral("page.html")),
          QStringLiteral("传给浏览器的是本地文件地址"));

    // 同时装 Firefox 与 Chrome：优先 Firefox
    clearBrowserLog();
    installFakeBrowser(QStringLiteral("firefox"));
    browserAction->trigger();
    pump(300);
    check(browserCalls().contains(QStringLiteral("firefox"))
              && !browserCalls().contains(QStringLiteral("google-chrome")),
          QStringLiteral("Firefox 优先于 Chrome（%1）").arg(browserCalls().trimmed()));

    // 只有 Chrome：退回 Chrome
    clearBrowserLog();
    QFile::remove(QDir(fakeBin).filePath(QStringLiteral("firefox")));
    browserAction->trigger();
    pump(300);
    check(browserCalls().contains(QStringLiteral("google-chrome")),
          QStringLiteral("没有 Firefox 时用 Chrome（%1）").arg(browserCalls().trimmed()));

    // 未保存修改：先询问是否保存，保存后浏览器读到的是新内容
    clearBrowserLog();
    check(makeDirty(&window, htmlPage, QStringLiteral("<p>dirty-marker</p>")),
          QStringLiteral("page.html 进入已修改状态"));
    armSavePromptAnswer(QStringLiteral("Save"));
    browserAction->trigger();
    pump(400);
    check(readFile(htmlPage).contains(QStringLiteral("dirty-marker")),
          QStringLiteral("确认保存后磁盘内容包含新编辑"));
    check(browserCalls().contains(QStringLiteral("google-chrome")),
          QStringLiteral("保存后仍然打开浏览器"));

    // HTML 切到十六进制后 F11 仍然可用
    QAction *hexToggle = findActionByShortcut(&window, QKeySequence(Qt::Key_F10));
    if (hexToggle) {
        hexToggle->trigger();
        pump(300);
        check(dynamic_cast<HexEditor *>(tabs->currentWidget()) != nullptr,
              QStringLiteral("HTML 切到十六进制视图"));
        check(browserAction && browserAction->isVisible(),
              QStringLiteral("十六进制视图下 F11 仍然可见"));
        hexToggle->trigger();
        pump(300);
    }

    // 文件名含空格：传给浏览器的命令行参数必须是完整百分号编码
    const QString spacedPage = QDir(dirB).filePath(QStringLiteral("space page.html"));
    writeFile(spacedPage, QStringLiteral("<html><body>space</body></html>\n"));
    pump(400);
    check(openFileFromTree(&window, spacedPage), QStringLiteral("打开含空格的 HTML"));
    pump(100);
    clearBrowserLog();
    browserAction->trigger();
    pump(300);
    check(browserCalls().contains(QStringLiteral("space%20page.html")),
          QStringLiteral("文件名空格被百分号编码（%1）").arg(browserCalls().trimmed()));

    // 非 HTML 文件隐藏 F11
    check(openFileFromTree(&window, fileB1), QStringLiteral("打开非 HTML 文件 b1.cpp"));
    pump(100);
    check(browserAction && !browserAction->isVisible(),
          QStringLiteral("非 HTML 文件隐藏「浏览器(F11)」"));

    qputenv("PATH", oldPath);
    QFile::remove(browserLog);

    // ---- 场景 18：空目录下新增文件/子目录的实时刷新 ----
    out << QStringLiteral("\n场景 18：空目录实时刷新\n");
    out.flush();
    const QString dirEmpty = QDir(tempRoot.path()).filePath(QStringLiteral("projectEmpty"));
    QDir().mkpath(dirEmpty);
    // 先把遗留标签页保存并关掉，否则关闭目录会弹未保存提示卡住探针
    for (int i = 0; i < tabs->count(); ++i) {
        IEditor *ed = editorAt(&window, i);
        if (ed && ed->isDirty())
            ed->saveFile();
    }
    while (tabs->count() > 0) {
        tabs->tabCloseRequested(0);
        pump(50);
    }
    window.openProjectDirectory(dirEmpty);
    pump(400);
    QTreeWidget *emptyTree = projectTree(&window);
    check(emptyTree && emptyTree->topLevelItemCount() == 1, QStringLiteral("空目录只有一个根节点"));
    QTreeWidgetItem *rootNode =
        emptyTree && emptyTree->topLevelItemCount() > 0 ? emptyTree->topLevelItem(0) : nullptr;
    check(rootNode && rootNode->childCount() == 0, QStringLiteral("初始没有子节点"));
    writeFile(QDir(dirEmpty).filePath(QStringLiteral("fresh.txt")), QStringLiteral("hello\n"));
    pump(800);
    check(rootNode && rootNode->childCount() == 1,
          QStringLiteral("新增文件后目录树出现该文件（实际 %1 个子节点）")
              .arg(rootNode ? rootNode->childCount() : -1));
    QDir().mkpath(QDir(dirEmpty).filePath(QStringLiteral("newdir")));
    pump(800);
    check(rootNode && rootNode->childCount() == 2,
          QStringLiteral("新增子目录后目录树出现该目录（实际 %1 个子节点）")
              .arg(rootNode ? rootNode->childCount() : -1));

    // 新建时为空、之后才写入文件的子目录：必须补出子节点，否则没有展开箭头、内容永远看不到
    writeFile(QDir(dirEmpty).filePath(QStringLiteral("newdir/a.txt")), QStringLiteral("a\n"));
    pump(800);
    QTreeWidgetItem *newDirNode = nullptr;
    if (rootNode) {
        for (int i = 0; i < rootNode->childCount(); ++i) {
            if (rootNode->child(i)->text(0) == QStringLiteral("newdir"))
                newDirNode = rootNode->child(i);
        }
    }
    check(newDirNode && newDirNode->childCount() == 1,
          QStringLiteral("新建空子目录内写入文件后补出子节点（实际 %1 个）")
              .arg(newDirNode ? newDirNode->childCount() : -1));

    // 根目录刷新会先摘后挂子节点，已展开的子目录不能被回缩
    newDirNode->setExpanded(true);
    pump(200);
    check(newDirNode && newDirNode->isExpanded(),
          QStringLiteral("子目录可以展开"));
    writeFile(QDir(dirEmpty).filePath(QStringLiteral("second.txt")), QStringLiteral("two\n"));
    pump(800);
    check(newDirNode && newDirNode->isExpanded(),
          QStringLiteral("根目录刷新后子目录仍保持展开"));

    // 打开时就为空的子目录同样要补：它没有展开箭头，无法靠展开触发同步
    const QString dirEmpty2 = QDir(tempRoot.path()).filePath(QStringLiteral("projectEmpty2"));
    QDir().mkpath(QDir(dirEmpty2).filePath(QStringLiteral("pre")));
    window.openProjectDirectory(dirEmpty2);
    pump(400);
    QTreeWidget *tree2 = projectTree(&window);
    QTreeWidgetItem *root2 =
        tree2 && tree2->topLevelItemCount() > 0 ? tree2->topLevelItem(0) : nullptr;
    QTreeWidgetItem *preNode = root2 && root2->childCount() == 1 ? root2->child(0) : nullptr;
    check(preNode && preNode->text(0) == QStringLiteral("pre") && preNode->childCount() == 0,
          QStringLiteral("打开时为空的子目录初始没有子节点"));
    writeFile(QDir(dirEmpty2).filePath(QStringLiteral("pre/x.cpp")), QStringLiteral("int x;\n"));
    pump(800);
    check(preNode && preNode->childCount() == 1,
          QStringLiteral("打开时为空子目录新增文件后补出子节点（实际 %1 个）")
              .arg(preNode ? preNode->childCount() : -1));

    pump(300);

    // ---- 场景 19：Ctrl+F 聚焦"搜索内容"编辑框 ----
    out << QStringLiteral("\n场景 19：Ctrl+F 聚焦搜索框\n");
    out.flush();
    window.openProjectDirectory(dirA);
    check(waitUntilScanFinished(&window, 30000), QStringLiteral("目录 A 扫描完成，Ctrl+F 可用"));
    QLineEdit *focusSearch = searchEdit(&window);
    QAction *focusAction = findActionByShortcut(&window, QKeySequence(QKeySequence::Find));
    check(focusSearch && focusAction, QStringLiteral("找到绑定 Ctrl+F 的动作与搜索输入框"));
    if (focusSearch && focusAction) {
        check(focusAction->text() == QStringLiteral("Find (Ctrl+F)"),
              QStringLiteral("Ctrl+F 动作文案为「查找(Ctrl+F)」（实际 %1）").arg(focusAction->text()));
        check(focusAction->isEnabled() && focusSearch->isEnabled(),
              QStringLiteral("有工程时 Ctrl+F 动作与搜索框均可用"));

        // 离屏平台下窗口通常不是"活动窗口"，QWidget::hasFocus() 恒为假；
        // 改看窗口内部的焦点控件（setFocus 后即使窗口未激活也会记录）。
        auto focused = [&window, focusSearch]() {
            return QApplication::focusWidget() == focusSearch
                   || window.focusWidget() == focusSearch;
        };

        // 先把焦点移出搜索框
        if (QTreeWidget *treeFocus = projectTree(&window))
            treeFocus->setFocus();
        tabs->setFocus();
        pump(50);
        check(!focused(), QStringLiteral("触发前焦点不在搜索框"));

        // 保留并全选原有搜索词，随后聚焦（不触发搜索）
        focusSearch->setText(QStringLiteral("alpha"));
        const int beforeSearchResults = searchResultCount(&window);
        focusAction->trigger();
        pump(50);
        check(focused(), QStringLiteral("Ctrl+F 后焦点切到搜索框"));
        check(focusSearch->text() == QStringLiteral("alpha"),
              QStringLiteral("原有搜索词被保留（%1）").arg(focusSearch->text()));
        check(focusSearch->hasSelectedText(), QStringLiteral("原有搜索词处于全选状态"));
        check(searchResultCount(&window) == beforeSearchResults,
              QStringLiteral("Ctrl+F 只聚焦、不触发搜索"));

        // 回车后才真正执行搜索，语义与 F3 不冲突
        focusSearch->returnPressed();
        pump(100);

        // 无工程时动作与搜索框一起灰显，触发不应改变焦点
        QAction *closeDirAction = findActionByText(&window, QStringLiteral("Close Directory"));
        check(closeDirAction != nullptr, QStringLiteral("找到「关闭目录」动作"));
        if (closeDirAction) {
            closeDirAction->trigger();
            pump(300);
            check(!focusAction->isEnabled() && !focusSearch->isEnabled(),
                  QStringLiteral("无工程时 Ctrl+F 动作与搜索框灰显"));
            focusAction->trigger(); // 灰显动作不应产生任何效果
            pump(50);
            check(!focused(), QStringLiteral("无工程时触发 Ctrl+F 不改变焦点"));
        }
    }

    // ---- 场景 20：左右面板宽度按目录分别保存与恢复 ----
    out << QStringLiteral("\n场景 20：面板宽度按目录保存\n");
    out.flush();
    const QString dirDock = QDir(tempRoot.path()).filePath(QStringLiteral("projectDock"));
    QDir().mkpath(dirDock);
    window.openProjectDirectory(dirDock);
    pump(400);

    auto dockOf = [](QWidget *widget) -> QDockWidget * {
        for (QWidget *parent = widget; parent; parent = parent->parentWidget()) {
            if (auto *dock = qobject_cast<QDockWidget *>(parent))
                return dock;
        }
        return nullptr;
    };
    auto sideDockOf = [&dockOf](MainWindow *target) -> QDockWidget * {
        QDockWidget *projectDock = dockOf(projectTree(target));
        QDockWidget *sideDock = nullptr;
        for (QDockWidget *dock : target->findChildren<QDockWidget *>()) {
            if (dock != projectDock)
                sideDock = dock;
        }
        return sideDock;
    };

    QDockWidget *projectDock = dockOf(projectTree(&window));
    QDockWidget *sideDock = sideDockOf(&window);
    check(projectDock && sideDock, QStringLiteral("找到左右两侧面板"));
    if (projectDock && sideDock) {
        window.resizeDocks({projectDock, sideDock}, {360, 760}, Qt::Horizontal);
        pump(200);
        const int projectWidth = projectDock->width();
        const int sideWidth = sideDock->width();
        check(qAbs(projectWidth - 360) <= 40 && qAbs(sideWidth - 760) <= 40,
              QStringLiteral("拖动后宽度生效（%1 / %2）").arg(projectWidth).arg(sideWidth));

        // 关闭窗口触发落盘；扫描收尾可能推迟关闭，等到真正隐藏为止
        window.close();
        for (int i = 0; i < 40 && window.isVisible(); ++i)
            pump(100);
        check(!window.isVisible(), QStringLiteral("窗口已关闭并保存布局"));

        MainWindow window2;
        window2.show();
        pump(100);
        window2.openProjectDirectory(dirDock);
        pump(400);
        QDockWidget *projectDock2 = dockOf(projectTree(&window2));
        QDockWidget *sideDock2 = sideDockOf(&window2);
        check(projectDock2 && sideDock2, QStringLiteral("重新打开后找到两侧面板"));
        if (projectDock2 && sideDock2) {
            check(qAbs(projectDock2->width() - projectWidth) <= 40
                      && qAbs(sideDock2->width() - sideWidth) <= 40,
                  QStringLiteral("重新打开后恢复该目录的宽度（%1 / %2）")
                      .arg(projectDock2->width())
                      .arg(sideDock2->width()));

            window2.openProjectDirectory(dirA);
            pump(500);
            // Qt6 的字体/样式度量会使侧栏内容的最小宽度变大（本机为 596），
            // resizeDocks 请求的默认 520 会被最小宽度钳制，因此以实际可达宽度为准。
            const int expectedSideWidth = qMax(520, sideDock2->minimumSizeHint().width());
            check(qAbs(projectDock2->width() - 260) <= 60
                      && qAbs(sideDock2->width() - expectedSideWidth) <= 60,
                  QStringLiteral("未记录过的目录回到默认宽度（%1 / %2）")
                      .arg(projectDock2->width())
                      .arg(sideDock2->width()));
        }
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
