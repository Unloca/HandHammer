// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 场景探针：验证 AI 运行期间的只读浏览模式。
//   场景 1：运行中左侧目录树与中央标签页仍可用
//   场景 2：已打开的编辑器切为只读，键入无效但可滚动/选中
//   场景 3：只读期间仍允许程序化写入（AI 回写内容不受影响）
//   场景 4：运行中新打开的文件同样是只读
//   场景 5：只读期间仍可关闭文件标签页
//   场景 6：十六进制编辑器只读时无效写入，且保留方向键浏览
//   场景 7：运行结束后编辑器恢复可写、标签页可以正常关闭
//
// 用法：QT_QPA_PLATFORM=offscreen ./view_only_probe

#include "Editor.h"
#include "HexEditor.h"
#include "MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextStream>
#include <QThread>
#include <QTreeWidget>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

// 空转事件循环，让打开文件、扫描收尾等任务跑完
static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(1);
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

static QTabWidget *editorTabs(MainWindow *window)
{
    return qobject_cast<QTabWidget *>(window->centralWidget());
}

static QDockWidget *dockOf(QWidget *widget)
{
    for (QWidget *parent = widget; parent; parent = parent->parentWidget()) {
        if (auto *dock = qobject_cast<QDockWidget *>(parent))
            return dock;
    }
    return nullptr;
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

    tree->itemDoubleClicked(target, 0); // Qt5 公有信号，等同于用户双击
    QApplication::processEvents(QEventLoop::AllEvents, 50);
    return true;
}

static IEditor *currentEditor(MainWindow *window)
{
    QTabWidget *tabs = editorTabs(window);
    if (!tabs)
        return nullptr;
    return dynamic_cast<IEditor *>(tabs->currentWidget());
}

