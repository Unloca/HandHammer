// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 整文件改写围栏解析验证探针：不启动 GUI，直接验证 EditProposal.h 的解析规则。
// 覆盖显式结束标记、旧格式回退、Markdown 嵌套围栏、未闭合块与行数边界。
// 复现方式见同目录 run.sh。

#include "EditProposal.h"

#include <QCoreApplication>
#include <QTextStream>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const QString &name, const QString &detail = QString())
{
    ++g_checks;
    QTextStream out(stdout);
    if (condition) {
        out << "PASS  " << name << '\n';
        return;
    }
    ++g_failures;
    out << "FAIL  " << name;
    if (!detail.isEmpty())
        out << "  (" << detail << ')';
    out << '\n';
}

// 便于阅读：content 原样插入，按需补结束标记
QString editBlock(const QString &path, const QString &content, bool useEndMarker)
{
    QString text = QStringLiteral("```edit path=") + path + QLatin1Char('\n') + content;
    text += useEndMarker ? QStringLiteral("```edit end\n") : QStringLiteral("```\n");
    return text;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    // ---- 1. 普通块（旧格式回退：单个 ``` 收尾）----
    {
        const QString text = QStringLiteral("Intro\n")
            + editBlock(QStringLiteral("a.cpp"), QStringLiteral("int x;\n"), false)
            + QStringLiteral("Outro\n");
        const QVector<EditProposal> proposals = parseEditProposals(text);
        check(proposals.size() == 1, "普通块：解析出一个提案");
        check(proposals.value(0).path == QStringLiteral("a.cpp"), "普通块：路径");
        check(proposals.value(0).content == QStringLiteral("int x;\n"), "普通块：内容");
        check(stripEditProposals(text) == QStringLiteral("Intro\nOutro\n"),
              "普通块：剥离后保留正文");
    }

    // ---- 2. 显式结束标记：内容里带成对的 ``` 代码围栏也能完整保留 ----
    {
        const QString content = QStringLiteral("# Title\n```cpp\nint main() {}\n```\nDone.\n");
        const QString text = QStringLiteral("开头\n")
            + editBlock(QStringLiteral("README.md"), content, true)
            + QStringLiteral("结尾\n");
        const QVector<EditProposal> proposals = parseEditProposals(text);
        check(proposals.size() == 1, "显式标记：解析出一个提案");
        check(proposals.value(0).content == content, "显式标记：嵌套围栏内容完整");
        check(stripEditProposals(text) == QStringLiteral("开头\n结尾\n"),
              "显式标记：剥离后保留正文");
    }

    // ---- 3. 显式标记：块后面的独立代码示例不会被吞进文件内容 ----
    {
        const QString text = editBlock(QStringLiteral("a.cpp"), QStringLiteral("int x;\n"), true)
            + QStringLiteral("示例：\n```cpp\nint y;\n```\n");
        const QVector<EditProposal> proposals = parseEditProposals(text);
        check(proposals.size() == 1, "标记后示例：解析出一个提案");
        check(proposals.value(0).content == QStringLiteral("int x;\n"),
              "标记后示例：内容不被尾部示例污染");
        check(stripEditProposals(text) == QStringLiteral("示例：\n```cpp\nint y;\n```\n"),
              "标记后示例：正文完整保留");
    }

    // ---- 4. 同一回复里的两个块 ----
    {
        const QString text = editBlock(QStringLiteral("a.c"), QStringLiteral("A\n"), false)
            + editBlock(QStringLiteral("b.c"), QStringLiteral("B\n"), true);
        const QVector<EditProposal> proposals = parseEditProposals(text);
        check(proposals.size() == 2, "两个块：数量");
        check(proposals.value(0).content == QStringLiteral("A\n"), "两个块：第一块");
        check(proposals.value(1).content == QStringLiteral("B\n"), "两个块：第二块");
    }

    // ---- 5. 未闭合块不产出提案，但能被截断检测识别 ----
    {
        const QString text = QStringLiteral("```edit path=a.c\nA\n");
        check(parseEditProposals(text).isEmpty(), "未闭合：不产出提案");
        check(hasEditProposalStart(text), "未闭合：识别到围栏起始");
    }

    // ---- 6. 行数计算：末尾换行不额外计一行 ----
    {
        QString content;
        for (int i = 0; i < 200; ++i)
            content += QStringLiteral("line\n");
        check(editContentLines(content) == 200, "行数：200 行含末尾换行");
        check(editContentLines(QStringLiteral("line")) == 1, "行数：无末尾换行");
        check(editContentLines(QString()) == 0, "行数：空内容");
    }

    // ---- 7. 行内示例不是围栏起始 ----
    {
        const QString text = QStringLiteral("Use A ```edit path=x.c``` inline.\n");
        check(parseEditProposals(text).isEmpty(), "行内示例：不产出提案");
        check(!hasEditProposalStart(text), "行内示例：不算围栏起始");
    }

    // ---- 8. 显式标记必须独占一行 ----
    {
        check(isEditEndMarker(QStringLiteral("```edit end")), "结束标记：精确匹配");
        check(isEditEndMarker(QStringLiteral("  ```edit end  \r")), "结束标记：允许缩进与 CRLF");
        check(!isEditEndMarker(QStringLiteral("```edit end extra")), "结束标记：多余文字不匹配");
        check(!isEditEndMarker(QStringLiteral("```")), "结束标记：普通围栏不匹配");

        // 不规范的标记不生效，旧格式回退到后面的单独 ```
        const QString text = QStringLiteral("```edit path=a.c\nint x;\n```edit end extra\n```\n");
        const QVector<EditProposal> proposals = parseEditProposals(text);
        check(proposals.size() == 1, "不规范标记：仍能回退解析");
        check(proposals.value(0).content == QStringLiteral("int x;\n```edit end extra\n"),
              "不规范标记：按普通内容处理");
    }

    // ---- 9. 空内容块 ----
    {
        check(parseEditProposals(QStringLiteral("```edit path=a.c\n```edit end\n")).value(0).content
                  == QString(),
              "空内容：显式标记");
        check(parseEditProposals(QStringLiteral("```edit path=a.c\n```\n")).value(0).content
                  == QString(),
              "空内容：旧格式");
    }

    // ---- 10. CRLF 输入 ----
    {
        const QString text = QStringLiteral("```edit path=a.cpp\r\nint x;\r\n```edit end\r\n");
        const QVector<EditProposal> proposals = parseEditProposals(text);
        check(proposals.size() == 1, "CRLF：解析出一个提案");
        check(proposals.value(0).path == QStringLiteral("a.cpp"), "CRLF：路径不含回车");
        check(proposals.value(0).content == QStringLiteral("int x;\r\n"), "CRLF：内容保留原换行");
    }

    // ---- 11. 起始行允许附加属性 ----
    {
        const QVector<EditProposal> proposals =
            parseEditProposals(QStringLiteral("```edit path=a.cpp lang=cpp\nA\n```edit end\n"));
        check(proposals.value(0).path == QStringLiteral("a.cpp"), "附加属性：路径解析正确");
        check(proposals.value(0).content == QStringLiteral("A\n"), "附加属性：内容正确");
    }

    // ---- 11b. 路径含空格：不能截断成第一个单词 ----
    {
        const QVector<EditProposal> proposals = parseEditProposals(
            QStringLiteral("```edit path=Part C Version 2 Doc Audit.md\nA\n```edit end\n"));
        check(proposals.value(0).path == QStringLiteral("Part C Version 2 Doc Audit.md"),
              "空格路径：未加引号也保留完整路径");

        const QVector<EditProposal> quoted = parseEditProposals(
            QStringLiteral("```edit path=\"Part C Version 2 Doc Audit.md\" lang=md\nA\n"
                           "```edit end\n"));
        check(quoted.value(0).path == QStringLiteral("Part C Version 2 Doc Audit.md"),
              "空格路径：双引号包裹并带附加属性");

        const QVector<EditProposal> single = parseEditProposals(
            QStringLiteral("```edit path='A B.md'\nA\n```edit end\n"));
        check(single.value(0).path == QStringLiteral("A B.md"), "空格路径：单引号包裹");

        const QVector<EditProposal> fence = parseEditProposals(
            QStringLiteral("```edit path=a.c```\nA\n```edit end\n"));
        check(fence.value(0).path == QStringLiteral("a.c"), "空格路径：行尾围栏不进入路径");
    }

    // ---- 12. 起始位置偏移：用于定向回退已显示的尾部 ----
    {
        const QString head = QStringLiteral("先说明一下：\n");
        const QString text = head + editBlock(QStringLiteral("a.c"), QStringLiteral("A\n"), true)
            + QStringLiteral("收尾。\n");
        const QVector<EditProposalBlock> blocks = editProposalBlocks(text);
        check(blocks.size() == 1, "偏移：解析出一个块");
        check(blocks.value(0).startOffset == head.size(), "偏移：起始下标落在围栏行首",
              QStringLiteral("实际 %1，预期 %2")
                  .arg(blocks.value(0).startOffset)
                  .arg(head.size()));
        check(text.mid(blocks.value(0).startOffset).startsWith(QStringLiteral("```edit path=a.c\n")),
              "偏移：从该下标截取即以围栏开头");
        check(text.left(blocks.value(0).startOffset) == head, "偏移：前缀保持原样");
    }

    // ---- 13. 只剥离被拒的块：其他改写块与正文保持原样 ----
    {
        const QString head = QStringLiteral("首段\n");
        const QString first = editBlock(QStringLiteral("a.c"), QStringLiteral("A\n"), true);
        const QString middle = QStringLiteral("中间说明\n");
        const QString second = editBlock(QStringLiteral("b.c"), QStringLiteral("B\n"), true);
        const QString text = head + first + middle + second + QStringLiteral("结尾\n");
        const QVector<EditProposalBlock> blocks = editProposalBlocks(text);
        check(blocks.size() == 2, "部分剥离：解析出两个块");

        const QVector<EditProposalBlock> onlySecond{blocks.value(1)};
        check(stripEditProposalBlocks(text, onlySecond) == head + first + middle
                  + QStringLiteral("结尾\n"),
              "部分剥离：只去掉第二个块，第一块与正文不动");

        const QVector<EditProposalBlock> onlyFirst{blocks.value(0)};
        check(stripEditProposalBlocks(text, onlyFirst) == head + middle + second
                  + QStringLiteral("结尾\n"),
              "部分剥离：只去掉第一个块");

        check(stripEditProposalBlocks(text, {}) == text, "部分剥离：空列表不改动原文");

        // 定向回退的实际效果：前缀长度不变，截取尾部只剩块后的正文
        const QString remaining = stripEditProposalBlocks(text, onlySecond);
        check(remaining.mid(blocks.value(1).startOffset) == QStringLiteral("结尾\n"),
              "定向回退：从第二个块起点截取得到剩余正文");
        check(remaining.left(blocks.value(1).startOffset) == text.left(blocks.value(1).startOffset),
              "定向回退：块起点之前的内容与原文完全一致（无需回退）");
    }

    QTextStream out(stdout);
    out << (g_failures == 0 ? "ALL PASS" : "FAILURES") << " (" << g_checks << " checks)\n";
    return g_failures == 0 ? 0 : 1;
}
