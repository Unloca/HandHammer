// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 探针：验证代码编辑器的输入提示（通用标识符补全）。
//   场景 1：自动触发至少需要两个字符，单个字符不弹窗
//   场景 2：输入前缀后弹窗包含候选来源提供的索引符号
//   场景 3：当前文件中出现过的词（局部变量等）会合并进候选
//   场景 4：回车接受候选时替换前缀而不是追加
//   场景 5：大小写不同的前缀也能匹配，并替换为候选的原始大小写
//   场景 6：Ctrl+Space 可以在只有一个字符时手动触发；方向键可切换选中项
//   场景 7：Esc 与输入非标识符字符都会收起弹窗
//   场景 9~11：点号/箭头后按变量声明解析结构体成员，支持成员前缀过滤与插入
//   场景 12：成员赋值后按工程源码推断常量候选（宏/枚举）并按权重排序
//
// 用法：QT_QPA_PLATFORM=offscreen ./completion_probe

#include "CodeEditor.h"
#include "IndexBuilder.h"
#include "MemberCompletion.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QKeyEvent>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextStream>
#include <QVector>

#include <algorithm>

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
}

// 模拟工程索引：按前缀（不区分大小写）返回候选
static QStringList stubCandidates(const QString &prefix, const QString &filePath, int limit)
{
    Q_UNUSED(filePath);
    const QStringList all = {
        QStringLiteral("tcp_pcb"),
        QStringLiteral("tcp_bind"),
        QStringLiteral("TCP_FLAG"),
        QStringLiteral("tcp_local_id"),
        QStringLiteral("g_sys_error"),
        QStringLiteral("g_sys_param"),
    };
    QStringList matched;
    for (const QString &name : all) {
        if (name.startsWith(prefix, Qt::CaseInsensitive))
            matched.append(name);
    }
    return matched.mid(0, limit);
}

static QCompleter *completerOf(CodeEditor &editor)
{
    return editor.findChild<QCompleter *>();
}

static QStringList modelRows(QCompleter *completer)
{
    QStringList rows;
    QAbstractItemModel *model = completer ? completer->model() : nullptr;
    if (!model)
        return rows;
    for (int row = 0; row < model->rowCount(); ++row)
        rows.append(model->index(row, 0).data().toString());
    return rows;
}

static void typeText(CodeEditor &editor, const QString &text)
{
    QTextCursor cursor = editor.textCursor();
    cursor.movePosition(QTextCursor::End);
    editor.setTextCursor(cursor);
    editor.insertPlainText(text);
}

static void sendKeyTo(QWidget *target, int key, const QString &text = QString(),
                      Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
    QApplication::sendEvent(target, &press);
}