static QPlainTextEdit *textEditor(IEditor *editor)
{
    return dynamic_cast<QPlainTextEdit *>(editor);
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

// 直接向控件发送按键，绕过快捷键系统，验证控件自身的只读行为
static void sendTextKey(QWidget *target, const QString &text)
{
    QKeyEvent press(QEvent::KeyPress, text.isEmpty() ? Qt::Key_unknown : text.at(0).toUpper().unicode(),
                    Qt::NoModifier, text);
    QApplication::sendEvent(target, &press);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTextStream out(stdout);

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid()) {
        out << QStringLiteral("无法创建临时目录\n");
        return 1;
    }

    const QString textOne = QDir(tempRoot.path()).filePath(QStringLiteral("one.txt"));
    const QString textTwo = QDir(tempRoot.path()).filePath(QStringLiteral("two.txt"));
    const QString binary = QDir(tempRoot.path()).filePath(QStringLiteral("blob.bin"));
    writeFile(textOne, QStringLiteral("alpha\nbeta\ngamma\n"));
    writeFile(textTwo, QStringLiteral("delta\nepsilon\n"));
    QByteArray raw;
    raw.append('\0');
    raw.append('\1');
    raw.append('\2');
    raw.append('\3');
    writeFileRaw(binary, raw);

    MainWindow window;
    window.show();
    pump(100);
    window.openProjectDirectory(tempRoot.path());
    pump(500);

    // ---- 场景 1：运行前正常打开并编辑 ----
    out << QStringLiteral("\n场景 1：运行前编辑器可写\n");
    check(openFileFromTree(&window, textOne), QStringLiteral("目录树双击打开 one.txt"));
    pump(100);
    QTabWidget *tabs = editorTabs(&window);
    IEditor *editorOne = currentEditor(&window);
    QPlainTextEdit *plainOne = textEditor(editorOne);
    check(tabs && tabs->count() == 1 && plainOne != nullptr, QStringLiteral("one.txt 已在标签页中打开"));
    check(plainOne && !plainOne->isReadOnly(), QStringLiteral("运行前文本编辑器可写"));
    const QString originalOne = plainOne ? plainOne->toPlainText() : QString();

    // ---- 场景 2：进入 AI 运行期只读浏览 ----
    out << QStringLiteral("\n场景 2：AI 运行期只读浏览\n");
    check(QMetaObject::invokeMethod(&window, "setAiBusy", Q_ARG(bool, true)),
          QStringLiteral("调用 setAiBusy(true)"));
    pump(100);

    QTreeWidget *tree = projectTree(&window);
    QDockWidget *projectDock = dockOf(tree);
    check(tree && tree->isEnabled(), QStringLiteral("左侧目录树保持可用"));
    check(projectDock && projectDock->isEnabled(), QStringLiteral("左侧面板保持可用"));
    check(tabs && tabs->isEnabled(), QStringLiteral("中央标签页保持可用"));
    check(plainOne && plainOne->isReadOnly(), QStringLiteral("已打开的文本编辑器切为只读"));

    if (plainOne) {
        sendTextKey(plainOne, QStringLiteral("X"));
        pump(30);
        check(plainOne->toPlainText() == originalOne, QStringLiteral("只读期间键入不改变内容"));
        check(!plainOne->document()->isModified(), QStringLiteral("只读期间键入不产生未保存修改"));
    }

    // ---- 场景 3：只读不影响程序化写入（AI 回写内容的路径） ----
    out << QStringLiteral("\n场景 3：程序化写入仍可用\n");
    if (plainOne) {
        QTextCursor cursor(plainOne->document());
        cursor.select(QTextCursor::Document);
        cursor.insertText(QStringLiteral("ai-write"));
        check(plainOne->toPlainText() == QStringLiteral("ai-write"),
              QStringLiteral("只读编辑器仍可被程序化写入"));
        // 恢复原内容并清除修改标记，避免后续关闭时弹出保存提示
        plainOne->setPlainText(originalOne);
        plainOne->document()->setModified(false);
    }

    // ---- 场景 4：运行中新开文件同样只读 ----
    out << QStringLiteral("\n场景 4：运行中新开的文件只读\n");
    check(openFileFromTree(&window, textTwo), QStringLiteral("运行中从目录树打开 two.txt"));
    pump(100);
    check(tabs && tabs->count() == 2, QStringLiteral("运行期间可以新开标签页"));
    IEditor *editorTwo = currentEditor(&window);
    QPlainTextEdit *plainTwo = textEditor(editorTwo);
    check(plainTwo && plainTwo->isReadOnly(), QStringLiteral("新打开的文本编辑器为只读"));
    if (plainTwo) {
        const QString before = plainTwo->toPlainText();
        sendTextKey(plainTwo, QStringLiteral("Y"));
        pump(30);
        check(plainTwo->toPlainText() == before, QStringLiteral("新开编辑器键入无效"));
    }
    check(plainOne && plainOne->isReadOnly(), QStringLiteral("原有编辑器仍保持只读"));

    // ---- 场景 5：只读期间仍可关闭标签页 ----
    out << QStringLiteral("\n场景 5：只读期间可关闭标签页\n");
    if (tabs) {
        const int before = tabs->count();
        tabs->tabCloseRequested(0);
        pump(80);
        check(tabs->count() == before - 1, QStringLiteral("请求关闭标签页被允许"));
    }

    // ---- 场景 6：十六进制编辑器只读 ----
    out << QStringLiteral("\n场景 6：十六进制编辑器只读\n");
    check(openFileFromTree(&window, binary), QStringLiteral("运行中打开二进制文件"));
    pump(100);
    IEditor *hex = currentEditor(&window);
    auto *hexEditor = dynamic_cast<HexEditor *>(hex);
    check(hexEditor != nullptr, QStringLiteral("二进制文件以十六进制编辑器打开"));
    if (hexEditor) {
        check(!hexEditor->isDirty(), QStringLiteral("十六进制编辑器初始未修改"));
        sendTextKey(static_cast<QWidget *>(hexEditor), QStringLiteral("4"));
        pump(30);
        check(!hexEditor->isDirty(), QStringLiteral("只读期间十六进制键入不产生修改"));

        // 方向键仍然可用：光标从第 1 字节移到第 2 字节
        QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        QApplication::sendEvent(static_cast<QWidget *>(hexEditor), &right);
        pump(30);
        check(hexEditor->currentColumn() == 1, QStringLiteral("只读期间方向键仍可移动光标"));
    }

    // ---- 场景 7：运行结束后恢复可写与可关闭 ----
    out << QStringLiteral("\n场景 7：运行结束后恢复\n");
    check(QMetaObject::invokeMethod(&window, "setAiBusy", Q_ARG(bool, false)),
          QStringLiteral("调用 setAiBusy(false)"));
    pump(100);

    QTabWidget *tabsAfter = editorTabs(&window);
    QWidget *firstPage = tabsAfter && tabsAfter->count() > 0 ? tabsAfter->widget(0) : nullptr;
    auto *firstPlain = dynamic_cast<QPlainTextEdit *>(firstPage);
    check(firstPlain && !firstPlain->isReadOnly(), QStringLiteral("运行结束后文本编辑器恢复可写"));
    if (firstPlain) {
        firstPlain->moveCursor(QTextCursor::End);
        const QString before = firstPlain->toPlainText();
        sendTextKey(firstPlain, QStringLiteral("Z"));
        pump(30);
        check(firstPlain->toPlainText() != before, QStringLiteral("运行结束后可以正常键入"));
        firstPlain->document()->setModified(false);
    }

    if (tabsAfter) {
        const int before = tabsAfter->count();
        tabsAfter->tabCloseRequested(0);
        pump(80);
        check(tabsAfter->count() == before - 1, QStringLiteral("运行结束后可以关闭标签页"));
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
