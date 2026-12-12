// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// emoji 渲染与光标列换算专项探针
//   场景 1：彩色 emoji 字体族命中（未安装则 SKIP，不判失败）
//   场景 2：码点判定——默认 emoji 呈现、U+FE0F 请求、U+FE0E 文本呈现、
//           纯文本符号（如 ✓）不被误染
//   场景 3：复合序列不拆段——代理对、ZWJ 家族、键帽各码元都套同一字体族
//   场景 4：格式叠加——emoji 只替换字体族，字符串/块注释的前景色必须保留
//           （含跨行块注释，emoji 在延续行上）
//   场景 5：光标列（UTF-16 码元）与文件字节偏移在含 emoji 的行上互相可逆
//
// 用法：QT_QPA_PLATFORM=offscreen ./emoji_render_probe

#include "CodeEditor.h"
#include "SyntaxHighlighter.h"

#include <QApplication>
#include <QFontDatabase>
#include <QFile>
#include <QRawFont>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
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

static void info(const QString &text)
{
    QTextStream out(stdout);
    out << text << "\n";
    out.flush();
}

// 用码点构造字符：避免源码本身的编码影响用例，也让代理对构造显式可见
static QString codePoint(uint cp)
{
    if (cp <= 0xFFFF)
        return QString(QChar(static_cast<char16_t>(cp)));
    const uint v = cp - 0x10000;
    const QChar pair[2] = {QChar(static_cast<char16_t>(0xD800 + (v >> 10))),
                           QChar(static_cast<char16_t>(0xDC00 + (v & 0x3FF)))};
    return QString(pair, 2);
}

// 用一个只含目标行的文档取高亮结果。
//
// 不能用 QSyntaxHighlighter::format(pos)：它在 rehighlight() 结束后依赖内部
// currentBlock，此时已被重置，恒返回空格式——那会让所有断言假性通过。
// 真正可观测的是文档块布局里的 FormatRange 列表，即渲染时实际生效的数据。
class Highlighted
{
public:
    Highlighted(const QString &fileName, const QString &text)
    {
        m_document.setPlainText(text);
        m_highlighter = new SyntaxHighlighter(&m_document);
        m_highlighter->setLanguageForFile(fileName);
        m_highlighter->rehighlight();
    }
    ~Highlighted() { delete m_highlighter; } // 必须先于 m_document 释放

    Highlighted(const Highlighted &) = delete;
    Highlighted &operator=(const Highlighted &) = delete;

    int blockCount() const { return m_document.blockCount(); }

    // 合并覆盖该位置的所有 FormatRange（按应用顺序，后写者覆盖同名属性），
    // 得到渲染时该字符最终使用的格式。
    QTextCharFormat at(int blockNumber, int index) const
    {
        const QTextBlock block = m_document.findBlockByNumber(blockNumber);
        if (!block.isValid() || !block.layout())
            return QTextCharFormat();
        QTextCharFormat merged;
        const QList<QTextLayout::FormatRange> ranges = block.layout()->formats();
        for (const QTextLayout::FormatRange &range : ranges) {
            if (index < range.start || index >= range.start + range.length)
                continue;
            if (range.format.hasProperty(QTextFormat::FontFamilies))
                merged.setFontFamilies(
                    range.format.property(QTextFormat::FontFamilies).toStringList());
            if (range.format.hasProperty(QTextFormat::ForegroundBrush))
                merged.setForeground(range.format.foreground());
        }
        return merged;
    }

    // 单块文档（绝大多数用例）取最后一块；跨行用例显式传块号
    QTextCharFormat at(int index) const { return at(blockCount() - 1, index); }

    // 该块内是否有任何 FormatRange 设置了字体族（用于反向断言）
    bool anyFamilyApplied(int blockNumber) const
    {
        const QTextBlock block = m_document.findBlockByNumber(blockNumber);
        if (!block.isValid() || !block.layout())
            return false;
        const QList<QTextLayout::FormatRange> ranges = block.layout()->formats();
        for (const QTextLayout::FormatRange &range : ranges) {
            if (range.format.hasProperty(QTextFormat::FontFamilies))
                return true;
        }
        return false;
    }

private:
    QTextDocument m_document;
    SyntaxHighlighter *m_highlighter = nullptr;
};

