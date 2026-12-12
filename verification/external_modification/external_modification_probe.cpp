// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
// P0-6: per-Tab 外部修改检测（mtime+size 基线，保存前比对，不依赖索引 fileStats）。
#include "CodeEditor.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTextStream>

static int gFailures = 0;
static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

static QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 2;
    const QString path = QDir(tmp.path()).filePath(QStringLiteral("sample.cpp"));

    const QByteArray original = "int main(){return 0;}\n";
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return 2;
        file.write(original);
    }

    CodeEditor editor;
    QString error;
    check(editor.loadFile(path, &error), QStringLiteral("loadFile ok"));
    check(!editor.isFileExternallyModified(),
          QStringLiteral("no change detected right after open"));
    check(editor.externalChangeWarningEnabled(),
          QStringLiteral("external change warning enabled by default"));
    check(error.isEmpty(), QStringLiteral("loadFile reports no error"));

    // 模拟其它程序改写同一文件：内容变长，size 与 mtime 都变化
    const QByteArray external = "#include <cstdio>\nint main(){return 1;}\n";
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return 2;
        file.write(external);
    }
    check(editor.isFileExternallyModified(), QStringLiteral("external change detected"));

    // 本地编辑后写回原文件：警告模式下必须拦住，磁盘保持外部内容
    editor.selectAll();
    editor.insertPlainText(QStringLiteral("int x = 42;\n"));
    check(editor.document()->isModified(), QStringLiteral("editor dirty after local edit"));

    error.clear();
    check(!editor.saveFile(&error), QStringLiteral("save blocked in warning mode"));
    check(!error.isEmpty(), QStringLiteral("blocked save reports a reason"));
    check(readAll(path) == external, QStringLiteral("disk unchanged after blocked save"));

    // 用户确认覆盖：关闭警告后保存应成功，并刷新基线
    editor.setExternalChangeWarningEnabled(false);
    error.clear();
    const bool saved = editor.saveFile(&error);
    check(saved, QStringLiteral("save allowed when warnings off") + (saved ? QString()
                                                                        : QStringLiteral(" [")
                                                                              + error
                                                                              + QStringLiteral("]")));
    check(readAll(path) == QByteArray("int x = 42;\n"),
          QStringLiteral("save overwrote external content"));
    check(!editor.isFileExternallyModified(), QStringLiteral("baseline refreshed after save"));

    // 基线刷新后再次外部改动仍能识别，说明复用的是磁盘状态而不是一次性标志
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
            return 2;
        file.write("// touched\n");
    }
    check(editor.isFileExternallyModified(), QStringLiteral("detection works again after refresh"));

    // 用户选择“重新载入”：丢弃标签页内容，按磁盘现状重建文档与基线
    error.clear();
    const bool reloaded = editor.loadFile(path, &error);
    check(reloaded, QStringLiteral("reload after external change succeeds")
                        + (reloaded ? QString() : QStringLiteral(" [") + error + QStringLiteral("]")));
    check(editor.toPlainText() == QString::fromUtf8(readAll(path)),
          QStringLiteral("reload shows disk content"));
    check(!editor.isFileExternallyModified(), QStringLiteral("reload refreshes baseline"));

    QTextStream out(stdout);
    if (gFailures == 0)
        out << "ALL PASSED\n";
    else
        out << gFailures << " FAILURES\n";
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
