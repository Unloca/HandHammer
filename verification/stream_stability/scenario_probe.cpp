// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// 故障场景探针：对接 netmock_openai.py 的各故障路径，验证
// OpenAiCompatProvider 在真实网络异常下的容错行为。
//
// 用法：scenario_probe [端口]
#include "OpenAiCompatProvider.h"

#include "SystemInfo.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTextStream>
#include <QTimer>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

struct Record
{
    QStringList chunks;
    QStringList notices;
    QString error;
    bool finished = false;
    qint64 firstTerminalMs = -1; // 首个终态信号距发起请求的毫秒数

    int terminalCount() const { return (finished ? 1 : 0) + (error.isEmpty() ? 0 : 1); }
    QString allText() const { return chunks.join(QString()); }
};

// 跑一次请求。首个终态信号后再等待 1.2s，用于捕获「重复终态」这类问题；
// timeoutSec 为配置里的空闲超时，waitMs 为探针自身的兜底等待。
static Record runCase(const QString &baseUrl, int timeoutSec, int waitMs, int maxRetries = 2,
                      qint64 attachBytes = 0)
{
    OpenAiCompatProvider::Config config;
    config.baseUrl = baseUrl;
    config.apiKey = QStringLiteral("test-key");
    config.model = QStringLiteral("mock-model");
    config.stream = true;
    config.allowEdits = true;
    config.timeoutSec = timeoutSec;
    config.maxRetries = maxRetries;

    OpenAiCompatProvider provider;
    provider.setConfig(config);

    // 预热硬件探测：请求体里的 machine=... 摘要会在首次 send() 时同步采集
    // （要起 nvidia-smi 等子进程，实测约 5 秒）。不预热的话，这段一次性开销
    // 会被算进「发起请求到首个终态」的时间，让空闲超时场景误判为超时过慢。
    collectSystemInfo(QString());

    Record record;
    QElapsedTimer elapsed;
    elapsed.start();

    QEventLoop loop;
    QTimer settle; // 首个终态之后再等一会，看看会不会冒出第二个终态
    settle.setSingleShot(true);
    settle.setInterval(1200);
    QObject::connect(&settle, &QTimer::timeout, &loop, &QEventLoop::quit);

    auto noteTerminal = [&]() {
        if (record.firstTerminalMs < 0)
            record.firstTerminalMs = elapsed.elapsed();
        settle.start();
    };

    QObject::connect(&provider, &AiProvider::chunk, &loop,
                     [&record](const QString &text) { record.chunks << text; });
    QObject::connect(&provider, &AiProvider::notice, &loop,
                     [&record](const QString &message) { record.notices << message; });
    QObject::connect(&provider, &AiProvider::failed, &loop,
                     [&record, &noteTerminal](const QString &message) {
                         record.error = message;
                         noteTerminal();
                     });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&record, &noteTerminal]() {
        record.finished = true;
        noteTerminal();
    });
    QTimer::singleShot(waitMs, &loop, &QEventLoop::quit);

    AiRequest request;
    request.prompt = QStringLiteral("你好");
    if (attachBytes > 0) {
        request.files.append(qMakePair(QStringLiteral("big.c"),
                                       QString(static_cast<int>(attachBytes), QLatin1Char('x'))));
    }
    provider.send(request);
    loop.exec();
    return record;
}

// 场景 1：半死连接 -> 空闲超时应及时触发，而不是一直等到「总时长」
static void scenarioIdleTimeout(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 1：连接空闲超时（服务端发两段后停发）\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/idle").arg(port), 2, 20000);

    check(!r.finished, QStringLiteral("不应报告正常结束"));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.error.contains(QStringLiteral("idle timeout")),
          QStringLiteral("错误信息为超时提示：") + r.error);
    check(r.firstTerminalMs >= 1800 && r.firstTerminalMs < 6000,
          QStringLiteral("在空闲超时附近触发（%1 ms，配置 2000 ms）").arg(r.firstTerminalMs));
    check(r.chunks.size() == 2,
          QStringLiteral("停发前收到的 2 段内容已交付（= %1）").arg(r.chunks.size()));
}

