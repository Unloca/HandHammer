// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 探针：「AI 请求执行命令」确认对话框。
//   场景 1：命令原样放进只读文本框，不自动折行，程序名与工作目录可见
//   场景 2：没有默认按钮，回车既不执行也不取消
//   场景 3：超长单行命令完整保留，窗口宽度被限制、由水平滚动条兜底
//   场景 4：多行脚本完整保留，高度按行数封顶、由垂直滚动条兜底
//   场景 5：按键守卫——弹窗刚出现时的回车/Esc 被丢弃
//   场景 6：Ctrl+Enter 是唯一的执行方式，Esc 仍是取消
//   场景 7：放行范围勾选项：默认「这一次」，两项互斥，构建类程序不给永久放行
//
// 用法：QT_QPA_PLATFORM=offscreen ./command_dialog_probe
// （未设置该变量时探针自行切到离屏后端，避免手动运行时弹窗干扰桌面）

#include "AiCommandDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStringList>
#include <QTextStream>
#include <QTimer>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

// 收集对话框里所有标签文本，便于确认程序名/工作目录等提示确实展示出来
static QString labelTexts(const QDialog &dialog)
{
    QString all;
    for (const QLabel *label : dialog.findChildren<QLabel *>())
        all += label->text() + QLatin1Char('\n');
    return all;
}

static QPushButton *defaultButtonOf(const QDialog &dialog)
{
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->isDefault())
            return button;
    }
    return nullptr;
}