static void sendKey(CodeEditor &editor, int key, const QString &text = QString(),
                    Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    sendKeyTo(&editor, key, text, modifiers);
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    CodeEditor editor;
    editor.resize(640, 480);
    editor.setCompletionProvider(&stubCandidates);
    editor.show();
    editor.activateWindow();
    editor.setFocus(Qt::OtherFocusReason);
    pump(200);
    check(editor.hasFocus(), QStringLiteral("编辑器获得焦点（后续场景前提）"));

    QCompleter *completer = completerOf(editor);
    check(completer != nullptr, QStringLiteral("编辑器创建了补全器"));
    if (!completer) {
        QTextStream out(stdout);
        out << "FAILED: 无法继续，缺少 QCompleter\n";
        return 1;
    }

    // 成员补全：合成一个与真实 global.h 结构一致的最小工程
    QTemporaryDir project;
    check(project.isValid(), QStringLiteral("创建成员补全临时工程"));
    {
        QFile file(project.filePath(QStringLiteral("global.h")));
        check(file.open(QIODevice::WriteOnly | QIODevice::Truncate),
              QStringLiteral("写入成员补全测试头文件"));
        file.write("typedef struct _strSysParam {\n"
                   "    U8 m_SysState;\n"
                   "    U8 m_EnableLog;\n"
                   "    U8 m_EnableSysLog : 1;\n"
                   "    U8 m_DisableLogMenu;\n"
                   "} strSysParam;\n"
                   "extern strSysParam g_sys_param;\n");
    }
    {
        QFile file(project.filePath(QStringLiteral("reader.c")));
        check(file.open(QIODevice::WriteOnly | QIODevice::Truncate),
              QStringLiteral("写入赋值右值测试源文件"));
        file.write("void init_comm(void)\n"
                   "{\n"
                   "    g_sys_param.m_ComMode = PRINT_COMM_USB;\n"
                   "    if (g_sys_param.m_PrintMode == PRINT_COMM_USART) {\n"
                   "    }\n"
                   "    if (g_sys_param.m_PrintMode != PRINT_COMM_USB) {\n"
                   "    }\n"
                   "    g_sys_param.m_ComMode = mode;\n"
                   "}\n");
    }

    QVector<KeywordRecord> keywords = {
        {QStringLiteral("_strSysParam"), QStringLiteral("StructDecl"), QStringLiteral("global.h"), 1},
        {QStringLiteral("PRINT_COMM_USART"), QStringLiteral("macro definition"),
         QStringLiteral("define.h"), 1},
        {QStringLiteral("PRINT_COMM_USB"), QStringLiteral("macro definition"),
         QStringLiteral("define.h"), 2},
        {QStringLiteral("g_sys_param"), QStringLiteral("VarDecl"), QStringLiteral("global.h"), 7},
        {QStringLiteral("strSysParam"), QStringLiteral("TypedefDecl"), QStringLiteral("global.h"), 6},
    };
    std::sort(keywords.begin(), keywords.end(),
              [](const KeywordRecord &a, const KeywordRecord &b) {
                  return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
              });

    const QStringList members = MemberCompletion::candidates(
        keywords, project.path(), QStringLiteral("g_sys_param"), QString(), 20);
    check(members.size() == 4, QStringLiteral("解析出结构体的 4 个成员（实际：%1）")
                                   .arg(members.size()));
    check(members.contains(QStringLiteral("m_EnableSysLog")),
          QStringLiteral("位域成员 m_EnableSysLog 也在候选中"));
    const QStringList filtered = MemberCompletion::candidates(
        keywords, project.path(), QStringLiteral("g_sys_param"), QStringLiteral("m_Enable"), 20);
    check(filtered == QStringList({QStringLiteral("m_EnableLog"),
                                   QStringLiteral("m_EnableSysLog")}),
          QStringLiteral("成员前缀过滤正确（实际：%1）").arg(filtered.join(QLatin1Char(','))));

    QString locatedFile;
    int locatedLine = 0;
    const bool located = MemberCompletion::locate(
        keywords, project.path(), QStringLiteral("g_sys_param"),
        QStringLiteral("m_EnableSysLog"), &locatedFile, &locatedLine);
    check(located && locatedFile == QStringLiteral("global.h") && locatedLine == 4,
          QStringLiteral("定位成员定义到 global.h:4（实际：%1:%2）")
              .arg(locatedFile)
              .arg(locatedLine));

    const QStringList values = MemberCompletion::valueCandidates(
        keywords, project.path(),
        {QStringLiteral("global.h"), QStringLiteral("reader.c")},
        QStringLiteral("g_sys_param"), QStringLiteral("m_ComMode"), QString(), 20);
    check(values == QStringList({QStringLiteral("PRINT_COMM_USB"),
                                 QStringLiteral("PRINT_COMM_USART")}),
          QStringLiteral("赋值右值建议按权重排序（实际：%1）").arg(values.join(QLatin1Char(','))));

    editor.setValueCompletionProvider(
        [&keywords, &project](const QString &object, const QString &member,
                              const QString &prefix, const QString &filePath, int limit) {
            Q_UNUSED(filePath);
            return MemberCompletion::valueCandidates(
                keywords, project.path(),
                {QStringLiteral("global.h"), QStringLiteral("reader.c")}, object, member,
                prefix, limit);
        });

    editor.setMemberCompletionProvider(
        [&keywords, &project](const QString &object, const QString &prefix,
                              const QString &filePath, int limit) {
            Q_UNUSED(filePath);
            return MemberCompletion::candidates(keywords, project.path(), object, prefix, limit);
        });

    // 场景 1：单个字符不自动弹窗
    typeText(editor, QStringLiteral("t"));
    pump(300);
    check(!completer->popup()->isVisible(), QStringLiteral("单个字符不自动弹出候选"));

    // 场景 2：第二个字符触发，候选来自补全来源
    typeText(editor, QStringLiteral("c"));
    pump(300);
    const QStringList rows = modelRows(completer);
    check(completer->popup()->isVisible(), QStringLiteral("两个字符后弹出候选"));
    check(rows.contains(QStringLiteral("tcp_pcb")), QStringLiteral("候选包含索引符号 tcp_pcb"));

    // 场景 3：当前文件出现过的词会合并进候选（光标前的局部名）
    editor.clear();
    editor.setPlainText(QStringLiteral("int tcp_local_id = 0;\n"));
    typeText(editor, QStringLiteral("tcp_"));
    pump(300);
    const QStringList mergedRows = modelRows(completer);
    check(completer->popup()->isVisible(), QStringLiteral("当前文件词场景弹出候选"));
    check(mergedRows.contains(QStringLiteral("tcp_local_id")),
          QStringLiteral("候选合并了当前文件的局部名 tcp_local_id"));

    // 场景 4：回车接受候选时替换前缀
    editor.clear();
    typeText(editor, QStringLiteral("tcp_"));
    pump(300);
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("tcp_pcb"),
          QStringLiteral("回车接受候选并替换前缀（实际：%1）").arg(editor.toPlainText()));

    // 场景 5：大小写不同的前缀也能匹配并替换为候选原始大小写
    editor.clear();
    typeText(editor, QStringLiteral("TCP_"));
    pump(300);
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("tcp_pcb"),
          QStringLiteral("大写前缀替换为候选原始大小写（实际：%1）").arg(editor.toPlainText()));

    // 场景 6：Ctrl+Space 在只有一个字符时手动触发
    editor.clear();
    typeText(editor, QStringLiteral("t"));
    pump(300);
    check(!completer->popup()->isVisible(), QStringLiteral("手动触发前弹窗保持关闭"));
    sendKey(editor, Qt::Key_Space, QStringLiteral(" "), Qt::ControlModifier);
    pump(100);
    check(completer->popup()->isVisible(), QStringLiteral("Ctrl+Space 单字符手动弹出候选"));

    // 场景 6b：下键切换候选后回车应插入高亮项，而不是首项
    editor.clear();
    typeText(editor, QStringLiteral("g_sys"));
    pump(300);
    sendKey(editor, Qt::Key_Down);
    pump(50);
    check(completer->currentCompletion() == QStringLiteral("g_sys_param"),
          QStringLiteral("下键后当前候选为 g_sys_param（实际：%1）")
              .arg(completer->currentCompletion()));
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("g_sys_param"),
          QStringLiteral("下键选中后回车插入 g_sys_param（实际：%1）").arg(editor.toPlainText()));

    // 场景 6c：弹窗抢到键盘时（X11 真实路径），按键直接落在弹窗上
    editor.clear();
    typeText(editor, QStringLiteral("g_sys"));
    pump(300);
    sendKeyTo(completer->popup(), Qt::Key_Down);
    pump(50);
    check(completer->currentCompletion() == QStringLiteral("g_sys_param"),
          QStringLiteral("按键落在弹窗时下键选中 g_sys_param（实际：%1）")
              .arg(completer->currentCompletion()));
    sendKeyTo(completer->popup(), Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("g_sys_param"),
          QStringLiteral("按键落在弹窗时回车插入 g_sys_param（实际：%1）")
              .arg(editor.toPlainText()));

    // 场景 7：Esc 收起
    sendKey(editor, Qt::Key_Escape);
    pump(100);
    check(!completer->popup()->isVisible(), QStringLiteral("Esc 收起候选弹窗"));

    // 场景 8：输入非标识符字符立即收起
    editor.clear();
    typeText(editor, QStringLiteral("tc"));
    pump(300);
    check(completer->popup()->isVisible(), QStringLiteral("重新输入后弹窗出现"));
    sendKey(editor, Qt::Key_Space, QStringLiteral(" "));
    pump(100);
    check(!completer->popup()->isVisible(), QStringLiteral("输入空格立即收起弹窗"));

    // 场景 9：输入 g_sys_param. 后立即弹出结构体成员，回车插入高亮成员
    editor.clear();
    editor.setPlainText(QStringLiteral("g_sys_param"));
    editor.moveCursor(QTextCursor::End);
    sendKey(editor, Qt::Key_Period, QStringLiteral("."));
    pump(100);
    const QStringList memberRows = modelRows(completer);
    check(completer->popup()->isVisible(), QStringLiteral("点号后立即弹出成员候选"));
    check(memberRows.contains(QStringLiteral("m_SysState")),
          QStringLiteral("成员候选包含 m_SysState"));
    sendKey(editor, Qt::Key_Down);
    pump(50);
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("g_sys_param.m_EnableLog"),
          QStringLiteral("下键回车插入第二个成员（实际：%1）").arg(editor.toPlainText()));

    // 场景 10：成员前缀过滤，Ctrl+Space 也能触发
    editor.clear();
    editor.setPlainText(QStringLiteral("g_sys_param.m_Enable"));
    editor.moveCursor(QTextCursor::End);
    sendKey(editor, Qt::Key_Space, QStringLiteral(" "), Qt::ControlModifier);
    pump(100);
    const QStringList memberPrefixRows = modelRows(completer);
    check(completer->popup()->isVisible(), QStringLiteral("成员前缀场景弹出候选"));
    check(memberPrefixRows.size() == 2, QStringLiteral("m_Enable 前缀只剩 2 个成员（实际：%1）")
                                            .arg(memberPrefixRows.size()));
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("g_sys_param.m_EnableLog"),
          QStringLiteral("成员前缀被替换而非追加（实际：%1）").arg(editor.toPlainText()));

    // 场景 11：箭头访问同样触发成员补全
    editor.clear();
    editor.setPlainText(QStringLiteral("g_sys_param"));
    editor.moveCursor(QTextCursor::End);
    sendKey(editor, Qt::Key_Minus, QStringLiteral("-"));
    sendKey(editor, Qt::Key_Greater, QStringLiteral(">"));
    pump(100);
    check(completer->popup()->isVisible(), QStringLiteral("箭头后弹出成员候选"));
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("g_sys_param->m_SysState"),
          QStringLiteral("箭头后回车插入成员（实际：%1）").arg(editor.toPlainText()));

    // 场景 12：成员赋值后立即给出工程中的常量建议，按权重排序
    editor.clear();
    editor.setPlainText(QStringLiteral("g_sys_param.m_ComMode"));
    editor.moveCursor(QTextCursor::End);
    sendKey(editor, Qt::Key_Equal, QStringLiteral("="));
    pump(100);
    const QStringList valueRows = modelRows(completer);
    check(completer->popup()->isVisible(), QStringLiteral("等号后立即弹出赋值候选"));
    check(valueRows == QStringList({QStringLiteral("PRINT_COMM_USB"),
                                    QStringLiteral("PRINT_COMM_USART")}),
          QStringLiteral("赋值候选顺序正确（实际：%1）").arg(valueRows.join(QLatin1Char(','))));
    sendKey(editor, Qt::Key_Return, QStringLiteral("\r"));
    pump(100);
    check(editor.toPlainText() == QStringLiteral("g_sys_param.m_ComMode=PRINT_COMM_USB"),
          QStringLiteral("回车插入赋值候选（实际：%1）").arg(editor.toPlainText()));

    QTextStream out(stdout);
    out << (gFailures == 0 ? "ALL PASSED\n" : QStringLiteral("FAILURES: %1\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
