// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 离屏 GUI 探针：AI 面板流式渲染（增量替换尾部）回归。
//   场景 1：逐片流入（走增量替换）与一次性流入（走整篇重建）得到相同文档
//   场景 2：多轮对话中逐片流入时，前缀文档的每个块都不变（尾部不能吃掉上一条）
//   场景 3：两阶段渲染（前缀 setHtml + 尾部插入）与单次 setHtml 结果一致
//   场景 4：代码块之后的普通段落不继承等宽字体/底色
//   场景 5：回退草稿（discardTrailing）后仍与整篇重建一致
//   场景 6：清空 / 新建会话后回到整篇重建，旧内容不残留
//   场景 7：用户上翻阅读时，尾部增长不会把视图拽回底部
//   场景 8：参考耗时（尾部刷新 vs 整篇 setHtml）
//   场景 9：提问下方的检查点回滚入口（贴右浅底色气泡 + 锚点）与回滚后对话截断
//   场景 10：超长提问按视口三分之二宽封顶、贴住右边缘、提示后留白、视口缩放重排
//
// 用法：QT_QPA_PLATFORM=offscreen ./ai_panel_stream_probe
// （未设置该变量时探针自行切到离屏后端，避免手动运行时弹窗干扰桌面）

#include "AiPanel.h"
#include "MarkdownRenderer.h"

#include <functional>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QBrush>
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFont>
#include <QFontMetrics>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRectF>
#include <QScopedPointer>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardPaths>
#include <QStringList>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextOption>
#include <QTextStream>
#include <QTextTable>
#include <QTimer>
#include <QVector>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

static void info(const QString &what)
{
    QTextStream out(stdout);
    out << QStringLiteral("  INFO ") << what << "\n";
    out.flush();
}

static void section(const QString &what)
{
    QTextStream out(stdout);
    out << what << "\n";
    out.flush();
}

// 等过渲染合并窗口（AiPanel 里是 60ms），让定时刷新真正发生
static void spin(int ms = 90)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

// 把一段回答切成若干片，切点故意落在代码围栏/列表中间，模拟 SSE 任意边界
static QStringList slice(const QString &text, int parts)
{
    QStringList result;
    const int total = text.size();
    if (total == 0)
        return result;
    const int step = qMax(1, total / qMax(1, parts));
    for (int pos = 0; pos < total; pos += step)
        result << text.mid(pos, step);
    return result;
}

// 文档快照：块数 + 纯文本 + 每块首段的样式（用来抓「格式泄漏」这类看不见的差异）
struct DocSnapshot
{
    int blocks = 0;
    QString text;
    QStringList styles;
};

static QString firstFragmentStyle(const QTextBlock &block)
{
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid() || fragment.text().trimmed().isEmpty())
            continue;
        const QTextCharFormat format = fragment.charFormat();
        const QBrush background = format.background();
        return QStringLiteral("%1/w%2/%3/bg:%4/pt%5")
            .arg(format.font().family())
            .arg(static_cast<int>(format.font().weight()))
            .arg(format.font().styleHint() == QFont::Monospace ? QStringLiteral("mono")
                                                               : QStringLiteral("-"))
            .arg(background.style() == Qt::NoBrush ? QStringLiteral("none")
                                                   : background.color().name())
            .arg(format.fontPointSize(), 0, 'f', 1);
    }
    return QStringLiteral("-");
}

// QTextDocument 在 setHtml 后，若文档以引用块结尾，会在末块补一个空格；
// 这是排版产物而非内容差异，比较前统一去掉行尾空白（保留行首缩进）。
static QString rightTrimmed(const QString &line)
{
    int end = line.size();
    while (end > 0
           && (line.at(end - 1) == QLatin1Char(' ') || line.at(end - 1) == QLatin1Char('\t')))
        --end;
    return line.left(end);
}

static DocSnapshot snapshot(QTextBrowser *browser)
{
    QTextDocument *document = browser->document();
    DocSnapshot result;
    result.blocks = document->blockCount();
    QStringList lines = document->toPlainText().split(QLatin1Char('\n'));
    for (QString &line : lines)
        line = rightTrimmed(line);
    result.text = lines.join(QLatin1Char('\n'));
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next())
        result.styles << firstFragmentStyle(block);
    return result;
}

// 前 blocks 个块的文本：用来确认流式期间前缀文档一个字符都没动
static QStringList blockTexts(QTextBrowser *browser, int blocks)
{
    QStringList result;
    QTextDocument *document = browser->document();
    int index = 0;
    for (QTextBlock block = document->begin(); block.isValid() && index < blocks;
         block = block.next(), ++index)
        result << rightTrimmed(block.text());
    return result;
}

