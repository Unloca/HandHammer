// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 探针：验证代码编辑器的自动换行开关与折行下的滚动定位。
//   场景 1：默认不折行；开启后进入 WidgetWidth，并允许在任意位置断行
//   场景 2：长行开启折行后确实占用多个视觉行
//   场景 3：不折行时 setTopOffset ↔ topOffset 往返一致
//   场景 4：折行时 setTopOffset ↔ topOffset 往返一致
//   场景 5：关闭折行后往返仍然一致（切换不会留下错误滚动位置）
//
// 场景 3~5 是这次改动的核心：QPlainTextEdit 的滚动条在折行模式下单位是
// 视觉行而非逻辑块，直接 setValue(blockNumber) 会落到前一个块的中间。
//
// 用法：QT_QPA_PLATFORM=offscreen ./word_wrap_probe

#include "CodeEditor.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextStream>
#include <QStringList>

static int gFailures = 0;

// firstVisibleBlock()/blockBoundingRect() 在 QPlainTextEdit 里是 protected，
// 探针需要直接观察它们，用 using 声明提升可见性（不改动被测代码）。
class ProbeEditor : public CodeEditor
{
public:
    using CodeEditor::CodeEditor;
    using QPlainTextEdit::blockBoundingRect;
    using QPlainTextEdit::firstVisibleBlock;
};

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
}

// 第 line 行（1 基）行首的 UTF-8 字节偏移，与编辑器内部换算同口径
static int lineStartOffset(const QByteArray &data, int line)
{
    int offset = 0;
    for (int i = 1; i < line && offset < data.size(); ++i) {
        const int nl = data.indexOf('\n', offset);
        if (nl < 0)
            return data.size();
        offset = nl + 1;
    }
    return offset;
}

static bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(data) == data.size();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    QTemporaryDir dir;
    if (!dir.isValid()) {
        QTextStream(stdout) << "FAIL 无法创建临时目录\n";
        return 1;
    }

    // 短行文件：不折行时一行一个块
    QByteArray shortData;
    for (int i = 0; i < 300; ++i)
        shortData += QByteArray("int value_") + QByteArray::number(i) + " = " + QByteArray::number(i)
            + ";\n";
    const QString shortPath = dir.filePath(QStringLiteral("short.cpp"));
    check(writeFile(shortPath, shortData), QStringLiteral("写入短行测试文件"));

    // 长行文件：每行 600 列且无空格，保证 WidgetWidth 下必然拆成多个视觉行
    QByteArray wideData;
    const QByteArray wideLine(600, 'x');
    for (int i = 0; i < 160; ++i)
        wideData += QByteArray("// ") + wideLine + "\n";
    const QString widePath = dir.filePath(QStringLiteral("wide.cpp"));
    check(writeFile(widePath, wideData), QStringLiteral("写入长行测试文件"));

    ProbeEditor editor;
    editor.resize(360, 240);
    editor.show();
    pump(60);

    // 场景 1：默认不折行，开关切换生效
    check(editor.lineWrapMode() == QPlainTextEdit::NoWrap,
          QStringLiteral("默认不折行"));
    check(!editor.wordWrapEnabled(), QStringLiteral("wordWrapEnabled 默认为假"));

    check(editor.loadFile(widePath), QStringLiteral("载入长行文件"));
    pump(60);

    // 场景 2：开启折行后长行占用多个视觉行（说明模式真的生效）
    editor.setWordWrapEnabled(true);
    pump(60);
    check(editor.lineWrapMode() == QPlainTextEdit::WidgetWidth,
          QStringLiteral("开启后进入 WidgetWidth"));
    check(editor.wordWrapEnabled(), QStringLiteral("wordWrapEnabled 为真"));
    check(editor.wordWrapMode() == QTextOption::WrapAtWordBoundaryOrAnywhere,
          QStringLiteral("折行允许在任意位置断开"));
    const QTextBlock wideBlock = editor.document()->findBlockByNumber(0);
    check(editor.blockBoundingRect(wideBlock).height() > editor.fontMetrics().height() * 2,
          QStringLiteral("长行折行后占用多个视觉行（高 %1 px）")
              .arg(editor.blockBoundingRect(wideBlock).height()));

    // 场景 4：折行模式下的滚动定位往返。取文档前/中/后三个位置。
    const int wideLines[] = {10, 80, 150};
    for (int line : wideLines) {
        const int offset = lineStartOffset(wideData, line);
        editor.setTopOffset(offset);
        pump(30);
        const int got = editor.topOffset();
        check(got == offset,
              QStringLiteral("折行时第 %1 行滚动到首行（期望 %2，实际 %3）")
                  .arg(line)
                  .arg(offset)
                  .arg(got));
        check(editor.firstVisibleBlock().blockNumber() == line - 1,
              QStringLiteral("折行时首可见块为第 %1 块（实际 %2）")
                  .arg(line - 1)
                  .arg(editor.firstVisibleBlock().blockNumber()));
    }

    // 场景 5：关闭折行后定位仍然往返一致。不折行时 160 块、视口约 14 行，
    // 滚动上限约 146 行，因此取 140 而不是 150（后者本来就无法滚到顶部）。
    editor.setWordWrapEnabled(false);
    pump(60);
    check(editor.lineWrapMode() == QPlainTextEdit::NoWrap,
          QStringLiteral("关闭后回到 NoWrap"));
    const int noWrapLines[] = {10, 80, 140};
    for (int line : noWrapLines) {
        const int offset = lineStartOffset(wideData, line);
        editor.setTopOffset(offset);
        pump(30);
        check(editor.topOffset() == offset,
              QStringLiteral("关闭折行后第 %1 行滚动到首行（期望 %2，实际 %3）")
                  .arg(line)
                  .arg(offset)
                  .arg(editor.topOffset()));
    }

    // 场景 3：短行文件在不折行模式下的往返（覆盖原有行为，防止回归）
    check(editor.loadFile(shortPath), QStringLiteral("载入短行文件"));
    pump(60);
    const int shortLines[] = {1, 2, 120, 280};
    for (int line : shortLines) {
        const int offset = lineStartOffset(shortData, line);
        editor.setTopOffset(offset);
        pump(20);
        check(editor.topOffset() == offset,
              QStringLiteral("不折行时第 %1 行滚动到首行（期望 %2，实际 %3）")
                  .arg(line)
                  .arg(offset)
                  .arg(editor.topOffset()));
    }

    // 边界：偏移超过文件末端时夹到底部且不抛异常
    editor.setTopOffset(shortData.size() + 1000);
    pump(20);
    check(editor.topOffset() <= shortData.size(),
          QStringLiteral("超范围偏移被夹到文件末尾（topOffset=%1）").arg(editor.topOffset()));

    QTextStream out(stdout);
    out << (gFailures == 0 ? "ALL PASSED\n" : QStringLiteral("FAILURES: %1\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