static bool hasFamily(const QTextCharFormat &format, const QString &family)
{
    return format.fontFamilies().toStringList().contains(family);
}

// 已安装的彩色 emoji 字体族（与 SyntaxHighlighter 内部同序）
static QString installedEmojiFamily()
{
    static const QStringList preferred = {QStringLiteral("Noto Color Emoji"),
                                          QStringLiteral("Apple Color Emoji"),
                                          QStringLiteral("Segoe UI Emoji")};
    const QStringList installed = QFontDatabase().families();
    for (const QString &family : preferred) {
        if (installed.contains(family))
            return family;
    }
    return QString();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTextStream out(stdout);

    const QString family = installedEmojiFamily();
    const QString fire = codePoint(0x1F525);      // 🔥 Emoji_Presentation=Yes
    const QString heart = codePoint(0x2764);      // ❤ 文本呈现，需 U+FE0F 才是 emoji
    const QString checkMark = codePoint(0x2713);  // ✓ 不是 emoji
    const QString whiteCheck = codePoint(0x2705); // ✅ Emoji_Presentation=Yes
    const QString man = codePoint(0x1F468);       // 👨
    const QString woman = codePoint(0x1F469);     // 👩
    const QString girl = codePoint(0x1F467);      // 👧
    // Qt6 的 QChar 走 char16_t 构造；显式转型避免 int 构造被解释成误用
    const QChar zwj(static_cast<char16_t>(0x200D));
    const QChar vs16(static_cast<char16_t>(0xFE0F));
    const QChar vs15(static_cast<char16_t>(0xFE0E));
    const QChar keycap(static_cast<char16_t>(0x20E3));

    // ---- 场景 1：字体族命中 ----
    out << QStringLiteral("\n场景 1：彩色 emoji 字体族\n");
    info(QStringLiteral("  主字体族：%1")
             .arg(family.isEmpty() ? QStringLiteral("（未安装，渲染断言将 SKIP）") : family));
    const bool hasColorFont = !family.isEmpty();

    if (hasColorFont) {
        const QRawFont rawFont = QRawFont::fromFont(QFont{family});
        check(rawFont.isValid(),
              QStringLiteral("QRawFont::fromFont(%1) 有效（字形查询不走回退链）").arg(family));
        check(rawFont.isValid() && rawFont.supportsCharacter(0x1F525u),
              QStringLiteral("该字体本身包含 U+1F525 字形"));
    }

    // ---- 场景 2：码点判定 ----
    out << QStringLiteral("\n场景 2：码点呈现属性判定\n");
    if (hasColorFont) {
        {
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("int v = 1; ") + fire);
            check(hasFamily(h.at(11), family),
                  QStringLiteral("默认 emoji 呈现的 🔥 套用彩色字体族"));
        }
        {
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("// ") + whiteCheck);
            check(hasFamily(h.at(3), family),
                  QStringLiteral("U+2705 ✅（Emoji_Presentation=Yes）套用彩色字体族"));
        }
        {
            // U+FE0E 是文本呈现选择符，必须尊重单色文本样式
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("// ") + heart + vs15);
            check(!hasFamily(h.at(3), family),
                  QStringLiteral("U+2764 U+FE0E 尊重文本呈现，不套彩色字体族"));
        }
        {
            // ✓ 既不属于 emoji 呈现区段，也没有 U+FE0F，不能被误染
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("// ") + checkMark);
            check(!hasFamily(h.at(3), family),
                  QStringLiteral("U+2713 ✓ 不被误判为 emoji"));
        }
        {
            // 显式 U+FE0F 请求：文本符号 + VS16 才算 emoji
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("// ") + heart + vs16);
            check(hasFamily(h.at(3), family),
                  QStringLiteral("U+2764 U+FE0F 显式请求 emoji 呈现，套用彩色字体族"));
        }
    } else {
        info(QStringLiteral("  SKIP：未安装彩色 emoji 字体"));
    }

    // ---- 场景 3：复合序列不拆段 ----
    out << QStringLiteral("\n场景 3：复合序列整体套用\n");
    if (hasColorFont) {
        {
            // 代理对：两个码元都必须落到同一段里
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("// ") + fire + QStringLiteral(" tail"));
            check(hasFamily(h.at(3), family) && hasFamily(h.at(4), family),
                  QStringLiteral("代理对的两个码元都属于该 emoji 段"));
        }
        {
            // ZWJ 家族 👨‍👩‍👧：3 个 emoji + 2 个 ZWJ
            const QString sequence = man + zwj + woman + zwj + girl;
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("// ") + sequence);
            check(sequence.size() == 8, QStringLiteral("ZWJ 家族序列占 8 个 UTF-16 码元"));
            bool allCovered = true;
            for (int i = 3; i < 3 + sequence.size(); ++i)
                allCovered = allCovered && hasFamily(h.at(i), family);
            check(allCovered, QStringLiteral("ZWJ 家族的每个码元都套用同一字体族，不被拆段"));
        }
        {
            // 键帽 #️⃣ = '#' + U+FE0F + U+20E3，基字符本身不在 emoji 区段
            Highlighted h(QStringLiteral("x.cpp"),
                          QStringLiteral("// ") + QChar('#') + vs16 + keycap);
            bool covered = true;
            for (int i = 3; i < 6; ++i)
                covered = covered && hasFamily(h.at(i), family);
            check(covered, QStringLiteral("键帽序列 #️⃣ 的三个码元整体套用字体族"));
        }
    } else {
        info(QStringLiteral("  SKIP：未安装彩色 emoji 字体"));
    }

    // ---- 场景 4：格式叠加不丢前景色 ----
    out << QStringLiteral("\n场景 4：emoji 叠加后保留字符串/注释前景色\n");
    if (hasColorFont) {
        const QColor stringColor(0xa3, 0x15, 0x15);
        const QColor commentColor(0x00, 0x80, 0x00);

        {
            // 字符串里的 emoji：既是红色字符串，又要用彩色字体
            const QString line = QStringLiteral("QString s = \"") + fire + QStringLiteral("\";");
            Highlighted h(QStringLiteral("x.cpp"), line);
            const QTextCharFormat fmt = h.at(13);
            check(hasFamily(fmt, family) && fmt.foreground().color() == stringColor,
                  QStringLiteral("字符串内的 🔥 保留字符串前景色并套用彩色字体族"));
        }
        {
            // 单行块注释里的 emoji
            const QString line = QStringLiteral("/* ") + fire + QStringLiteral(" */");
            Highlighted h(QStringLiteral("x.cpp"), line);
            const QTextCharFormat fmt = h.at(3);
            check(hasFamily(fmt, family) && fmt.foreground().color() == commentColor,
                  QStringLiteral("块注释内的 🔥 保留注释前景色并套用彩色字体族"));
        }
        {
            // 跨行块注释：emoji 出现在延续行上，依赖 previousBlockState 的注释状态
            const QString doc = QStringLiteral("/* start\nline ") + fire + QStringLiteral(" */");
            Highlighted h(QStringLiteral("x.cpp"), doc);
            const QTextCharFormat fmt = h.at(1, 5);
            check(hasFamily(fmt, family) && fmt.foreground().color() == commentColor,
                  QStringLiteral("跨行块注释延续行上的 🔥 同时保留注释色与字体族"));
        }
        {
            // 纯代码里的 emoji 不属于任何规则，只应改字体族、不设前景色
            const QString line = QStringLiteral("int v = 1; ") + fire;
            Highlighted h(QStringLiteral("x.cpp"), line);
            const QTextCharFormat fmt = h.at(11);
            check(hasFamily(fmt, family) && !fmt.hasProperty(QTextFormat::ForegroundBrush),
                  QStringLiteral("代码中的 🔥 只改字体族，不引入前景色"));
        }
        {
            // 反向校验：没有 emoji 的行不能被改动字体族
            Highlighted h(QStringLiteral("x.cpp"), QStringLiteral("int value = 42;"));
            check(!h.anyFamilyApplied(0),
                  QStringLiteral("不含 emoji 的行不设置字体族"));
        }
    } else {
        info(QStringLiteral("  SKIP：未安装彩色 emoji 字体"));
    }

    // ---- 场景 5：光标列与字节偏移可逆 ----
    out << QStringLiteral("\n场景 5：含 emoji 行上的列/字节换算\n");
    {
        QTemporaryDir dir;
        check(dir.isValid(), QStringLiteral("创建临时目录"));
        const QString path = dir.path() + QStringLiteral("/emoji.cpp");

        // 第 1 行是纯 ASCII 头，第 2 行形如 x🔥y，字节与码元数刻意不一致
        QByteArray data;
        data += QByteArrayLiteral("// header\n");
        data += 'x';
        data += fire.toUtf8();
        data += 'y';
        data += '\n';
        QFile file(path);
        check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), QStringLiteral("写出测试文件"));
        file.write(data);
        file.close();

        const int lineStart = static_cast<int>(data.indexOf('x'));
        const int afterX = lineStart + 1;
        const int afterEmoji = afterX + fire.toUtf8().size();
        const int afterY = afterEmoji + 1;

        CodeEditor editor;
        QString error;
        check(editor.loadFile(path, &error), QStringLiteral("CodeEditor 载入含 emoji 的文件（%1）").arg(error));

        // 列按 UTF-16 码元：x=1，🔥=2，y=1
        editor.gotoPosition(2, 0);
        check(editor.cursorOffset() == lineStart,
              QStringLiteral("列 0 → 行首字节偏移 %1（实际 %2）").arg(lineStart).arg(editor.cursorOffset()));

        editor.gotoPosition(2, 1);
        check(editor.currentColumn() == 1 && editor.cursorOffset() == afterX,
              QStringLiteral("列 1 → 'x' 之后（实际列 %1 / 字节 %2）")
                  .arg(editor.currentColumn())
                  .arg(editor.cursorOffset()));

        // 列 2 落在代理对中间，必须回退到该字符起点，不能插进半个 emoji
        editor.gotoPosition(2, 2);
        check(editor.currentColumn() == 1 && editor.cursorOffset() == afterX,
              QStringLiteral("列 2 落在代理对中间时回退到字符起点（实际列 %1 / 字节 %2）")
                  .arg(editor.currentColumn())
                  .arg(editor.cursorOffset()));

        editor.gotoPosition(2, 3);
        check(editor.currentColumn() == 3 && editor.cursorOffset() == afterEmoji,
              QStringLiteral("列 3 → emoji 之后占 2 个码元、4 个字节（实际列 %1 / 字节 %2）")
                  .arg(editor.currentColumn())
                  .arg(editor.cursorOffset()));

        editor.gotoPosition(2, 4);
        check(editor.currentColumn() == 4 && editor.cursorOffset() == afterY,
              QStringLiteral("列 4 → 'y' 之后（实际列 %1 / 字节 %2）")
                  .arg(editor.currentColumn())
                  .arg(editor.cursorOffset()));

        // 往返：列 → 字节 → 列必须回到同一位置
        editor.gotoPosition(2, 3);
        const int roundTrip = editor.cursorOffset();
        editor.gotoPosition(1, 0);
        editor.gotoOffset(roundTrip);
        check(editor.currentLine() == 2 && editor.currentColumn() == 3
                  && editor.cursorOffset() == roundTrip,
              QStringLiteral("列 3 ↔ 字节 %1 往返一致（实际行 %2 / 列 %3 / 字节 %4）")
                  .arg(roundTrip)
                  .arg(editor.currentLine())
                  .arg(editor.currentColumn())
                  .arg(editor.cursorOffset()));

        // 与 ASCII 行为对齐：纯 ASCII 行上的列与字节仍然一一对应
        editor.gotoPosition(1, 3);
        check(editor.cursorOffset() == 3,
              QStringLiteral("ASCII 行上列与字节仍一一对应（实际 %1）").arg(editor.cursorOffset()));
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}