static QString lastNonEmptyStyle(QTextBrowser *browser)
{
    const DocSnapshot shot = snapshot(browser);
    for (int i = shot.styles.size() - 1; i >= 0; --i) {
        if (!shot.styles.at(i).isEmpty() && shot.styles.at(i) != QLatin1String("-"))
            return shot.styles.at(i);
    }
    return QString();
}

// 文档里是否存在指定 href 的锚点（回滚入口用锚点而非按钮）
static bool hasAnchor(QTextBrowser *browser, const QString &href)
{
    QTextDocument *document = browser->document();
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().anchorHref() == href)
                return true;
        }
    }
    return false;
}

// 包含指定文字的背景色：先看字符格式，再看单元格格式。
// 单层表格的 bgcolor 落在单元格上，不再写进每个文字的字符格式。
static QColor backgroundFor(QTextBrowser *browser, const QString &needle)
{
    QTextDocument *document = browser->document();
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && fragment.text().contains(needle)) {
                const QColor color = fragment.charFormat().background().color();
                if (color.isValid())
                    return color;
            }
        }
    }

    std::function<QColor(QTextFrame *)> walk = [&](QTextFrame *frame) -> QColor {
        for (QTextFrame *child : frame->childFrames()) {
            if (auto *table = qobject_cast<QTextTable *>(child)) {
                for (int row = 0; row < table->rows(); ++row) {
                    for (int column = 0; column < table->columns(); ++column) {
                        const QTextTableCell cell = table->cellAt(row, column);
                        QTextCursor cursor(cell.firstCursorPosition());
                        cursor.setPosition(cell.lastCursorPosition().position(),
                                           QTextCursor::KeepAnchor);
                        if (cursor.selectedText().contains(needle))
                            return cell.format().background().color();
                    }
                }
            }
            const QColor nested = walk(child);
            if (nested.isValid())
                return nested;
        }
        return QColor();
    };
    return walk(document->rootFrame());
}

// 包含指定文字的块的对齐方式：提问块内文字左对齐（整块再靠右）
static Qt::Alignment alignmentFor(QTextBrowser *browser, const QString &needle)
{
    QTextDocument *document = browser->document();
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (block.text().contains(needle))
            return block.blockFormat().alignment();
    }
    return Qt::Alignment();
}

// 包含指定文字的块在文档里的位置：确认提问块收缩到内容宽度并整体靠右
static QRectF blockRectFor(QTextBrowser *browser, const QString &needle)
{
    QTextDocument *document = browser->document();
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (block.text().contains(needle))
            return document->documentLayout()->blockBoundingRect(block);
    }
    return QRectF();
}

// 提问底色块的 cellpadding：外层全宽表格的 padding 为 0，实际留白在内层内容表格上，
// 因此递归取第一个非零值。
static int tableCellPadding(QTextBrowser *browser)
{
    const QTextDocument *document = browser->document();
    std::function<int(QTextFrame *)> walk = [&](QTextFrame *frame) -> int {
        for (QTextFrame *child : frame->childFrames()) {
            if (auto *table = qobject_cast<QTextTable *>(child)) {
                const int padding = qRound(table->format().cellPadding());
                if (padding > 0)
                    return padding;
            }
            const int nested = walk(child);
            if (nested > 0)
                return nested;
        }
        return -1;
    };
    return walk(document->rootFrame());
}

// 提问气泡的表格宽度：透明留白表格的 padding 为 0，取首个非零 padding 的表格
static int bubbleTableWidth(QTextBrowser *browser)
{
    const QTextDocument *document = browser->document();
    std::function<int(QTextFrame *)> walk = [&](QTextFrame *frame) -> int {
        for (QTextFrame *child : frame->childFrames()) {
            if (auto *table = qobject_cast<QTextTable *>(child)) {
                if (table->format().cellPadding() > 0)
                    return qRound(table->format().width().rawValue());
            }
            const int nested = walk(child);
            if (nested > 0)
                return nested;
        }
        return -1;
    };
    return walk(document->rootFrame());
}