// 模拟一次按键；返回事件是否被对话框消费（吞掉）
static bool sendKey(QWidget *target, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    QKeyEvent event(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(target, &event);
    QApplication::processEvents();
    return event.isAccepted();
}

// 等过按键守卫窗口（400 ms），让后续按键按"真实用户操作"处理
static void waitKeyGuard()
{
    QEventLoop loop;
    QTimer::singleShot(500, &loop, &QEventLoop::quit);
    loop.exec();
}

static QCheckBox *checkBoxOf(const QDialog &dialog, const char *name)
{
    return dialog.findChild<QCheckBox *>(QLatin1String(name));
}

int main(int argc, char *argv[])
{
    // 必须先于 QApplication 构造：手动运行时也能稳定跑到离屏后端
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QApplication app(argc, argv);

    const QString workDir = QStringLiteral("/tmp/openvela");

    // 场景 1 + 2：短命令
    const QString shortCommand = QStringLiteral("git status --short");
    AiCommandDialog shortDialog(shortCommand, workDir, QStringLiteral("git"));
    shortDialog.show();
    QApplication::processEvents();

    auto *view = shortDialog.findChild<QPlainTextEdit *>();
    check(view != nullptr, QStringLiteral("创建了命令文本框"));
    if (!view) {
        QTextStream out(stdout);
        out << "FAILED: 缺少命令文本框，无法继续\n";
        return 1;
    }
    check(view->toPlainText() == shortCommand,
          QStringLiteral("短命令原样显示（实际：%1）").arg(view->toPlainText()));
    check(view->isReadOnly(), QStringLiteral("命令文本框只读，用户不会误改命令"));
    check(view->lineWrapMode() == QPlainTextEdit::NoWrap,
          QStringLiteral("命令不自动折行，参数边界与原命令行一致"));

    const QString texts = labelTexts(shortDialog);
    check(texts.contains(QStringLiteral("git")), QStringLiteral("展示待执行的程序名"));
    check(texts.contains(workDir), QStringLiteral("展示工作目录"));
    check(texts.contains(QStringLiteral("Ctrl+Enter")),
          QStringLiteral("提示里写明执行键是 Ctrl+Enter"));

    QPushButton *defaultButton = defaultButtonOf(shortDialog);
    check(defaultButton == nullptr,
          QStringLiteral("没有默认按钮，回车不会替用户做任何决定（实际：%1）")
              .arg(defaultButton ? defaultButton->text() : QStringLiteral("无")));
    shortDialog.close();

    // 场景 3：超长单行命令（约 18 KB）
    QString longCommand = QStringLiteral("gcc -o /tmp/out");
    for (int i = 0; i < 300; ++i)
        longCommand += QStringLiteral(" -DkMacro%1=some/very/long/path/to/header.h").arg(i);

    AiCommandDialog longDialog(longCommand, workDir, QStringLiteral("gcc"));
    longDialog.show();
    QApplication::processEvents();

    auto *longView = longDialog.findChild<QPlainTextEdit *>();
    check(longView != nullptr, QStringLiteral("超长命令对话框创建了命令文本框"));
    if (longView) {
        check(longView->toPlainText() == longCommand,
              QStringLiteral("超长命令完整保留，未被截断（长度 %1）")
                  .arg(longView->toPlainText().size()));
        check(longView->horizontalScrollBar()->maximum() > 0,
              QStringLiteral("超长命令出现水平滚动条，可滚动查看全行"));
    }
    // 文本框宽度封顶 960+滚动条，加左右外边距后对话框约 1000 px；放宽到 1100 留出主题差异余量
    check(longDialog.width() <= 1100,
          QStringLiteral("超长命令不会把窗口撑出屏幕（宽度 %1）").arg(longDialog.width()));
    longDialog.close();

    // 场景 4：多行脚本（40 行）
    QStringList scriptLines;
    for (int i = 0; i < 40; ++i)
        scriptLines << QStringLiteral("  echo \"step %1: 构建第 %1 个目标\"").arg(i);
    const QString blockCommand = scriptLines.join(QLatin1Char('\n'));

    AiCommandDialog blockDialog(blockCommand, workDir, QStringLiteral("make"));
    blockDialog.show();
    QApplication::processEvents();

    auto *blockView = blockDialog.findChild<QPlainTextEdit *>();
    check(blockView != nullptr, QStringLiteral("多行命令对话框创建了命令文本框"));
    if (blockView) {
        check(blockView->toPlainText() == blockCommand,
              QStringLiteral("多行脚本完整保留（%1 行）")
                  .arg(blockView->toPlainText().count(QLatin1Char('\n')) + 1));
        check(blockView->verticalScrollBar()->maximum() > 0,
              QStringLiteral("多行脚本出现垂直滚动条，可滚动查看全部行"));
    }
    check(blockDialog.height() <= 900,
          QStringLiteral("多行脚本的高度按行数封顶（高度 %1）").arg(blockDialog.height()));
    blockDialog.close();

    // 场景 5：按键守卫——弹窗刚出现时的回车/Esc 一律丢弃
    {
        AiCommandDialog dialog(QStringLiteral("git status"), workDir, QStringLiteral("git"));
        dialog.show();
        QApplication::processEvents();

        auto *editor = dialog.findChild<QPlainTextEdit *>();
        sendKey(editor, Qt::Key_Return);
        check(dialog.isVisible(), QStringLiteral("守卫窗口内：回车不会关闭对话框"));
        sendKey(&dialog, Qt::Key_Escape);
        check(dialog.isVisible(), QStringLiteral("守卫窗口内：Esc 也不会取消（避免误触否决方案）"));

        // 守卫过后：回车仍然什么都不做，Esc 正常取消
        waitKeyGuard();
        sendKey(editor, Qt::Key_Return);
        check(dialog.isVisible(), QStringLiteral("守卫过后：回车仍不执行也不取消"));
        check(dialog.result() != QDialog::Accepted,
              QStringLiteral("守卫过后：回车没有产生「已执行」的结果"));
        sendKey(editor, Qt::Key_Escape);
        check(!dialog.isVisible(), QStringLiteral("守卫过后：Esc 正常取消"));
        check(dialog.result() == QDialog::Rejected, QStringLiteral("Esc 的结果是「未执行」"));
    }

    // 场景 6：Ctrl+Enter 是唯一的执行方式
    {
        AiCommandDialog dialog(QStringLiteral("git status"), workDir, QStringLiteral("git"));
        dialog.show();
        QApplication::processEvents();
        waitKeyGuard();

        auto *editor = dialog.findChild<QPlainTextEdit *>();
        sendKey(editor, Qt::Key_Return, Qt::ControlModifier);
        check(!dialog.isVisible(), QStringLiteral("Ctrl+Enter 执行命令并关闭对话框"));
        check(dialog.result() == QDialog::Accepted,
              QStringLiteral("Ctrl+Enter 的结果是「已接受」（实际：%1）").arg(dialog.result()));
    }

    // 场景 7：放行范围勾选项
    {
        AiCommandDialog dialog(QStringLiteral("git status"), workDir, QStringLiteral("git"));
        dialog.show();
        QApplication::processEvents();

        QCheckBox *session = checkBoxOf(dialog, "sessionAllowCheck");
        QCheckBox *persist = checkBoxOf(dialog, "persistAllowCheck");
        check(session != nullptr && persist != nullptr,
              QStringLiteral("对话框提供「本次运行放行」与「永久放行」两个选项"));
        if (session && persist) {
            check(!session->isChecked() && !persist->isChecked(),
                  QStringLiteral("两个选项默认都不勾选（授权必须是显式动作）"));
            check(dialog.allowScope() == CommandAllowScope::Once,
                  QStringLiteral("默认放行范围是「仅这一次」"));

            session->setChecked(true);
            check(dialog.allowScope() == CommandAllowScope::Session,
                  QStringLiteral("勾选后放行范围为「本次运行」"));

            persist->setChecked(true);
            check(!session->isChecked(),
                  QStringLiteral("两个范围互斥：勾选永久后本次运行自动取消"));
            check(dialog.allowScope() == CommandAllowScope::Persistent,
                  QStringLiteral("勾选永久后放行范围为「永久」"));
        }
        dialog.close();
    }

    // 构建类程序（会执行工程内脚本）不提供永久放行
    {
        AiCommandDialog dialog(QStringLiteral("make -j4"), workDir, QStringLiteral("make"));
        dialog.show();
        QApplication::processEvents();

        QCheckBox *session = checkBoxOf(dialog, "sessionAllowCheck");
        QCheckBox *persist = checkBoxOf(dialog, "persistAllowCheck");
        check(session != nullptr && session->isEnabled(),
              QStringLiteral("构建类程序仍可本次运行内放行"));
        check(persist != nullptr && !persist->isEnabled(),
              QStringLiteral("构建类程序不提供永久放行（仓库内容变化后语义会变）"));
        if (persist)
            persist->setChecked(true); // 程序化勾选也不应生效
        check(dialog.allowScope() != CommandAllowScope::Persistent,
              QStringLiteral("被禁用的永久放行不会产生永久条目"));
        dialog.close();
    }

    QTextStream out(stdout);
    out << (gFailures == 0 ? "ALL PASSED\n" : QStringLiteral("FAILURES: %1\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
