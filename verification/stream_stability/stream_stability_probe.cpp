// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// 稳定性探针：反复对接带网络抖动与随机分片的本地 mock 服务，
// 验证 OpenAiCompatProvider 的流式解析在任意分片下都能稳定还原
// 正文与 ```edit 改文件建议。
//
// 用法：stream_stability_probe [轮数] [端口]
#include "OpenAiCompatProvider.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QTextStream>
#include <QTimer>

#include <climits>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

struct Result
{
    QStringList chunks;
    QStringList edits;  // "path|content"
    QString error;
    bool finished = false;
};

static const QString kExpectedText = QStringLiteral(
    "已为你改写 demo.c，并新增一个工具文件。\n\n"
    "```edit path=demo.c\n#include <stdio.h>\nint main(void) {\n    puts(\"hello\");\n"
    "    return 0;\n}\n```\n"
    "\n另外新增：\n"
    "```edit path=src/util.c\nint add(int a, int b) { return a + b; }\n```edit end\n");

static const QStringList kExpectedEdits = {
    QStringLiteral("demo.c|#include <stdio.h>\nint main(void) {\n    puts(\"hello\");\n    return 0;\n}\n"),
    QStringLiteral("src/util.c|int add(int a, int b) { return a + b; }\n"),
};

static Result runOnce(const QString &baseUrl, int timeoutMs)
{
    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl;
    config.apiKey = QStringLiteral("test-key");
    config.model = QStringLiteral("mock-model");
    config.stream = true;
    config.allowEdits = true;
    config.timeoutSec = 30;

    OpenAiCompatProvider provider;
    provider.setConfig(config);

    Result result;
    QEventLoop loop;
    QObject::connect(&provider, &AiProvider::chunk, &loop,
                     [&result](const QString &text) { result.chunks << text; });
    QObject::connect(&provider, &AiProvider::editsProposed, &loop,
                     [&result](const QVector<EditProposal> &edits) {
                         for (const EditProposal &edit : edits)
                             result.edits << (edit.path + QLatin1Char('|') + edit.content);
                     });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&result, &loop]() {
        result.finished = true;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop,
                     [&result, &loop](const QString &message) {
                         result.error = message;
                         loop.quit();
                     });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);

    AiRequest request;
    request.prompt = QStringLiteral("帮我改写 demo.c");
    // 解析 ```edit 建议要求 canEdit() 成立，即 allowEdits 开关 + 可解析的工程根
    request.projectRoot = QDir::tempPath();
    request.files.append(qMakePair(QStringLiteral("demo.c"),
                                   QStringLiteral("int main() { return 0; }")));
    provider.send(request);
    loop.exec();
    return result;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const int rounds = argc > 1 ? QString::fromLocal8Bit(argv[1]).toInt() : 12;
    const int port = argc > 2 ? QString::fromLocal8Bit(argv[2]).toInt() : 8896;
    const QString baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(port);

    QTextStream out(stdout);
    out << QStringLiteral("流式稳定性验证：%1 轮，随机延迟 + 随机字节分片\n").arg(rounds);
    out.flush();

    int minChunks = INT_MAX, maxChunks = 0;
    for (int i = 1; i <= rounds; ++i) {
        out << QStringLiteral("第 %1 轮：").arg(i) << "\n";
        out.flush();
        const Result r = runOnce(baseUrl, 30000);

        check(r.finished && r.error.isEmpty(), QStringLiteral("请求正常结束：") + r.error);
        check(r.chunks.size() > 1, QStringLiteral("收到多次增量 chunk（= %1）").arg(r.chunks.size()));
        check(r.chunks.join(QString()) == kExpectedText, QStringLiteral("正文拼接与预期完全一致"));
        check(r.edits == kExpectedEdits,
              QStringLiteral("2 条改文件建议内容与预期完全一致（= %1 条）").arg(r.edits.size()));

        minChunks = qMin(minChunks, r.chunks.size());
        maxChunks = qMax(maxChunks, r.chunks.size());
    }

    out << QStringLiteral("\n分片抖动：每轮 chunk 次数在 %1 ~ %2 之间变化\n")
               .arg(minChunks).arg(maxChunks);
    out << (gFailures == 0 ? QStringLiteral("\nALL PASS\n")
                          : QStringLiteral("\nFAILURES=%1\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