static void checkSameDocument(const DocSnapshot &got, const DocSnapshot &want, const QString &what)
{
    if (got.blocks == want.blocks && got.text == want.text && got.styles == want.styles) {
        check(true, what + QStringLiteral("（%1 块）").arg(got.blocks));
        return;
    }

    check(false, what);
    QTextStream out(stdout);
    out << "       块数：实际 " << got.blocks << " / 期望 " << want.blocks << "\n";
    const QStringList gotLines = got.text.split(QLatin1Char('\n'));
    const QStringList wantLines = want.text.split(QLatin1Char('\n'));
    int line = 0;
    while (line < gotLines.size() && line < wantLines.size()
           && gotLines.at(line) == wantLines.at(line))
        ++line;
    if (line < gotLines.size() || line < wantLines.size()) {
        out << "       首个不同的行（第 " << line + 1 << " 行）：\n"
            << "         实际：" << (line < gotLines.size() ? gotLines.at(line)
                                                            : QStringLiteral("<缺行>"))
            << "\n"
            << "         期望：" << (line < wantLines.size() ? wantLines.at(line)
                                                            : QStringLiteral("<缺行>"))
            << "\n";
    }
    for (int i = 0; i < qMin(got.styles.size(), want.styles.size()); ++i) {
        if (got.styles.at(i) != want.styles.at(i)) {
            out << "       首个样式不同的块（第 " << i + 1 << " 块）：\n"
                << "         实际：" << got.styles.at(i) << "\n"
                << "         期望：" << want.styles.at(i) << "\n";
            break;
        }
    }
    out.flush();
}

// 参考实现：按界面约定把消息列表拼成 Markdown（用户提问 → 贴右的固定宽度浅底色表格，
// 前面留一行透明表格；其余原文 + 空行）。这里刻意重复一遍规则：
// 它既是渲染规格，也是探针的独立依据。
static int bubbleWidthOf(const QString &text, const QFontMetrics &metrics, int padding,
                         int viewportWidth)
{
    int maxLine = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines)
        maxLine = qMax(maxLine, metrics.horizontalAdvance(line));
    int width = maxLine + 2 * padding + 2;
    if (viewportWidth > 0)
        width = qMin(width, qMax(2 * padding + 2, viewportWidth * 2 / 3));
    return qMax(1, width);
}

static QString markdownOf(const QVector<QPair<QString, QString>> &messages,
                          const QFontMetrics &metrics, int viewportWidth)
{
    const int questionPadding = qMax(0, metrics.height() / 2);
    QString markdown;
    for (const QPair<QString, QString> &message : messages) {
        if (message.first == QLatin1String("user")) {
            QString text = QString(message.second).toHtmlEscaped();
            text.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
            markdown += QStringLiteral(
                "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\" "
                "style=\"border:none;\"><tr><td></td></tr></table>\n\n");
            markdown += QStringLiteral(
                            "<table align=\"right\" width=\"%1\" cellspacing=\"0\" "
                            "cellpadding=\"%2\" bgcolor=\"#f6f8fa\" style=\"border:none;\"><tr>"
                            "<td bgcolor=\"#f6f8fa\" align=\"left\" style=\"border:none;\">%3</td>"
                            "</tr></table>\n\n")
                            .arg(bubbleWidthOf(message.second, metrics, questionPadding,
                                               viewportWidth))
                            .arg(questionPadding)
                            .arg(text);
        } else {
            markdown += message.second;
            if (!markdown.endsWith(QLatin1Char('\n')))
                markdown += QLatin1Char('\n');
            markdown += QLatin1Char('\n');
        }
    }
    return markdown;
}

// 与面板同样设置的独立浏览器：整篇一次 setHtml，作为「老实现」的参照
static QTextBrowser *referenceBrowser()
{
    auto *browser = new QTextBrowser();
    browser->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    browser->setLineWrapMode(QTextBrowser::WidgetWidth);
    QTextOption option = browser->document()->defaultTextOption();
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    browser->document()->setDefaultTextOption(option);
    browser->document()->setDefaultStyleSheet(MarkdownRenderer::styleSheet());
    return browser;
}

static DocSnapshot renderOnce(const QVector<QPair<QString, QString>> &messages,
                              int viewportWidth)
{
    QScopedPointer<QTextBrowser> browser(referenceBrowser());
    // 视口宽度参与气泡宽度计算，先摆到与外层面板一致再渲染
    browser->resize(viewportWidth, 700);
    browser->show();
    QApplication::processEvents();
    const QFontMetrics metrics(browser->font());
    browser->setHtml(
        MarkdownRenderer::toHtml(markdownOf(messages, metrics, browser->viewport()->width())));
    return snapshot(browser.data());
}

// 面板外面套一层：负责会话文件隔离，并提供输出区句柄
class PanelHost
{
public:
    explicit PanelHost(const QString &sessionFile)
    {
        m_panel = new AiPanel();
        m_panel->setSessionFile(sessionFile);
        m_panel->resize(900, 700);
        m_panel->show(); // 离屏后端也要 show，否则滚动条范围不会更新
        QApplication::processEvents();
        m_output = m_panel->findChild<QTextBrowser *>();
    }
    ~PanelHost() { delete m_panel; }