// 场景 2：HTTP 200 的 SSE 流中夹带 error 事件 -> 只应有一个终态（failed），不得再补 finished
static void scenarioStreamErrorSingleTerminal(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 2：流中 error 事件只产生一个终态\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/streamerror").arg(port), 10, 8000);

    check(r.error.contains(QStringLiteral("mock mid-stream failure")),
          QStringLiteral("透出流中错误信息：") + r.error);
    check(!r.finished, QStringLiteral("不应额外报告正常结束"));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.allText().contains(QStringLiteral("正常内容。")),
          QStringLiteral("错误前的正常内容已交付"));
}

// 场景 3：error 事件后服务端仍继续推流 -> 客户端应立刻收线，不再交付任何内容
static void scenarioErrorStopsStream(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 3：报错后立即收线，不再交付后续内容\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/streamerror-more").arg(port), 10, 8000);

    check(r.error.contains(QStringLiteral("mock mid-stream failure")),
          QStringLiteral("透出流中错误信息：") + r.error);
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.allText().contains(QStringLiteral("正常内容。")),
          QStringLiteral("错误前的正常内容已交付"));
    check(!r.allText().contains(QStringLiteral("错误之后")),
          QStringLiteral("错误之后的内容未被交付"));
}

// 场景 4：finish_reason=length -> 应给出一条截断提示，且请求仍正常结束
static void scenarioTruncatedNotice(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 4：回答被长度上限截断时给出提示\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/truncated").arg(port), 10, 8000);

    check(r.finished, QStringLiteral("请求仍正常结束"));
    check(r.error.isEmpty(), QStringLiteral("不应报告失败：") + r.error);
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.notices.size() == 1, QStringLiteral("恰好 1 条提示（= %1）").arg(r.notices.size()));
    check(!r.notices.isEmpty() && r.notices.first().contains(QStringLiteral("truncated")),
          QStringLiteral("提示指出回答被截断"));
    check(r.allText().contains(QStringLiteral("demo.c")),
          QStringLiteral("流式内容已正常交付"));
}

// 场景 5：连续 2 次 503 后成功 -> 应自动退避重试，最终正常结束
static void scenarioRetryRecovers(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 5：5xx 瞬时故障自动重试后成功\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/fail503-2").arg(port), 10, 20000);

    check(r.finished, QStringLiteral("重试后最终正常结束"));
    check(r.error.isEmpty(), QStringLiteral("不应报告失败：") + r.error);
    check(r.notices.size() == 2, QStringLiteral("重试 2 次并各有 1 条提示（= %1）").arg(r.notices.size()));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.allText().contains(QStringLiteral("demo.c")), QStringLiteral("重试成功后的内容已交付"));
}

// 场景 6：4xx（请求本身有问题）不应重试，直接失败
static void scenarioNoRetryOn4xx(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 6：4xx 不做无谓重试\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/fail400").arg(port), 10, 6000);

    check(!r.finished, QStringLiteral("不应报告正常结束"));
    check(r.error.contains(QStringLiteral("mock bad request")),
          QStringLiteral("透出错误信息：") + r.error);
    check(r.notices.isEmpty(), QStringLiteral("不重试（无重试提示）"));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
}

// 场景 7：429 限流且带 Retry-After -> 应按服务端指示等待后再重试
static void scenarioRetryAfter(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 7：429 限流按 Retry-After 退避\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/ratelimit-once").arg(port), 10, 12000);

    check(r.finished, QStringLiteral("限流后重试成功"));
    check(r.notices.size() == 1, QStringLiteral("重试 1 次（= %1 条提示）").arg(r.notices.size()));
    check(!r.notices.isEmpty() && r.notices.first().contains(QStringLiteral("retrying")),
          QStringLiteral("提示说明正在重试"));
    check(r.firstTerminalMs >= 900,
          QStringLiteral("按 Retry-After 至少等待约 1 秒（= %1 ms）").arg(r.firstTerminalMs));
    check(r.allText().contains(QStringLiteral("demo.c")), QStringLiteral("重试成功后的内容已交付"));
}

