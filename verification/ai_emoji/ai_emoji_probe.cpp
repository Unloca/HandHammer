// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 探针：AI 会话窗口的彩色 emoji 字体回归。
//   场景 1：整篇重建后，提问引用块/代码块/正文里的 emoji 都套用彩色字体族，
//           且引用块前景色、代码块底色不被覆盖，同行非 emoji 文本不被误染
//   场景 2：流式快路径（只重排尾部）到达的 emoji 同样套用字体族
//   场景 3：第二轮输出把首轮消息挤成前缀后，首轮的 emoji 字体仍然保留
//   场景 4：输入框（EmojiHighlighter）里输入的 emoji 即时套用，非 emoji 不误染
//   场景 5：对相同区间重复套用是幂等的，且不会清掉已有前景色
//
// 用法：QT_QPA_PLATFORM=offscreen ./ai_emoji_probe

#include "AiPanel.h"
#include "EmojiFont.h"

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QEventLoop>
#include <QPlainTextEdit>
#include <QStandardPaths>
#include <QStringList>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextLayout>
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

static void info(const QString &text)
{
    QTextStream out(stdout);
    out << text << "\n";
    out.flush();
}

static void section(const QString &what)
{
    QTextStream out(stdout);
    out << what << "\n";
    out.flush();
}

// 等过 AiPanel 的渲染合并窗口（60ms），让定时刷新真正发生
static void spin(int ms = 90)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

static QString codePoint(uint cp)
{
    if (cp <= 0xFFFF)
        return QString(QChar(static_cast<char16_t>(cp)));
    const uint v = cp - 0x10000;
    const QChar pair[2] = {QChar(static_cast<char16_t>(0xD800 + (v >> 10))),
                           QChar(static_cast<char16_t>(0xDC00 + (v & 0x3FF)))};
    return QString(pair, 2);
}

// 渲染时某个位置最终生效的格式：块格式 → 片段格式 → 布局格式（后者覆盖前者）。
// 文档级 mergeCharFormat 体现在片段上，QSyntaxHighlighter 的 setFormat 体现在布局上，
// 两类来源都要看，否则会漏判（或假性通过）。
static QTextCharFormat formatAt(const QTextBlock &block, int index)
{
    QTextCharFormat merged = block.charFormat();
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid())
            continue;
        const int start = fragment.position() - block.position();
        if (index < start || index >= start + fragment.length())
            continue;
        merged.merge(fragment.charFormat());
    }
    if (block.layout()) {
        const QList<QTextLayout::FormatRange> ranges = block.layout()->formats();
        for (const QTextLayout::FormatRange &range : ranges) {
            if (index < range.start || index >= range.start + range.length)
                continue;
            merged.merge(range.format);
        }
    }
    return merged;
}

static bool hasFamily(const QTextCharFormat &format, const QString &family)
{
    if (!format.hasProperty(QTextFormat::FontFamilies))
        return false;
    return format.property(QTextFormat::FontFamilies).toStringList().contains(family);
}

static QTextBlock blockContaining(QTextDocument *document, const QString &needle, int nth = 0)
{
    int seen = 0;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (!block.text().contains(needle))
            continue;
        if (seen == nth)
            return block;
        ++seen;
    }
    return QTextBlock();
}

// 面板外面套一层：负责会话文件隔离，并提供输出区/输入框句柄
class PanelHost
{
public:
    explicit PanelHost(const QString &sessionFile)
    {
        m_panel = new AiPanel();
        m_panel->setSessionFile(sessionFile);
        m_panel->resize(900, 700);
        m_panel->show(); // 离屏后端也要 show，否则布局与滚动范围不会更新
        QApplication::processEvents();
        m_output = m_panel->findChild<QTextBrowser *>();
        m_input = m_panel->findChild<QPlainTextEdit *>();
    }
    ~PanelHost() { delete m_panel; }

    AiPanel *panel() const { return m_panel; }
    QTextBrowser *output() const { return m_output; }
    QPlainTextEdit *input() const { return m_input; }

private:
    AiPanel *m_panel = nullptr;
    QTextBrowser *m_output = nullptr;
    QPlainTextEdit *m_input = nullptr;
};