    AiPanel *panel() const { return m_panel; }
    QTextBrowser *output() const { return m_output; }

private:
    AiPanel *m_panel = nullptr;
    QTextBrowser *m_output = nullptr;
};

// 逐片流入：每片都等过合并窗口，因此每次刷新都走「只替换尾部」的快路径
static void streamReply(AiPanel *panel, const QString &reply, int parts)
{
    const QStringList chunks = slice(reply, parts);
    for (const QString &chunk : chunks) {
        panel->appendChunk(chunk);
        spin();
    }
    spin();
}

// 一次性流入：中途不让事件循环跑，最终只做一次整篇重建
static void burstReply(AiPanel *panel, const QString &reply)
{
    panel->appendChunk(reply);
    spin();
}

int main(int argc, char *argv[])
{
    // 必须先于 QApplication 构造：手动运行时也能稳定跑到离屏后端
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    // 绝不碰用户真实的会话文件与设置
    QStandardPaths::setTestModeEnabled(true);

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("handhammer-probe"));
    QCoreApplication::setOrganizationName(QStringLiteral("handhammer-probe"));

    const QString tmpDir = QDir::tempPath() + QStringLiteral("/ai_panel_stream_probe-")
                           + QString::number(QCoreApplication::applicationPid());
    QDir(tmpDir).removeRecursively();
    QDir().mkpath(tmpDir);

    // ---- 场景 1：逐片流入 vs 一次性流入 ----
    section(QStringLiteral("== 场景 1：逐片流入与一次性流入的文档一致 =="));
    const QString prompt1 = QStringLiteral("把输出区的刷新改成增量更新");
    const QString reply1 = QStringLiteral(
        "## 修改要点\n\n"
        "1. 只替换最后一条消息对应的文档尾部\n"
        "2. 前缀（已定稿的历史）一个字符都不动\n"
        "3. 滚动位置保持不动\n\n"
        "```cpp\n"
        "void updateTail() {\n"
        "    // 只替换最后一条消息\n"
        "}\n"
        "```\n\n"
        "最后再补一句普通文本，确认代码块之后的段落恢复常规字体。\n");

    {
        PanelHost streamed(tmpDir + QStringLiteral("/s1-stream.json"));
        streamed.panel()->beginExchange(prompt1);
        streamReply(streamed.panel(), reply1, 9);
        const DocSnapshot got = snapshot(streamed.output());

        PanelHost burst(tmpDir + QStringLiteral("/s1-burst.json"));
        burst.panel()->beginExchange(prompt1);
        burstReply(burst.panel(), reply1);
        const DocSnapshot want = snapshot(burst.output());

        checkSameDocument(got, want, QStringLiteral("逐片流入与一次性流入一致"));
        check(got.text.contains(QStringLiteral("最后再补一句普通文本")),
              QStringLiteral("回答尾部内容完整"));
    }

    // ---- 场景 2：多轮对话中，第二轮流式输出不能改动第一轮前缀 ----
    section(QStringLiteral("== 场景 2：第二轮增量输出不改动第一轮 =="));
    const QString prompt2 = QStringLiteral("再补充一下回退逻辑");
    const QString reply2 = QStringLiteral(
        "回退时分两步：\n\n"
        "- 先丢弃未落盘的草稿\n"
        "- 再让文档整体重渲染\n\n"
        "```cpp\n"
        "void rollback() { discardTrailing(n); }\n"
        "```\n\n"
        "这样前缀历史不会被误删。\n");

    {
        PanelHost streamed(tmpDir + QStringLiteral("/s2-stream.json"));
        streamed.panel()->beginExchange(prompt1);
        burstReply(streamed.panel(), reply1);
        const int prefixBlocks = snapshot(streamed.output()).blocks;
        const QStringList before = blockTexts(streamed.output(), prefixBlocks);

        streamed.panel()->beginExchange(prompt2);
        streamReply(streamed.panel(), reply2, 7);

        const QStringList after = blockTexts(streamed.output(), prefixBlocks);
        check(after == before, QStringLiteral("第一轮前缀块文本未变"));

        PanelHost burst(tmpDir + QStringLiteral("/s2-burst.json"));
        burst.panel()->beginExchange(prompt1);
        burstReply(burst.panel(), reply1);
        burst.panel()->beginExchange(prompt2);
        burstReply(burst.panel(), reply2);
        checkSameDocument(snapshot(streamed.output()), snapshot(burst.output()),
                          QStringLiteral("两轮流式与整篇重建一致"));
    }

    // ---- 场景 3：前缀一次 setHtml + 尾部增量插入，等同单次 setHtml ----
    section(QStringLiteral("== 场景 3：前缀定稿 + 尾部插入与单次 setHtml 一致 =="));
    {
        PanelHost phased(tmpDir + QStringLiteral("/s3-phased.json"));
        phased.panel()->beginExchange(prompt1);
        burstReply(phased.panel(), reply1);
        phased.panel()->beginExchange(prompt2);
        streamReply(phased.panel(), reply2, 5);

        QVector<QPair<QString, QString>> messages;
        messages << qMakePair(QStringLiteral("user"), prompt1)
                 << qMakePair(QStringLiteral("assistant"), reply1)
                 << qMakePair(QStringLiteral("user"), prompt2)
                 << qMakePair(QStringLiteral("assistant"), reply2);
        checkSameDocument(snapshot(phased.output()),
                          renderOnce(messages, phased.output()->viewport()->width()),
                          QStringLiteral("前缀 setHtml + 尾部插入与独立重建一致"));
    }

    // ---- 场景 4：代码块之后的普通段落不能继承等宽字体/底色 ----
    section(QStringLiteral("== 场景 4：代码块后的普通段落样式正常 =="));
    const QString reply4 = QStringLiteral(
        "```cpp\n"
        "int answer = 42;\n"
        "```\n\n"
        "这是代码块之后的普通段落，应使用正文字体。\n");
    {
        PanelHost host(tmpDir + QStringLiteral("/s4.json"));
        host.panel()->beginExchange(QStringLiteral("代码块样式"));
        burstReply(host.panel(), reply4);

        const DocSnapshot shot = snapshot(host.output());
        int blockIndex = -1;
        int index = 0;
        for (QTextBlock block = host.output()->document()->begin(); block.isValid();
             block = block.next(), ++index) {
            if (block.text().contains(QStringLiteral("普通段落"))) {
                blockIndex = index;
                break;
            }
        }
        check(blockIndex >= 0, QStringLiteral("定位到代码块后的普通段落"));
        const QString style = shot.styles.value(qMax(0, blockIndex));
        check(!style.contains(QStringLiteral("mono"))
                  && style.contains(QStringLiteral("bg:none")),
              QStringLiteral("普通段落未继承等宽/底色（%1）").arg(style));
    }

    // ---- 场景 5：回退草稿后，与把保留内容直接重建的结果一致 ----
    section(QStringLiteral("== 场景 5：回退草稿后与整篇重建一致 =="));
    const QString prompt5 = QStringLiteral("先草稿再回退");
    const QString kept5 = QStringLiteral(
        "先给一个会回退的草稿：\n\n"
        "保留的结尾。\n");
    const QString dropped5 = QStringLiteral(
        "这一段稍后会被丢弃。\n\n");
    const QString draft5 = kept5 + dropped5;
    {
        PanelHost rolled(tmpDir + QStringLiteral("/s5.json"));
        rolled.panel()->beginExchange(prompt5);
        rolled.panel()->appendChunk(draft5);
        spin();
        rolled.panel()->discardTrailing(dropped5.size());
        spin();

        QVector<QPair<QString, QString>> messages;
        messages << qMakePair(QStringLiteral("user"), prompt5)
                 << qMakePair(QStringLiteral("assistant"), kept5);
        checkSameDocument(snapshot(rolled.output()),
                          renderOnce(messages, rolled.output()->viewport()->width()),
                          QStringLiteral("回退后与保留内容的重建一致"));
    }

    // ---- 场景 6：清空 / 新建会话后旧内容不残留 ----
    section(QStringLiteral("== 场景 6：清空与新建会话后无残留 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s6-a.json"));
        host.panel()->beginExchange(QStringLiteral("旧问题"));
        burstReply(host.panel(), QStringLiteral("旧回答的独特标记 OLD-MARK"));
        host.panel()->clearOutput();
        spin();
        check(snapshot(host.output()).text.trimmed().isEmpty(),
              QStringLiteral("clearOutput 后文档为空"));

        host.panel()->beginExchange(QStringLiteral("新问题"));
        burstReply(host.panel(), QStringLiteral("新回答"));
        check(!snapshot(host.output()).text.contains(QStringLiteral("OLD-MARK")),
              QStringLiteral("清空后重新对话不残留旧内容"));

        host.panel()->setSessionFile(tmpDir + QStringLiteral("/s6-b.json"));
        spin();
        check(snapshot(host.output()).text.trimmed().isEmpty(),
              QStringLiteral("切换到新会话后文档为空"));
    }

    // ---- 场景 7：用户上翻阅读时，尾部增长不能把视图拽回底部 ----
    section(QStringLiteral("== 场景 7：上翻后尾部增长保持滚动位置 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s7.json"));
        host.panel()->beginExchange(QStringLiteral("长回答"));
        QString longReply;
        for (int i = 0; i < 80; ++i)
            longReply += QStringLiteral("第 %1 段：用于撑出滚动条的内容。\n\n").arg(i);
        burstReply(host.panel(), longReply);

        QScrollBar *bar = host.output()->verticalScrollBar();
        spin();
        check(bar->maximum() > 0, QStringLiteral("长回答已撑出滚动条"));

        bar->setValue(0);
        spin(30);
        host.panel()->appendChunk(QStringLiteral("追加一段，不应把视图拽到底部。\n\n"));
        spin();
        check(bar->value() <= 3,
              QStringLiteral("上翻后滚动位置保持（value=%1）").arg(bar->value()));
    }

    // ---- 场景 8：尾部刷新 vs 整篇 setHtml 的耗时参考 ----
    section(QStringLiteral("== 场景 8：耗时参考 =="));
    {
        QString longReply;
        for (int i = 0; i < 120; ++i)
            longReply += QStringLiteral("- 第 %1 条：一段用于计时的回答内容。\n").arg(i);

        PanelHost streamed(tmpDir + QStringLiteral("/s8-stream.json"));
        streamed.panel()->beginExchange(QStringLiteral("Elapsed"));
        QElapsedTimer timer;
        timer.start();
        streamReply(streamed.panel(), longReply, 40);
        const qint64 streamMs = timer.elapsed();

        PanelHost burst(tmpDir + QStringLiteral("/s8-burst.json"));
        burst.panel()->beginExchange(QStringLiteral("Elapsed"));
        timer.restart();
        burstReply(burst.panel(), longReply);
        const qint64 burstMs = timer.elapsed();

        info(QStringLiteral("逐片（40 片）%1 ms；一次性 %2 ms").arg(streamMs).arg(burstMs));
        check(streamMs >= 0 && burstMs >= 0, QStringLiteral("耗时采样成功"));
    }

    // ---- 场景 9：提问下方的检查点回滚入口与回滚后对话截断 ----
    section(QStringLiteral("== 场景 9：检查点回滚入口与对话截断 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s9.json"));
        const QString checkpoint1 = QStringLiteral("20261130-120000-123-abcd");
        host.panel()->beginExchange(prompt1);
        host.panel()->setLastUserCheckpoint(checkpoint1);
        burstReply(host.panel(), reply1);
        spin();

        check(hasAnchor(host.output(),
                        QStringLiteral("checkpoint:restore/") + checkpoint1),
              QStringLiteral("提问下方渲染回滚锚点"));
        check(host.output()->document()->toPlainText().contains(QStringLiteral("Roll back to before this request")),
              QStringLiteral("回滚入口文案可见"));
        check(!host.output()->document()->toPlainText().contains(QStringLiteral("你：")),
              QStringLiteral("提问不再带「你：」前缀"));
        check(backgroundFor(host.output(), prompt1) == QColor(0xf6, 0xf8, 0xfa),
              QStringLiteral("提问有浅底色块"));
        const QRectF promptRect = blockRectFor(host.output(), prompt1);
        check(bool(alignmentFor(host.output(), prompt1) & Qt::AlignLeft)
                  && promptRect.x() > 40.0
                  && promptRect.width() < host.output()->viewport()->width() - 40,
              QStringLiteral("提问块整体靠右、块内文字左对齐"));
        check(tableCellPadding(host.output())
                  == qMax(0, host.output()->fontMetrics().height() / 2),
              QStringLiteral("底色块按半字高加高（cellpadding=%1）")
                  .arg(tableCellPadding(host.output())));
        const int promptPadding = qMax(0, host.output()->fontMetrics().height() / 2);
        check(qAbs(promptRect.right() + promptPadding - host.output()->viewport()->width()) <= 2,
              QStringLiteral("提问气泡贴住视口右边缘（文字右缘 %1 + padding %2 / 视口 %3）")
                  .arg(promptRect.right())
                  .arg(promptPadding)
                  .arg(host.output()->viewport()->width()));

        // 多行提问：整块贴在右侧，但块内各行左边缘一致（不能逐行独立右对齐）
        PanelHost multiline(tmpDir + QStringLiteral("/s9-multiline.json"));
        const QString firstLine = QStringLiteral("第一行");
        multiline.panel()->beginExchange(firstLine + QLatin1Char('\n')
                                         + QStringLiteral("第二行是长很多的提问内容"));
        burstReply(multiline.panel(), reply1);
        spin();
        const QRectF multiRect = blockRectFor(multiline.output(), firstLine);
        check(bool(alignmentFor(multiline.output(), firstLine) & Qt::AlignLeft)
                  && multiRect.x() > 40.0
                  && multiRect.width() < multiline.output()->viewport()->width() - 40,
              QStringLiteral("多行提问整块靠右且行左边缘对齐"));

        // 第二轮：新的检查点挂到第二条提问上；回滚第一轮时其后内容应全部截断
        host.panel()->beginExchange(prompt2);
        host.panel()->setLastUserCheckpoint(QStringLiteral("20261130-121500-456-ef01"));
        burstReply(host.panel(), reply2);
        spin();
        check(host.output()->document()->toPlainText().contains(
                  QStringLiteral("这样前缀历史不会被误删")),
              QStringLiteral("第二轮回答已显示"));

        check(host.panel()->truncateConversationToCheckpoint(checkpoint1),
              QStringLiteral("按检查点截断对话成功"));
        spin();
        const QString text = host.output()->document()->toPlainText();
        check(text.contains(prompt1), QStringLiteral("保留检查点对应的提问"));
        check(!text.contains(prompt2), QStringLiteral("删除其后的第二轮提问"));
        check(!text.contains(QStringLiteral("最后再补一句普通文本")),
              QStringLiteral("删除第一轮的回答"));
        check(hasAnchor(host.output(), QStringLiteral("checkpoint:restore/") + checkpoint1),
              QStringLiteral("截断后该提问的回滚锚点仍在"));
    }

    // ---- 场景 10：气泡三分之二宽封顶、贴右边、提示后留白、视口缩放重排 ----
    section(QStringLiteral("== 场景 10：气泡宽度封顶与视口缩放 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s10.json"));
        host.panel()->appendNotice(QStringLiteral("请求已完成"));
        QString longPrompt;
        for (int i = 0; i < 40; ++i)
            longPrompt += QStringLiteral("很长的提问内容");
        host.panel()->beginExchange(longPrompt);
        burstReply(host.panel(), reply1);
        spin();

        const int viewport = host.output()->viewport()->width();
        const int padding = qMax(0, host.output()->fontMetrics().height() / 2);
        const int bubbleWidth = bubbleTableWidth(host.output());
        check(qAbs(bubbleWidth - viewport * 2 / 3) <= 1,
              QStringLiteral("超长提问按视口三分之二宽封顶（气泡 %1 / 视口 %2）")
                  .arg(bubbleWidth)
                  .arg(viewport));

        const QRectF bubbleText = blockRectFor(host.output(), longPrompt.left(20));
        check(bubbleText.isValid()
                  && qAbs(bubbleText.right() + padding - viewport) <= 2,
              QStringLiteral("气泡右边缘贴住视口（文字右缘 %1 + padding %2 ≈ %3）")
                  .arg(bubbleText.right())
                  .arg(padding)
                  .arg(viewport));

        const QRectF noticeRect = blockRectFor(host.output(), QStringLiteral("请求已完成"));
        check(noticeRect.isValid() && bubbleText.top() - noticeRect.bottom() >= 14.0,
              QStringLiteral("「请求已完成」与提问之间留白（间距 %1px）")
                  .arg(bubbleText.top() - noticeRect.bottom()));

        // 缩窄面板：视口变小后，三分之二宽封顶要跟着缩小并整体重排
        host.panel()->resize(520, 700);
        spin(250);
        const int narrowViewport = host.output()->viewport()->width();
        const int narrowBubble = bubbleTableWidth(host.output());
        check(narrowViewport < viewport && qAbs(narrowBubble - narrowViewport * 2 / 3) <= 1,
              QStringLiteral("视口缩窄后气泡按新三分之二宽重排（气泡 %1 / 视口 %2）")
                  .arg(narrowBubble)
                  .arg(narrowViewport));
    }

    // ---- 场景 11：运行中可继续输入但不可发送；会话总时长与本轮时长 ----
    section(QStringLiteral("== 场景 11：运行中输入与时长提示 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s11.json"));
        auto *input = host.panel()->findChild<QPlainTextEdit *>();
        QPushButton *send = nullptr;
        QPushButton *stop = nullptr;
        for (QPushButton *button : host.panel()->findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Send"))
                send = button;
            else if (button->text() == QStringLiteral("Stop"))
                stop = button;
        }
        check(input && send && stop, QStringLiteral("找到输入框与发送/停止按钮"));

        int sent = 0;
        QObject::connect(host.panel(), &AiPanel::sendRequested, host.panel(), [&sent]() {
            ++sent;
        });
        auto *shortcut = host.panel()->findChild<QShortcut *>();

        host.panel()->beginExchange(QStringLiteral("第一个问题"));
        host.panel()->setRunning(true);
        host.panel()->appendChunk(QStringLiteral("第一轮回答"));
        spin();
        input->setPlainText(QStringLiteral("运行中继续输入的下一问"));
        check(input->isEnabled(), QStringLiteral("运行中输入框仍可编辑"));
        check(!send->isEnabled() && stop->isEnabled(),
              QStringLiteral("运行中禁用发送、启用停止"));
        if (shortcut)
            emit shortcut->activated();
        check(sent == 0, QStringLiteral("运行中 Ctrl+Enter 不触发发送"));
        check(host.panel()->prompt() == QStringLiteral("运行中继续输入的下一问"),
              QStringLiteral("运行中输入的草稿不被清空"));

        host.panel()->setRunning(false);
        spin();
        check(input->isEnabled() && send->isEnabled() && !stop->isEnabled(),
              QStringLiteral("结束后恢复输入与发送"));
        if (shortcut)
            emit shortcut->activated();
        check(sent == 1, QStringLiteral("结束后 Ctrl+Enter 恢复发送"));
        check(!host.panel()->lastRunDurationText().isEmpty(),
              QStringLiteral("记录本轮时长：%1").arg(host.panel()->lastRunDurationText()));
        // 本轮时长要按字段落盘，而不只存在于「请求已完成 · 本轮用时」这句文案里
        qint64 storedElapsed = 0;
        {
            AiSessionStore reloaded;
            reloaded.setFilePath(tmpDir + QStringLiteral("/s11.json"));
            reloaded.load();
            for (const AiSession &session : reloaded.sessions()) {
                for (const AiSessionMessage &message : session.messages)
                    storedElapsed = qMax(storedElapsed, message.elapsedMs);
            }
        }
        check(storedElapsed > 0,
              QStringLiteral("本轮时长随消息落盘为 elapsed_ms（%1 ms）").arg(storedElapsed));
        bool hasSessionDuration = false;
        for (QLabel *label : host.panel()->findChildren<QLabel *>()) {
            if (label->text().contains(QStringLiteral("Total session time")))
                hasSessionDuration = true;
        }
        check(hasSessionDuration, QStringLiteral("面板显示当前会话总时长"));
    }

    // ---- 场景 12：缺少 diff 的 file_change 不显示伪造的 +0/-0 · 0 B ----
    section(QStringLiteral("== 场景 12：缺少 diff 的 file_change 轨迹 =="));
    {
        PanelHost host(tmpDir + QStringLiteral("/s12.json"));
        const QJsonObject withDiff{
            {QStringLiteral("tool"), QStringLiteral("apply_patch")},
            {QStringLiteral("executed"), QStringLiteral("apply_patch")},
            {QStringLiteral("path"), QStringLiteral("/tmp/with_diff.cpp")},
            {QStringLiteral("added_lines"), 2},
            {QStringLiteral("removed_lines"), 1},
            {QStringLiteral("ok"), true},
            {QStringLiteral("cached"), false},
            {QStringLiteral("result_bytes"), 120},
            {QStringLiteral("elapsed_ms"), -1},
        };
        const QJsonObject withoutDiff{
            {QStringLiteral("tool"), QStringLiteral("apply_patch")},
            {QStringLiteral("executed"), QStringLiteral("apply_patch")},
            {QStringLiteral("path"), QStringLiteral("/tmp/no_diff.cpp")},
            {QStringLiteral("ok"), true},
            {QStringLiteral("cached"), false},
            {QStringLiteral("elapsed_ms"), -1},
        };
        host.panel()->appendToolEvent(withDiff);
        host.panel()->appendToolEvent(withoutDiff);
        spin(150);
        const QString text = host.output()->document()->toPlainText();
        check(text.contains(QStringLiteral("/tmp/with_diff.cpp +2/-1")),
              QStringLiteral("有 diff 时仍显示增删行数"));
        check(text.contains(QStringLiteral("120 B")),
              QStringLiteral("有 diff 时仍显示结果大小"));
        QString noDiffLine;
        for (const QString &line : text.split(QLatin1Char('\n'))) {
            if (line.contains(QStringLiteral("/tmp/no_diff.cpp")))
                noDiffLine = line;
        }
        check(!noDiffLine.isEmpty(), QStringLiteral("无 diff 时仍显示改动路径"));
        check(!noDiffLine.contains(QStringLiteral("+0/-0")),
              QStringLiteral("无 diff 时不显示伪造的 +0/-0"));
        check(!noDiffLine.contains(QStringLiteral("0 B")),
              QStringLiteral("无 diff 时不显示伪造的 0 B"));
    }

    QDir(tmpDir).removeRecursively();
    if (gFailures == 0) {
        section(QStringLiteral("ALL PASS"));
        return 0;
    }
    section(QStringLiteral("FAILURES: %1").arg(gFailures));
    return 1;
}