// 场景 8：服务端持续推无换行的数据（不是合法 SSE）-> 残行缓冲应有上限，超限即中止
static void scenarioOversizeLine(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 8：无换行的超长数据不会撑爆缓冲\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/oversize-line").arg(port), 10, 15000);

    check(!r.finished, QStringLiteral("不应报告正常结束"));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.error.contains(QStringLiteral("too large")),
          QStringLiteral("报出数据过大：") + r.error);
    check(r.notices.isEmpty(), QStringLiteral("不重试（无重试提示）"));
    check(r.firstTerminalMs < 12000,
          QStringLiteral("超限后立即中止，不等空闲超时（%1 ms）").arg(r.firstTerminalMs));
}

// 场景 9：正文持续累积超过上限 -> 同样应中止，而不是无限增长
static void scenarioOversizeAnswer(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 9：累积正文超过上限时中止\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1/oversize-answer").arg(port), 10, 20000);

    check(!r.finished, QStringLiteral("不应报告正常结束"));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.error.contains(QStringLiteral("too large")),
          QStringLiteral("报出数据过大：") + r.error);
    check(r.notices.isEmpty(), QStringLiteral("不重试（无重试提示）"));
}

// 场景 10：请求体接近但未超过上限 -> 照常发出并成功
static void scenarioRequestWithinLimit(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 10：1 MB 附加文件仍可正常请求\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1").arg(port), 10, 15000, 2,
                             1024 * 1024);

    check(r.finished, QStringLiteral("请求正常结束"));
    check(r.error.isEmpty(), QStringLiteral("不应报告失败：") + r.error);
    check(r.allText().contains(QStringLiteral("demo.c")),
          QStringLiteral("正常收到回复内容"));
}

// 场景 11：请求体超过上限 -> 本地直接拒绝，不发起网络请求
static void scenarioRequestTooLarge(int port)
{
    QTextStream out(stdout);
    out << QStringLiteral("场景 11：超过上限的请求在本地被拒绝\n");
    out.flush();

    const Record r = runCase(QStringLiteral("http://127.0.0.1:%1").arg(port), 10, 6000, 2,
                             9 * 1024 * 1024);

    check(!r.finished, QStringLiteral("不应报告正常结束"));
    check(r.terminalCount() == 1, QStringLiteral("终态信号恰好 1 次（= %1）").arg(r.terminalCount()));
    check(r.error.contains(QStringLiteral("too large")),
          QStringLiteral("提示请求内容过大：") + r.error);
    check(r.chunks.isEmpty(), QStringLiteral("没有收到任何内容"));
    check(r.notices.isEmpty(), QStringLiteral("不重试（无重试提示）"));
    check(r.firstTerminalMs < 1000,
          QStringLiteral("本地立即拒绝，不走网络（%1 ms）").arg(r.firstTerminalMs));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const int port = argc > 1 ? QString::fromLocal8Bit(argv[1]).toInt() : 8896;

    QTextStream out(stdout);
    out << QStringLiteral("OpenAiCompatProvider 故障场景验证（端口 %1）\n").arg(port);
    out.flush();

    scenarioIdleTimeout(port);
    scenarioStreamErrorSingleTerminal(port);
    scenarioErrorStopsStream(port);
    scenarioTruncatedNotice(port);
    scenarioRetryRecovers(port);
    scenarioNoRetryOn4xx(port);
    scenarioRetryAfter(port);
    scenarioOversizeLine(port);
    scenarioOversizeAnswer(port);
    scenarioRequestWithinLimit(port);
    scenarioRequestTooLarge(port);

    out << (gFailures == 0 ? QStringLiteral("\nSCENARIOS ALL PASS\n")
                          : QStringLiteral("\nSCENARIO FAILURES=%1\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
