// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 场景探针：验证目录树双击办公文档时的打开方式。
//   场景 1：白名单扩展名分类（docx/pdf/rtf 外开；txt/bin/svg 不在此列）
//   场景 2：普通文本仍进入文本编辑器
//   场景 3：白名单外的二进制仍进入十六进制编辑器
//   场景 4：系统无法外开时回退十六进制，绝不按文本编辑二进制
//
// 真实外开依赖桌面会话，offscreen 平台插件的 openDocument 恒为不支持，
// 因此自动化部分只验证分类与回退路径；在桌面会话里手动运行本探针，
// 可观察 docx/pdf 是否交给系统默认程序（此时场景 4 会因外开成功而跳过标签页断言）。
//
// 用法：QT_QPA_PLATFORM=offscreen ./document_open_probe

#include "Editor.h"
#include "MainWindow.h"
#include "MainWindowSupport.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTabWidget>
#include <QTemporaryDir>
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

static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(1);
}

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

    tree->itemDoubleClicked(target, 0);
    QApplication::processEvents(QEventLoop::AllEvents, 50);
    return true;
}

static void writeFileRaw(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(data);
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

    const QString docx = QDir(tempRoot.path()).filePath(QStringLiteral("report.docx"));
    const QString text = QDir(tempRoot.path()).filePath(QStringLiteral("notes.txt"));
    const QString binary = QDir(tempRoot.path()).filePath(QStringLiteral("blob.bin"));

    QByteArray zipLike("PK\x03\x04", 4);
    zipLike.append('\0');
    zipLike.append(QByteArrayLiteral("docx payload"));
    writeFileRaw(docx, zipLike);
    writeFileRaw(text, QByteArrayLiteral("alpha\nbeta\n"));

    QByteArray raw;
    raw.append('\0');
    raw.append('\1');
    raw.append('\2');
    writeFileRaw(binary, raw);

    // ---- 场景 1：扩展名白名单 ----
    out << QStringLiteral("\n场景 1：办公文档扩展名分类\n");
    check(isExternalDocumentFile(docx), QStringLiteral("docx 属于外开白名单"));
    check(isExternalDocumentFile(QStringLiteral("a.pdf")), QStringLiteral("pdf 属于外开白名单"));
    check(isExternalDocumentFile(QStringLiteral("a.rtf")), QStringLiteral("rtf 属于外开白名单"));
    check(!isExternalDocumentFile(text), QStringLiteral("txt 不在外开白名单"));
    check(!isExternalDocumentFile(binary), QStringLiteral("bin 不在外开白名单"));
    check(!isExternalDocumentFile(QStringLiteral("a.svg")), QStringLiteral("svg 不在外开白名单"));

    MainWindow window;
    window.show();
    pump(100);
    window.openProjectDirectory(tempRoot.path());
    pump(500);

    // 打开工程后再清空 PATH，避免影响索引阶段对 clangd/git 等外部工具的探测
    const QString emptyDir = QDir(tempRoot.path()).filePath(QStringLiteral("no-opener"));
    QDir().mkpath(emptyDir);
    qputenv("PATH", QFile::encodeName(emptyDir));

    QTabWidget *tabs = editorTabs(&window);

    // ---- 场景 2：普通文本仍进文本编辑器 ----
    out << QStringLiteral("\n场景 2：普通文本仍进入编辑器\n");
    const int beforeText = tabs ? tabs->count() : 0;
    check(openFileFromTree(&window, text), QStringLiteral("目录树双击 notes.txt"));
    pump(100);
    check(tabs && tabs->count() == beforeText + 1, QStringLiteral("txt 新建了标签页"));
    IEditor *textEditor = tabs ? dynamic_cast<IEditor *>(tabs->currentWidget()) : nullptr;
    check(textEditor && !textEditor->isHex(), QStringLiteral("txt 以文本编辑器打开"));

    // ---- 场景 3：白名单外二进制仍进十六进制编辑器 ----
    out << QStringLiteral("\n场景 3：普通二进制仍用十六进制查看\n");
    const int beforeBinary = tabs ? tabs->count() : 0;
    check(openFileFromTree(&window, binary), QStringLiteral("目录树双击 blob.bin"));
    pump(100);
    check(tabs && tabs->count() == beforeBinary + 1, QStringLiteral("bin 新建了标签页"));
    IEditor *binEditor = tabs ? dynamic_cast<IEditor *>(tabs->currentWidget()) : nullptr;
    check(binEditor && binEditor->isHex(), QStringLiteral("bin 以十六进制编辑器打开"));

    // ---- 场景 4：无法外开时回退十六进制 ----
    out << QStringLiteral("\n场景 4：无关联程序时回退\n");
    const int beforeDocx = tabs ? tabs->count() : 0;
    check(openFileFromTree(&window, docx), QStringLiteral("目录树双击 report.docx"));
    pump(200);
    if (tabs && tabs->count() == beforeDocx) {
        out << QStringLiteral("  SKIP 桌面会话已外开 docx，回退路径不适用\n");
    } else {
        check(tabs && tabs->count() == beforeDocx + 1, QStringLiteral("回退时新建了标签页"));
        IEditor *fallbackEditor = tabs ? dynamic_cast<IEditor *>(tabs->currentWidget()) : nullptr;
        check(fallbackEditor && fallbackEditor->isHex(),
              QStringLiteral("docx 回退为十六进制，不按文本编辑"));
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