static void streamReply(AiPanel *panel, const QString &reply, int parts)
{
    const int total = reply.size();
    const int step = qMax(1, total / qMax(1, parts));
    for (int pos = 0; pos < total; pos += step) {
        panel->appendChunk(reply.mid(pos, step));
        spin();
    }
    spin();
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QStandardPaths::setTestModeEnabled(true);

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("handhammer-ai-emoji-probe"));
    QCoreApplication::setOrganizationName(QStringLiteral("handhammer-ai-emoji-probe"));

    const QString tmpDir = QDir::tempPath() + QStringLiteral("/ai_emoji_probe-")
                           + QString::number(QCoreApplication::applicationPid());
    QDir(tmpDir).removeRecursively();
    QDir().mkpath(tmpDir);

    const QString family = EmojiFont::colorEmojiFamily();
    info(QStringLiteral("  彩色 emoji 字体族：%1")
             .arg(family.isEmpty() ? QStringLiteral("（未安装，以下断言将 SKIP）") : family));
    if (family.isEmpty()) {
        info(QStringLiteral("  SKIP：未安装彩色 emoji 字体"));
        info(QStringLiteral("\n全部检查通过（渲染断言跳过）"));
        return 0;
    }

    const QString fire = codePoint(0x1F525); // 🔥 Emoji_Presentation=Yes
    const QString checkMark = codePoint(0x2705); // ✅ Emoji_Presentation=Yes（正文字体自带单色字形）

    // ---- 场景 1：整篇重建 ----
    section(QStringLiteral("== 场景 1：整篇渲染的 emoji 套用彩色字体 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s1.json"));
        host.panel()->beginExchange(QStringLiteral("把 ") + fire + QStringLiteral(" 加进输出区"));
        host.panel()->appendChunk(QStringLiteral("已处理 ") + checkMark
                                  + QStringLiteral("\n\n```cpp\nint v = 1; // ") + fire
                                  + QStringLiteral("\n```\n\n尾部说明。\n"));
        spin();

        QTextDocument *document = host.output()->document();

        const QTextBlock quote = blockContaining(document, fire, 0);
        const int quoteIndex = quote.isValid() ? quote.text().indexOf(fire) : -1;
        check(quote.isValid() && quoteIndex >= 0, QStringLiteral("提问引用块被渲染"));
        if (quote.isValid()) {
            const QTextCharFormat fmt = formatAt(quote, quoteIndex);
            check(hasFamily(fmt, family),
                  QStringLiteral("引用块中的 🔥 套用彩色字体族"));
            // 只改字体族、不该动前景色：与同行非 emoji 文本的前景色保持一致
            const QTextCharFormat plain = formatAt(quote, 0);
            check(fmt.foreground() == plain.foreground(),
                  QStringLiteral("引用块前景色未被 emoji 字体覆盖"));
            check(!hasFamily(plain, family), QStringLiteral("同一行的非 emoji 文本不被套用"));
        }

        const QTextBlock code = blockContaining(document, QStringLiteral("int v = 1;"));
        const int codeIndex = code.isValid() ? code.text().indexOf(fire) : -1;
        check(code.isValid() && codeIndex >= 0, QStringLiteral("代码块被渲染"));
        if (code.isValid()) {
            const QTextCharFormat fmt = formatAt(code, codeIndex);
            check(hasFamily(fmt, family), QStringLiteral("代码块中的 🔥 套用彩色字体族"));
            check(fmt.background().color() == QColor(0xf2, 0xf3, 0xf5),
                  QStringLiteral("代码块底色未被 emoji 字体覆盖（实际 %1）")
                      .arg(fmt.background().color().name()));
        }

        const QTextBlock body = blockContaining(document, checkMark);
        const int bodyIndex = body.isValid() ? body.text().indexOf(checkMark) : -1;
        check(body.isValid() && bodyIndex >= 0, QStringLiteral("正文被渲染"));
        if (body.isValid())
            check(hasFamily(formatAt(body, bodyIndex), family),
                  QStringLiteral("正文中的 ✅ 套用彩色字体族"));
    }

    // ---- 场景 2：流式快路径 ----
    section(QStringLiteral("== 场景 2：流式尾部刷新同样套用 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s2.json"));
        host.panel()->beginExchange(QStringLiteral("流式输出"));
        streamReply(host.panel(),
                    QStringLiteral("第一段。\n\n")
                        + QStringLiteral("最后一段带 emoji：") + fire + QStringLiteral("。\n"),
                    8);

        QTextDocument *document = host.output()->document();
        const QTextBlock block = blockContaining(document, fire);
        const int index = block.isValid() ? block.text().indexOf(fire) : -1;
        check(block.isValid() && index >= 0, QStringLiteral("流式输出的 emoji 已落进文档"));
        if (block.isValid())
            check(hasFamily(formatAt(block, index), family),
                  QStringLiteral("流式路径到达的 🔥 套用彩色字体族"));
    }

    // ---- 场景 3：多轮后前缀保留 ----
    section(QStringLiteral("== 场景 3：第二轮输出后首轮 emoji 仍保留 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s3.json"));
        host.panel()->beginExchange(QStringLiteral("首轮 ") + fire);
        host.panel()->appendChunk(QStringLiteral("首轮回答。\n"));
        spin();

        host.panel()->beginExchange(QStringLiteral("第二轮问题"));
        streamReply(host.panel(),
                    QStringLiteral("第二轮回答，带 ") + checkMark + QStringLiteral(" 标记。\n"),
                    6);

        QTextDocument *document = host.output()->document();
        const QTextBlock first = blockContaining(document, fire);
        const int index = first.isValid() ? first.text().indexOf(fire) : -1;
        check(first.isValid() && index >= 0, QStringLiteral("首轮消息仍在前缀里"));
        if (first.isValid()) {
            const QTextCharFormat fmt = formatAt(first, index);
            check(hasFamily(fmt, family), QStringLiteral("首轮的 🔥 仍带彩色字体族"));
            check(fmt.foreground() == formatAt(first, 0).foreground(),
                  QStringLiteral("首轮引用块的前景色仍保留"));
        }
    }

    // ---- 场景 4：输入框 ----
    section(QStringLiteral("== 场景 4：输入框即时套用 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s4.json"));
        host.input()->setPlainText(QStringLiteral("解释 ") + fire + QStringLiteral(" 与 ")
                                   + checkMark + QStringLiteral(" 的区别"));
        QApplication::processEvents();

        const QTextBlock block = host.input()->document()->firstBlock();
        const int fireIndex = block.text().indexOf(fire);
        const int checkIndex = block.text().indexOf(checkMark);
        check(fireIndex >= 0 && checkIndex >= 0, QStringLiteral("输入框文本已就位"));
        if (fireIndex >= 0)
            check(hasFamily(formatAt(block, fireIndex), family),
                  QStringLiteral("输入框里的 🔥 即时套用彩色字体族"));
        if (checkIndex >= 0)
            check(hasFamily(formatAt(block, checkIndex), family),
                  QStringLiteral("输入框里的 ✅ 即时套用彩色字体族"));
        check(!hasFamily(formatAt(block, 0), family),
              QStringLiteral("输入框里的普通文字不被套用"));
    }

    // ---- 场景 5：重复套用幂等 ----
    section(QStringLiteral("== 场景 5：重复套用是幂等的 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s5.json"));
        host.panel()->beginExchange(QStringLiteral("引用块 ") + fire);
        host.panel()->appendChunk(QStringLiteral("带 ") + fire + QStringLiteral(" 的回答。\n"));
        spin();

        QTextDocument *document = host.output()->document();
        const QTextBlock before = blockContaining(document, fire);
        const int index = before.isValid() ? before.text().indexOf(fire) : -1;
        const QTextCharFormat beforeFormat = index >= 0 ? formatAt(before, index) : QTextCharFormat();

        EmojiFont::applyToDocument(document, 0, document->characterCount() - 1);
        QApplication::processEvents();

        const QTextBlock after = blockContaining(document, fire);
        const int afterIndex = after.isValid() ? after.text().indexOf(fire) : -1;
        const QTextCharFormat afterFormat =
            afterIndex >= 0 ? formatAt(after, afterIndex) : QTextCharFormat();
        check(after.isValid() && hasFamily(afterFormat, family),
              QStringLiteral("重复套用后字体族仍在"));
        check(afterFormat.foreground().color() == beforeFormat.foreground().color(),
              QStringLiteral("重复套用不清掉已有前景色"));
    }

    info(gFailures == 0 ? QStringLiteral("\n全部检查通过")
                        : QStringLiteral("\n失败 %1 项").arg(gFailures));
    return gFailures == 0 ? 0 : 1;
}
