// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 索引工具端到端验证探针。
//
// 流程：
//   1. 对 verification/index_tools/fixture 建立真实索引（libclang + 轻量提取器）；
//   2. 构造 CodeIndexSnapshot 并注入 OpenAiCompatProvider；
//   3. 启动本地 mock /chat/completions 服务，按预设返回 tool_calls；
//   4. 走完「模型请求工具 → 本地执行 → 结果回传 → 模型收尾」的完整链路；
//   5. 校验被回传的工具结果是否符合 fixture 工程的事实。
//
// 构建：cmake -DHANDHAMMER_BUILD_INDEX_TOOLS_PROBE=ON ..
// 运行：./index_tools_probe

#include "AiSessionStore.h"
#include "EditProposal.h"
#include "IndexBuilder.h"
#include "OpenAiCompatProvider.h"
#include "RepoMap.h"
#include "ToolSupport.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QtDebug>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const QString &label, const QJsonObject &detail = QJsonObject())
{
    ++g_checks;
    if (condition) {
        qInfo().noquote() << "PASS  " << label;
        return;
    }
    ++g_failures;
    qWarning().noquote() << "FAIL  " << label;
    if (!detail.isEmpty())
        qWarning().noquote() << "      "
                             << QString::fromUtf8(QJsonDocument(detail).toJson(QJsonDocument::Compact));
}

QStringList symbolNames(const QJsonObject &result)
{
    QStringList names;
    for (const QJsonValue &value : result.value(QStringLiteral("symbols")).toArray())
        names.append(value.toObject().value(QStringLiteral("name")).toString());
    return names;
}

bool hasSymbol(const QJsonObject &result, const QString &name, const QString &file = QString())
{
    for (const QJsonValue &value : result.value(QStringLiteral("symbols")).toArray()) {
        const QJsonObject symbol = value.toObject();
        if (symbol.value(QStringLiteral("name")).toString() != name)
            continue;
        if (file.isEmpty() || symbol.value(QStringLiteral("file")).toString() == file)
            return true;
    }
    return false;
}

bool hasReference(const QJsonObject &result, const QString &key, const QString &file, int line)
{
    for (const QJsonValue &value : result.value(key).toArray()) {
        const QJsonObject item = value.toObject();
        if (item.value(QStringLiteral("file")).toString() == file
            && item.value(QStringLiteral("line")).toInt() == line)
            return true;
    }
    return false;
}

// 本地 mock OpenAI 服务：第一轮返回预设的 tool_calls，第二轮记录工具结果并收尾
class MockServer
{
public:
    MockServer()
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this] {
            while (m_server.hasPendingConnections())
                attach(m_server.nextPendingConnection());
        });
        m_listening = m_server.listen(QHostAddress::LocalHost, 0);
    }

    bool isListening() const { return m_listening; }
    quint16 port() const { return m_server.serverPort(); }

    void arrange(const QString &tool, const QJsonObject &args)
    {
        m_calls.clear();
        m_calls.enqueue(qMakePair(tool, QString::fromUtf8(
                                            QJsonDocument(args).toJson(QJsonDocument::Compact))));
        resetResults();
    }

    // 追加一轮脚本化调用（不清空队列），用于「工具 → 工具 → …」的连续场景
    void enqueue(const QString &tool, const QJsonObject &args)
    {
        m_calls.enqueue(qMakePair(tool, QString::fromUtf8(
                                          QJsonDocument(args).toJson(QJsonDocument::Compact))));
    }

    // 队列执行完后收尾回答的 finish_reason；传 "length" 可覆盖截断策略
    void setFinalFinishReason(const QString &reason) { m_finalFinishReason = reason; }

    void arrangeText()
    {
        m_calls.clear();
        resetResults();
    }

    void resetResults()
    {
        m_toolResults.clear();
        m_lastToolResult = QJsonObject();
        m_gotToolResult = false;
        m_finalFinishReason.clear();
    }

    // 打开后所有响应都按 SSE 分片返回，用于覆盖流式聚合路径
    void setStreaming(bool on) { m_streaming = on; }

    // 第一次流式响应故意返回「工具调用写成正文」的残片，用于覆盖 streamReset 重试
    void setLeakFirst(bool on)
    {
        m_leakFirst = on;
        m_streamRequests = 0;
    }

    // 流式返回一段退化重复文本，用于覆盖「重复循环」熔断
    void setDegenerate(bool on)
    {
        m_degenerate = on;
        m_streamRequests = 0;
    }

    QJsonObject lastToolResult() const { return m_lastToolResult; }
    bool gotToolResult() const { return m_gotToolResult; }
    // 多轮场景下每一轮工具结果的按序快照
    QVector<QJsonObject> toolResults() const { return m_toolResults; }

private:
    void attach(QTcpSocket *socket)
    {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
            onReadyRead(socket);
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }

    void onReadyRead(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();

        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;

        int contentLength = 0;
        const QList<QByteArray> headers = buffer.left(headerEnd).split('\n');
        for (const QByteArray &line : headers) {
            if (line.toLower().startsWith("content-length:"))
                contentLength = line.mid(15).trimmed().toInt();
        }
        if (buffer.size() < headerEnd + 4 + contentLength)
            return;

        const QByteArray body = buffer.mid(headerEnd + 4, contentLength);
        m_buffers.remove(socket);
        respond(socket, body);
    }

    void respond(QTcpSocket *socket, const QByteArray &body)
    {
        const QJsonObject request = QJsonDocument::fromJson(body).object();
        bool hasToolMessage = false;
        QJsonObject toolMessage;
        for (const QJsonValue &value : request.value(QStringLiteral("messages")).toArray()) {
            const QJsonObject message = value.toObject();
            if (message.value(QStringLiteral("role")).toString() == QStringLiteral("tool")) {
                hasToolMessage = true;
                toolMessage = message;
            }
        }

        if (m_streaming) {
            respondSse(socket, hasToolMessage, toolMessage);
            return;
        }

        if (hasToolMessage) {
            m_gotToolResult = true;
            m_lastToolResult = QJsonDocument::fromJson(
                                   toolMessage.value(QStringLiteral("content")).toString().toUtf8())
                                   .object();
            m_toolResults.append(m_lastToolResult);
        }

        QJsonObject response;
        if (!m_calls.isEmpty()) {
            response = toolCallResponse(m_calls.dequeue());
        } else {
            response = assistantResponse(hasToolMessage ? QStringLiteral("done")
                                                        : QStringLiteral("no queued tool call"),
                                         m_finalFinishReason);
        }

        const QByteArray payload = QJsonDocument(response).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\n"
                      "Content-Type: application/json\r\n"
                      "Content-Length: "
                      + QByteArray::number(payload.size())
                      + "\r\nConnection: close\r\n\r\n" + payload);
        socket->disconnectFromHost();
    }

    // 流式响应：tool_calls 的 arguments 故意拆成两片，覆盖增量拼接；
    // 文本回答也拆成两片，覆盖 content 聚合。
    void respondSse(QTcpSocket *socket, bool hasToolMessage, const QJsonObject &toolMessage)
    {
        if (hasToolMessage) {
            m_gotToolResult = true;
            m_lastToolResult = QJsonDocument::fromJson(
                                   toolMessage.value(QStringLiteral("content")).toString().toUtf8())
                                   .object();
            m_toolResults.append(m_lastToolResult);
        }

        QByteArray sse;
        const auto emitDelta = [&sse](const QJsonObject &delta, const QString &finishReason = {}) {
            QJsonObject choice{{QStringLiteral("delta"), delta}};
            if (!finishReason.isEmpty())
                choice.insert(QStringLiteral("finish_reason"), finishReason);
            const QJsonObject payload{{QStringLiteral("choices"), QJsonArray{choice}}};
            sse += "data: " + QJsonDocument(payload).toJson(QJsonDocument::Compact) + "\r\n\r\n";
        };

        ++m_streamRequests;
        if (m_degenerate) {
            emitDelta(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")}});
            for (int i = 0; i < 1500; ++i)
                emitDelta(QJsonObject{{QStringLiteral("content"), QStringLiteral("调用。")}});
            emitDelta(QJsonObject(), QStringLiteral("stop"));
            sse += "data: [DONE]\r\n\r\n";
            socket->write("HTTP/1.1 200 OK\r\n"
                          "Content-Type: text/event-stream\r\n"
                          "Connection: close\r\n\r\n"
                          + sse);
            socket->disconnectFromHost();
            return;
        }
        if (m_leakFirst && m_streamRequests == 1) {
            const QString leak = QStringLiteral("先读取一下 to=functions.system_info (commentary)");
            emitDelta(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")}});
            emitDelta(QJsonObject{{QStringLiteral("content"), leak.left(4)}});
            emitDelta(QJsonObject{{QStringLiteral("content"), leak.mid(4)}});
            emitDelta(QJsonObject(), QStringLiteral("stop"));
            sse += "data: [DONE]\r\n\r\n";
            socket->write("HTTP/1.1 200 OK\r\n"
                          "Content-Type: text/event-stream\r\n"
                          "Connection: close\r\n\r\n"
                          + sse);
            socket->disconnectFromHost();
            return;
        }

        if (!m_calls.isEmpty()) {
            const QPair<QString, QString> call = m_calls.dequeue();
            // 工具调用前的过程叙述：轮末应被回退，不能留在最终回答里
            emitDelta(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")}});
            emitDelta(QJsonObject{{QStringLiteral("content"), QStringLiteral("先查一下")}});
            const int split = call.second.size() / 2;
            const QJsonObject firstFunction{{QStringLiteral("name"), call.first},
                                            {QStringLiteral("arguments"), call.second.left(split)}};
            emitDelta(QJsonObject{
                {QStringLiteral("tool_calls"),
                 QJsonArray{QJsonObject{
                     {QStringLiteral("index"), 0},
                     {QStringLiteral("id"), QStringLiteral("call_s%1").arg(++m_callSerial)},
                     {QStringLiteral("type"), QStringLiteral("function")},
                     {QStringLiteral("function"), firstFunction}}}}});
            const QJsonObject secondFunction{{QStringLiteral("arguments"), call.second.mid(split)}};
            emitDelta(QJsonObject{
                {QStringLiteral("tool_calls"),
                 QJsonArray{QJsonObject{{QStringLiteral("index"), 0},
                                        {QStringLiteral("function"), secondFunction}}}}});
            emitDelta(QJsonObject(), QStringLiteral("tool_calls"));
        } else {
            const QString text = hasToolMessage ? QStringLiteral("done")
                                                : QStringLiteral("streamed answer");
            emitDelta(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")}});
            emitDelta(QJsonObject{{QStringLiteral("content"), text.left(1)}});
            emitDelta(QJsonObject{{QStringLiteral("content"), text.mid(1)}});
            emitDelta(QJsonObject(), m_finalFinishReason.isEmpty() ? QStringLiteral("stop")
                                                                   : m_finalFinishReason);
        }
        sse += "data: [DONE]\r\n\r\n";

        socket->write("HTTP/1.1 200 OK\r\n"
                      "Content-Type: text/event-stream\r\n"
                      "Connection: close\r\n\r\n"
                      + sse);
        socket->disconnectFromHost();
    }

    QJsonObject toolCallResponse(const QPair<QString, QString> &call)
    {
        const QJsonObject function{{QStringLiteral("name"), call.first},
                                   {QStringLiteral("arguments"), call.second}};
        const QJsonObject toolCall{
            {QStringLiteral("id"), QStringLiteral("call_%1").arg(++m_callSerial)},
            {QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"), function}};
        const QJsonObject message{{QStringLiteral("role"), QStringLiteral("assistant")},
                                  {QStringLiteral("content"), QJsonValue::Null},
                                  {QStringLiteral("tool_calls"), QJsonArray{toolCall}}};
        return QJsonObject{{QStringLiteral("choices"),
                            QJsonArray{QJsonObject{{QStringLiteral("message"), message}}}}};
    }

    static QJsonObject assistantResponse(const QString &text,
                                         const QString &finishReason = QString())
    {
        const QJsonObject message{{QStringLiteral("role"), QStringLiteral("assistant")},
                                  {QStringLiteral("content"), text}};
        QJsonObject choice{{QStringLiteral("message"), message}};
        if (!finishReason.isEmpty())
            choice.insert(QStringLiteral("finish_reason"), finishReason);
        return QJsonObject{{QStringLiteral("choices"), QJsonArray{choice}}};
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QQueue<QPair<QString, QString>> m_calls;
    QJsonObject m_lastToolResult;
    QVector<QJsonObject> m_toolResults;
    QString m_finalFinishReason;
    bool m_gotToolResult = false;
    bool m_listening = false;
    bool m_streaming = false;
    bool m_leakFirst = false;
    bool m_degenerate = false;
    int m_streamRequests = 0;
    int m_callSerial = 0;
};

struct CaseOutcome
{
    bool completed = false;
    bool gotToolResult = false;
    QJsonObject data;
    QString text;
    QString error;
};

CaseOutcome runCase(const QString &projectRoot, const CodeIndexSnapshotPtr &snapshot,
                    MockServer &server, const QString &tool, const QJsonObject &args,
                    const QString &prompt = QString(), bool queueTool = true)
{
    CaseOutcome outcome;
    if (queueTool)
        server.arrange(tool, args);
    else
        server.arrangeText();

    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;
    config.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(server.port());
    config.apiKey = QStringLiteral("probe");
    config.model = QStringLiteral("mock");
    config.stream = false;
    config.enableTools = true;
    config.allowEdits = false;
    config.maxRetries = 0;
    config.timeoutSec = 10;
    provider.setConfig(config);
    provider.setIndexSnapshot(snapshot);

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        outcome.error = QStringLiteral("timeout waiting for provider");
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&] {
        outcome.completed = true;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::chunk, &loop, [&](const QString &text) {
        outcome.text += text;
    });
    // 与界面一致：收到 streamReset 就回退对应字符数
    QObject::connect(&provider, &AiProvider::streamReset, &loop, [&](int chars) {
        outcome.text.chop(qMin(chars, outcome.text.size()));
    });
    QObject::connect(&provider, &AiProvider::failed, &loop, [&](const QString &message) {
        outcome.error = message;
        loop.quit();
    });

    AiRequest request;
    request.prompt = prompt.isEmpty() ? QStringLiteral("probe %1").arg(tool) : prompt;
    request.projectRoot = projectRoot;
    provider.send(request);
    if (!outcome.error.isEmpty())
        return outcome;

    timeout.start(15000);
    loop.exec();

    outcome.gotToolResult = server.gotToolResult();
    outcome.data = server.lastToolResult();
    return outcome;
}

struct SequenceOutcome
{
    bool completed = false;
    QString text;
    QString error;
    QVector<QJsonObject> results;
    QVector<EditProposal> proposals;
    QStringList notices;
    QStringList statuses;
    ReadStats stats;             // 本次回答的读取度量（含 refetch）
    int commitRequests = 0;      // commit_edits 弹确认的次数
    QString commitSummary;       // 确认框里的文件清单
    QString commitReason;        // 模型给出的提交理由
};

// commit_edits 的确认策略：探针没有界面，这里模拟用户的选择。
enum class CommitPolicy
{
    Decline, // 用户拒绝：暂存保留，回答结束时仍会批量提交
    Accept   // 用户确认：探针直接把内容写进磁盘，等同于 AiController 落盘
};

// 连续执行多轮工具调用：工具 → 工具 → … → 收尾文本。
// 用于验证「暂存补丁的读侧一致性、执行侧拒绝、一次性提交、截断丢弃」这类跨轮行为。
SequenceOutcome runSequence(const QString &projectRoot, const CodeIndexSnapshotPtr &snapshot,
                            MockServer &server,
                            const QVector<QPair<QString, QJsonObject>> &calls,
                            const QString &finalFinishReason = QString(),
                            CommitPolicy commitPolicy = CommitPolicy::Decline,
                            const QString &dirtyPath = QString(),
                            int *commitRequests = nullptr)
{
    server.resetResults();
    server.setFinalFinishReason(finalFinishReason);
    for (const QPair<QString, QJsonObject> &call : calls)
        server.enqueue(call.first, call.second);

    SequenceOutcome outcome;
    OpenAiCompatProvider provider;
    OpenAiCompatProvider::Config config;
    config.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(server.port());
    config.apiKey = QStringLiteral("probe");
    config.model = QStringLiteral("mock");
    config.stream = false;
    config.enableTools = true;
    config.allowEdits = true;
    config.allowCommands = true;
    config.maxRetries = 0;
    config.timeoutSec = 10;
    provider.setConfig(config);
    provider.setIndexSnapshot(snapshot);

    if (!dirtyPath.isEmpty()) {
        // provider 会用 root 的 canonicalFilePath 拼接路径，探针这边也必须做同样的
        // 规范化，否则工程根是符号链接时两边字符串不相等（脏编辑器检查形同虚设）。
        const QString dirtyAbsolute = QFileInfo(QDir(projectRoot).absoluteFilePath(dirtyPath))
                                          .canonicalFilePath();
        provider.setDirtyChecker([dirtyAbsolute](const QString &absolute) {
            return QFileInfo(absolute).canonicalFilePath() == dirtyAbsolute;
        });
    }

    // 模拟界面完成 commit_edits 的确认：接受则直接写盘，拒绝则保留暂存。
    int commitRequestCount = 0;
    QString lastCommitSummary;
    QString lastCommitReason;
    QObject::connect(
        &provider, &OpenAiCompatProvider::commitApprovalRequested, &provider,
        [&](const QVector<EditProposal> &edits, const QString &summary, const QString &reason) {
            ++commitRequestCount;
            lastCommitSummary = summary;
            lastCommitReason = reason;
            if (commitPolicy == CommitPolicy::Decline) {
                provider.resolveCommit(
                    false, QStringLiteral("user declined to apply staged edits"));
                return;
            }

            int added = 0;
            int removed = 0;
            QString writeError;
            for (const EditProposal &edit : edits) {
                const QString absolute = QDir(projectRoot).absoluteFilePath(edit.path);
                QFile previous(absolute);
                const QString oldText = previous.open(QIODevice::ReadOnly)
                    ? QString::fromUtf8(previous.readAll())
                    : QString();
                previous.close();
                if (edit.deleted) {
                    if (QFileInfo::exists(absolute) && !QFile::remove(absolute)) {
                        writeError = QStringLiteral("probe remove failed: ") + absolute;
                        break;
                    }
                    removed += oldText.isEmpty() ? 0 : oldText.count(QLatin1Char('\n'));
                    continue;
                }
                QDir().mkpath(QFileInfo(absolute).absolutePath());
                QFile output(absolute);
                if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    writeError = QStringLiteral("probe write failed: ") + absolute;
                    break;
                }
                output.write(edit.content.toUtf8());
                output.close();
                if (oldText.isEmpty())
                    added += edit.content.isEmpty() ? 0 : edit.content.count(QLatin1Char('\n'));
            }
            provider.resolveCommit(writeError.isEmpty(), writeError, added, removed);
        },
        Qt::QueuedConnection);

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        outcome.error = QStringLiteral("timeout waiting for provider");
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::finished, &loop, [&] {
        outcome.completed = true;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::failed, &loop, [&](const QString &message) {
        outcome.error = message;
        loop.quit();
    });
    QObject::connect(&provider, &AiProvider::chunk, &loop,
                     [&outcome](const QString &text) { outcome.text += text; });
    QObject::connect(&provider, &AiProvider::notice, &loop,
                     [&outcome](const QString &message) { outcome.notices.append(message); });
    QObject::connect(&provider, &AiProvider::status, &loop,
                     [&outcome](const QString &text) { outcome.statuses.append(text); });
    QObject::connect(&provider, &AiProvider::editsProposed, &loop,
                     [&outcome](const QVector<EditProposal> &edits) { outcome.proposals = edits; });

    AiRequest request;
    request.prompt = QStringLiteral("probe staged sequence");
    request.projectRoot = projectRoot;
    provider.send(request);
    if (!outcome.error.isEmpty())
        return outcome;

    timeout.start(20000);
    loop.exec();
    outcome.results = server.toolResults();
    outcome.stats = provider.lastReadStats();
    outcome.commitRequests = commitRequestCount;
    outcome.commitSummary = lastCommitSummary;
    outcome.commitReason = lastCommitReason;
    if (commitRequests)
        *commitRequests = commitRequestCount;
    return outcome;
}

// Copy the fixture tree into a scratch directory. The probe builds indexes and writes
// task records under the project root, and the checked-in fixture must stay clean.
bool copyTree(const QString &source, const QString &target)
{
    if (!QDir().mkpath(target))
        return false;
    const QFileInfoList entries = QDir(source).entryInfoList(
        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo &entry : entries) {
        const QString dest = QDir(target).filePath(entry.fileName());
        if (entry.isDir() ? !copyTree(entry.absoluteFilePath(), dest)
                          : !QFile::copy(entry.absoluteFilePath(), dest))
            return false;
    }
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const QString fixtureSource =
        QDir(QStringLiteral(HANDHAMMER_SOURCE_DIR)
             + QStringLiteral("/verification/index_tools/fixture")).absolutePath();
    // Run against a scratch copy so task records, the symbol index and the full-text
    // database never land in the source tree.
    QTemporaryDir workspace;
    if (!workspace.isValid() || !copyTree(fixtureSource, workspace.path())) {
        qCritical().noquote() << "无法准备 fixture 临时目录:" << workspace.path();
        return 1;
    }
    const QString fixtureRoot = QDir(workspace.path()).absolutePath();
    qInfo().noquote() << "fixture:" << fixtureSource << "-> workspace:" << fixtureRoot;

    // 1. 真实建索引（与界面「添加索引」共用同一套解析逻辑）
    const DirectoryIndexResult built = IndexBuilder::build(fixtureRoot);
    check(built.error.isEmpty(), QStringLiteral("索引构建成功"), QJsonObject{{QStringLiteral("error"), built.error}});
    check(built.files.size() >= 6,
          QStringLiteral("索引文件数 >= 6（实际 %1）").arg(built.files.size()));
    check(built.records.size() >= 8,
          QStringLiteral("索引符号数 >= 8（实际 %1）").arg(built.records.size()));
    if (!built.error.isEmpty() || built.records.isEmpty())
        return 1;

    // 2. 完整记录区落盘/读回：行号、函数体结束行不能丢
    {
        ProjectIndex disk;
        disk.records = built.records;
        disk.files = built.files;
        disk.fileStats = built.fileStats;
        disk.exists = true;
        QString writeError;
        check(IndexBuilder::writeProjectIndex(fixtureRoot, disk, &writeError),
              QStringLiteral("索引落盘成功"),
              QJsonObject{{QStringLiteral("error"), writeError}});
        QString readError;
        const ProjectIndex loaded = IndexBuilder::readProjectIndex(fixtureRoot, &readError);
        check(readError.isEmpty(), QStringLiteral("索引读回成功"),
              QJsonObject{{QStringLiteral("error"), readError}});
        bool found = false;
        for (const KeywordRecord &record : loaded.records) {
            if (record.name != QStringLiteral("square")
                || record.file != QStringLiteral("src/util.cpp"))
                continue;
            found = true;
            check(record.line == 12, QStringLiteral("落盘读回后行号正确"),
                  QJsonObject{{QStringLiteral("line"), record.line}});
            check(record.endLine == 15, QStringLiteral("落盘读回后函数体结束行正确"),
                  QJsonObject{{QStringLiteral("endLine"), record.endLine}});
        }
        check(found, QStringLiteral("落盘读回后仍包含 square 定义"));
        check(!loaded.fileStats.isEmpty(), QStringLiteral("v5 索引含文件 mtime/size 基线"));
        check(loaded.fileStats.size() == built.fileStats.size(),
              QStringLiteral("文件基线条数与构建结果一致（%1）").arg(built.fileStats.size()));
    }

    // 2.5 新鲜度检测：无变化 / 外部修改 / 外部删除 / 旧索引无基线
    {
        QTemporaryDir temp;
        check(temp.isValid(), QStringLiteral("创建新鲜度测试临时目录"));
        QDir root(temp.path());
        auto writeFile = [&](const QString &name, const QByteArray &body) {
            QFile file(root.absoluteFilePath(name));
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            return file.write(body) == body.size();
        };
        check(writeFile(QStringLiteral("a.cpp"), "int alpha() { return 1; }\n"),
              QStringLiteral("写入 a.cpp"));
        check(writeFile(QStringLiteral("b.cpp"), "int beta() { return 2; }\n"),
              QStringLiteral("写入 b.cpp"));

        const DirectoryIndexResult probe = IndexBuilder::build(temp.path());
        check(probe.error.isEmpty() && probe.files.size() >= 2,
              QStringLiteral("临时工程索引构建成功"),
              QJsonObject{{QStringLiteral("error"), probe.error},
                          {QStringLiteral("files"), probe.files.size()}});

        const IndexChanges clean = IndexBuilder::detectChanges(temp.path(), probe.files,
                                                               probe.fileStats);
        check(!clean.hasChanges(), QStringLiteral("无外部变化时检测为空"));

        QFile changed(root.absoluteFilePath(QStringLiteral("a.cpp")));
        check(changed.open(QIODevice::Append), QStringLiteral("以追加方式修改 a.cpp"));
        changed.write("// externally modified\n");
        changed.close();
        const IndexChanges modified = IndexBuilder::detectChanges(temp.path(), probe.files,
                                                                  probe.fileStats);
        check(modified.modified.contains(QStringLiteral("a.cpp")),
              QStringLiteral("外部修改被识别为 modified"), QJsonObject{{QStringLiteral("modified"), modified.modified.size()}});

        check(QFile::remove(root.absoluteFilePath(QStringLiteral("b.cpp"))),
              QStringLiteral("外部删除 b.cpp"));
        const IndexChanges removed = IndexBuilder::detectChanges(temp.path(), probe.files,
                                                                 probe.fileStats);
        check(removed.deleted.contains(QStringLiteral("b.cpp")),
              QStringLiteral("外部删除被识别为 deleted"), QJsonObject{{QStringLiteral("deleted"), removed.deleted.size()}});

        const QHash<QString, FileStat> fresh =
            IndexBuilder::captureFileStats(temp.path(), probe.files);
        const IndexChanges after = IndexBuilder::detectChanges(temp.path(), probe.files, fresh);
        check(!after.hasChanges(), QStringLiteral("补写基线后不再报告滞后"));

        const IndexChanges legacy = IndexBuilder::detectChanges(
            temp.path(), probe.files, QHash<QString, FileStat>());
        check(legacy.baselineMissing, QStringLiteral("旧索引无 #!stat 时返回 baselineMissing"));
    }

    // 2.6 新增文件扫描：整工程与指定目录范围
    {
        QTemporaryDir temp;
        check(temp.isValid(), QStringLiteral("创建新增文件测试临时目录"));
        QDir root(temp.path());
        auto writeFile = [&](const QString &relative, const QByteArray &body) {
            const QFileInfo info(root.absoluteFilePath(relative));
            root.mkpath(info.absolutePath());
            QFile file(info.absoluteFilePath());
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            return file.write(body) == body.size();
        };
        check(writeFile(QStringLiteral("a.cpp"), "int a();\n")
                  && writeFile(QStringLiteral("sub/b.cpp"), "int b();\n"),
              QStringLiteral("写入初始文件 a.cpp / sub/b.cpp"));

        const QStringList known{QStringLiteral("a.cpp")};
        const QStringList all = IndexBuilder::findNewFiles(temp.path(), known);
        check(all == QStringList{QStringLiteral("sub/b.cpp")},
              QStringLiteral("整工程扫描只返回未收录的 sub/b.cpp"),
              QJsonObject{{QStringLiteral("added"), all.join(QLatin1Char(','))}});

        const QStringList scoped = IndexBuilder::findNewFiles(
            temp.path(), known, QStringList{QStringLiteral("sub")});
        check(scoped == QStringList{QStringLiteral("sub/b.cpp")},
              QStringLiteral("按目录范围扫描返回 sub/b.cpp"),
              QJsonObject{{QStringLiteral("added"), scoped.join(QLatin1Char(','))}});

        const QStringList empty = IndexBuilder::findNewFiles(
            temp.path(), QStringList{QStringLiteral("a.cpp"), QStringLiteral("sub/b.cpp")});
        check(empty.isEmpty(), QStringLiteral("已知文件齐全时新增扫描为空"));
    }

    // 快照已经把记录读进内存，索引文件可以立即删除；即使后续断言提前退出也不会弄脏 fixture
    QFile::remove(IndexBuilder::indexPathFor(fixtureRoot));

    auto snapshot = QSharedPointer<CodeIndexSnapshot>::create();
    snapshot->root = fixtureRoot;
    snapshot->records = built.records;
    snapshot->files = built.files;
    for (int i = 0; i < built.records.size(); ++i) {
        const KeywordRecord &record = built.records.at(i);
        snapshot->rowsByName[record.name].append(i);
        snapshot->rowsByFile[record.file].append(i);
    }
    const CodeIndexSnapshotPtr index = snapshot;

    // 语料分层：search_text 仍是「代码 + 文档」全量语料，符号索引 / 引用 / repo map
    // 只吃代码类语言。文档里的同名函数不能被算成引用，也不能产出符号。
    {
        QTemporaryDir layered;
        check(layered.isValid(), QStringLiteral("创建语料分层临时目录"));
        const QDir layeredRoot(layered.path());
        auto writeLayered = [&](const QString &name, const QByteArray &body) {
            QFile file(layeredRoot.filePath(name));
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            return file.write(body) == body.size();
        };
        check(writeLayered(QStringLiteral("code.cpp"),
                           "int shared(int x) { return x + 1; }\n"
                           "int twice(int y) { return shared(y) + shared(y); }\n")
                  && writeLayered(QStringLiteral("notes.md"),
                                  "# Notes\n\nshared is described here twice.\n"),
              QStringLiteral("写入代码与文档语料"));

        const DirectoryIndexResult layeredBuilt = IndexBuilder::build(layered.path());
        check(layeredBuilt.error.isEmpty(), QStringLiteral("分层工程建索引成功"),
              QJsonObject{{QStringLiteral("error"), layeredBuilt.error}});
        check(layeredBuilt.files.contains(QStringLiteral("code.cpp"))
                  && layeredBuilt.files.contains(QStringLiteral("notes.md")),
              QStringLiteral("文本语料清单同时包含代码与文档"),
              QJsonObject{{QStringLiteral("files"), layeredBuilt.files.join(QLatin1Char(','))}});
        check(IndexBuilder::isSymbolIndexableFile(QStringLiteral("code.cpp"))
                  && !IndexBuilder::isSymbolIndexableFile(QStringLiteral("notes.md")),
              QStringLiteral("symbolFilters 只接受代码类语言"));

        bool caughtDocSymbol = false;
        for (const KeywordRecord &record : layeredBuilt.records) {
            if (record.file == QStringLiteral("notes.md")) {
                caughtDocSymbol = true;
                break;
            }
        }
        check(!caughtDocSymbol, QStringLiteral("文档不产出任何符号记录"));

        auto layeredSnapshot = QSharedPointer<CodeIndexSnapshot>::create();
        layeredSnapshot->root = QFileInfo(layered.path()).canonicalFilePath();
        layeredSnapshot->records = layeredBuilt.records;
        layeredSnapshot->files = layeredBuilt.files;
        for (int i = 0; i < layeredBuilt.records.size(); ++i) {
            const KeywordRecord &record = layeredBuilt.records.at(i);
            layeredSnapshot->rowsByName[record.name].append(i);
            layeredSnapshot->rowsByFile[record.file].append(i);
        }

        const QVector<SearchHit> refs = scanReferences(*layeredSnapshot, QStringLiteral("shared"), 50);
        bool docReference = false;
        for (const SearchHit &hit : refs) {
            if (hit.file == QStringLiteral("notes.md"))
                docReference = true;
        }
        check(!docReference, QStringLiteral("find_references 不把文档中的同名文字算作引用"),
              QJsonObject{{QStringLiteral("hits"), refs.size()}});

        const QString map = buildRepoMap(*layeredSnapshot, 2000);
        check(map.contains(QStringLiteral("shared")) && map.contains(QStringLiteral("code.cpp")),
              QStringLiteral("repo map 含代码符号与文件"));
        check(!map.contains(QStringLiteral("notes.md"))
                  && !map.contains(QStringLiteral("Heading")),
              QStringLiteral("repo map 不含文档与文档标题"));
        check(map.contains(QStringLiteral("refs=")),
              QStringLiteral("repo map 带近似引用计数"));
    }

    MockServer server;
    check(server.isListening(), QStringLiteral("mock 服务已启动"));

    // 2. index_summary
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("index_summary"), {});
        QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("index_summary 走通工具链路"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(data.value(QStringLiteral("files")).toInt() >= 6,
              QStringLiteral("index_summary 文件数正确"), data);
        check(data.value(QStringLiteral("symbols")).toInt() >= 8,
              QStringLiteral("index_summary 符号数正确"), data);
        check(QDir::cleanPath(data.value(QStringLiteral("root")).toString())
                  == QDir::cleanPath(fixtureRoot),
              QStringLiteral("index_summary 工程根正确"), data);
    }

    // 3. search_symbol
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("search_symbol"),
                                      QJsonObject{{QStringLiteral("query"), QStringLiteral("parse")},
                                                  {QStringLiteral("limit"), 10}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("search_symbol 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasSymbol(data, QStringLiteral("parseNumber")),
              QStringLiteral("search_symbol 命中 parseNumber"), data);
        check(hasSymbol(data, QStringLiteral("ParseResult")),
              QStringLiteral("search_symbol 命中 ParseResult"), data);
        const QJsonArray symbols = data.value(QStringLiteral("symbols")).toArray();
        check(!symbols.isEmpty()
                  && symbols.first().toObject().value(QStringLiteral("name")).toString()
                         == QStringLiteral("parseNumber"),
              QStringLiteral("search_symbol 精确/前缀匹配排在前面"), data);
        check(data.value(QStringLiteral("total")).toInt() >= 2,
              QStringLiteral("search_symbol total 正确"), data);
    }

    // 4. find_definition
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("find_definition"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("clampValue")}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("find_definition 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        const QJsonArray symbols = data.value(QStringLiteral("symbols")).toArray();
        check(!symbols.isEmpty()
                  && symbols.first().toObject().value(QStringLiteral("file")).toString()
                         == QStringLiteral("src/util.cpp"),
              QStringLiteral("find_definition 实现文件优先"), data);
        check(!symbols.isEmpty()
                  && symbols.first().toObject().value(QStringLiteral("role")).toString()
                         == QStringLiteral("definition"),
              QStringLiteral("find_definition 标记为 definition"), data);
        check(hasSymbol(data, QStringLiteral("clampValue"), QStringLiteral("src/util.h")),
              QStringLiteral("find_definition 同时给出头文件声明"), data);
    }

    // 5. find_references
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("find_references"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("square")},
                                                  {QStringLiteral("limit"), 50}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("find_references 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasReference(data, QStringLiteral("references"), QStringLiteral("src/util.cpp"), 12),
              QStringLiteral("find_references 命中定义"), data);
        check(hasReference(data, QStringLiteral("references"), QStringLiteral("src/util.h"), 5),
              QStringLiteral("find_references 命中声明"), data);
        check(hasReference(data, QStringLiteral("references"), QStringLiteral("src/main.cpp"), 9),
              QStringLiteral("find_references 命中调用点"), data);
        // fixture 里有一行只包含 squared、不包含 square；整词匹配时不应命中它
        const QJsonArray references = data.value(QStringLiteral("references")).toArray();
        check(references.size() == 3,
              QStringLiteral("find_references 只返回 3 处整词命中"), data);
        check(!hasReference(data, QStringLiteral("references"), QStringLiteral("src/main.cpp"), 10),
              QStringLiteral("find_references 不把 squared 当成 square"), data);
    }

    // 6. callers_of
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("callers_of"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("clampValue")},
                                                  {QStringLiteral("limit"), 20}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("callers_of 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasReference(data, QStringLiteral("callers"), QStringLiteral("src/parser.cpp"), 18),
              QStringLiteral("callers_of 定位到调用行"), data);
        bool callerOk = false;
        for (const QJsonValue &value : data.value(QStringLiteral("callers")).toArray()) {
            const QJsonObject item = value.toObject();
            if (item.value(QStringLiteral("file")).toString() == QStringLiteral("src/parser.cpp")
                && item.value(QStringLiteral("caller")).toString() == QStringLiteral("parseNumber"))
                callerOk = true;
        }
        check(callerOk, QStringLiteral("callers_of 反查到调用者 parseNumber"), data);
    }

    // 7. callees_of
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("callees_of"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("parseNumber")},
                                                  {QStringLiteral("limit"), 20}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("callees_of 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        QStringList names;
        for (const QJsonValue &value : data.value(QStringLiteral("callees")).toArray())
            names.append(value.toObject().value(QStringLiteral("name")).toString());
        check(names.contains(QStringLiteral("clampValue")),
              QStringLiteral("callees_of 找到 clampValue"), data);
        check(names.contains(QStringLiteral("isDigitChar")),
              QStringLiteral("callees_of 找到 isDigitChar"), data);
        check(!names.contains(QStringLiteral("parseNumber")),
              QStringLiteral("callees_of 排除自身"), data);
    }

    // 8. file_outline（C++）
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("file_outline"),
                                      QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("file_outline 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        const QStringList names = symbolNames(data);
        check(names.size() == 2 && names.at(0) == QStringLiteral("clampValue")
                  && names.at(1) == QStringLiteral("square"),
              QStringLiteral("file_outline 按行号列出两个函数"), data);
    }

    // 9. symbol_context
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("symbol_context"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("square")}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("symbol_context 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(data.value(QStringLiteral("definition")).toObject()
                      .value(QStringLiteral("file")).toString()
                  == QStringLiteral("src/util.cpp"),
              QStringLiteral("symbol_context 定义位置正确"), data);
        check(data.value(QStringLiteral("code")).toString()
                  .contains(QStringLiteral("return value * value;")),
              QStringLiteral("symbol_context 返回函数体源码"), data);
        check(hasReference(data, QStringLiteral("callers"), QStringLiteral("src/main.cpp"), 9),
              QStringLiteral("symbol_context 附带调用点"), data);
    }

    // 9b. symbol_context 不越过函数体结束行读入下一个函数
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("symbol_context"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("clampValue")}});
        const QJsonObject data = outcome.data;
        const QString code = data.value(QStringLiteral("code")).toString();
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("symbol_context(clampValue) 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(code.contains(QStringLiteral("return value;")),
              QStringLiteral("symbol_context(clampValue) 返回函数体"), data);
        check(!code.contains(QStringLiteral("return value * value;")),
              QStringLiteral("symbol_context(clampValue) 不读入下一个函数"), data);
    }

    // 9c. 命中行落在函数之外（函数之间的注释）时，不能归到上一个函数
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("callers_of"),
                                      QJsonObject{{QStringLiteral("name"), QStringLiteral("clampValue")},
                                                  {QStringLiteral("limit"), 50}});
        const QJsonObject data = outcome.data;
        bool foundCommentHit = false;
        for (const QJsonValue &value : data.value(QStringLiteral("callers")).toArray()) {
            const QJsonObject item = value.toObject();
            if (item.value(QStringLiteral("file")).toString() != QStringLiteral("src/parser.cpp")
                || item.value(QStringLiteral("line")).toInt() != 23)
                continue;
            foundCommentHit = true;
            check(item.value(QStringLiteral("caller")).toString() != QStringLiteral("parseNumber"),
                  QStringLiteral("函数之外的命中不被归到上一个函数"), data);
        }
        check(foundCommentHit, QStringLiteral("callers_of 返回函数之外的命中"), data);
    }

    // 10. file_outline（Python，验证非 C++ 的轻量索引同样可用）
    {
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("file_outline"),
                                      QJsonObject{{QStringLiteral("path"), QStringLiteral("scripts/report.py")}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult, QStringLiteral("file_outline(Python) 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasSymbol(data, QStringLiteral("summarize")),
              QStringLiteral("file_outline(Python) 找到函数 summarize"), data);
        check(hasSymbol(data, QStringLiteral("Report")),
              QStringLiteral("file_outline(Python) 找到类 Report"), data);
    }

    // 11. 中文提示 + 驼峰工具名 + 中文参数键：应归一化到 search_symbol
    {
        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("SearchSymbol"),
            QJsonObject{{QStringLiteral("关键词"), QStringLiteral("parse")},
                        {QStringLiteral("limit"), 10}},
            QStringLiteral("请搜索一下工程里名字包含 parse 的符号"));
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("中文提示 + 驼峰工具名 + 中文参数键走通"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasSymbol(data, QStringLiteral("parseNumber")),
              QStringLiteral("归一化后正确执行 search_symbol"), data);
    }

    // 12. 全大写工具名 + 中文符号键：应归一化到 find_definition
    {
        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("FIND_DEFINITION"),
            QJsonObject{{QStringLiteral("符号"), QStringLiteral("clampValue")}},
            QStringLiteral("clampValue 定义在哪个文件？"));
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("全大写工具名 + 中文参数键走通"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        const QJsonArray symbols = data.value(QStringLiteral("symbols")).toArray();
        check(!symbols.isEmpty()
                  && symbols.first().toObject().value(QStringLiteral("file")).toString()
                         == QStringLiteral("src/util.cpp"),
              QStringLiteral("归一化后正确执行 find_definition"), data);
    }

    // 13. 连字符工具名 + 中文路径键 + 中文引号包裹的值：应归一化到 file_outline
    {
        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("file-outline"),
            QJsonObject{{QStringLiteral("File"), QStringLiteral("“src/util.cpp”")}},
            QStringLiteral("列出 src/util.cpp 里的符号"));
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("连字符工具名 + 中文引号路径走通"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        const QStringList names = symbolNames(data);
        check(names.size() == 2 && names.at(0) == QStringLiteral("clampValue")
                  && names.at(1) == QStringLiteral("square"),
              QStringLiteral("引号剥离后正确执行 file_outline"), data);
    }

    // 14. 完全无法识别的工具名：返回可用工具清单，便于模型自我纠正
    {
        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("搜索符号"),
            QJsonObject{{QStringLiteral("query"), QStringLiteral("parse")}},
            QStringLiteral("搜索包含 parse 的符号"));
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("未知工具名仍能返回结构化错误"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(data.value(QStringLiteral("error")).toString()
                  .contains(QStringLiteral("unknown tool")),
              QStringLiteral("未知工具名返回 unknown tool"), data);
        bool hintOk = false;
        for (const QJsonValue &value : data.value(QStringLiteral("available_tools")).toArray()) {
            if (value.toString() == QStringLiteral("search_symbol"))
                hintOk = true;
        }
        check(hintOk, QStringLiteral("未知工具名附带 available_tools 清单"), data);
    }

    // 15. search_text：整词匹配、子目录限定、路径越界与 limit/truncated
    {
        // 整词：命中 square 本身，不命中 squared
        CaseOutcome outcome = runCase(fixtureRoot, index, server,
                                      QStringLiteral("search_text"),
                                      QJsonObject{{QStringLiteral("pattern"), QStringLiteral("square")},
                                                  {QStringLiteral("whole_word"), true},
                                                  {QStringLiteral("limit"), 20}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("search_text 走通工具链路"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasReference(data, QStringLiteral("matches"), QStringLiteral("src/util.h"), 5),
              QStringLiteral("search_text 命中头文件声明"), data);
        check(hasReference(data, QStringLiteral("matches"), QStringLiteral("src/util.cpp"), 12),
              QStringLiteral("search_text 命中实现"), data);
        check(hasReference(data, QStringLiteral("matches"), QStringLiteral("src/main.cpp"), 9),
              QStringLiteral("search_text 命中调用点"), data);
        check(!hasReference(data, QStringLiteral("matches"), QStringLiteral("src/main.cpp"), 10),
              QStringLiteral("search_text 整词不把 squared 当成 square"), data);

        // 子目录限定：只返回 scripts 下的命中
        CaseOutcome scoped = runCase(
            fixtureRoot, index, server, QStringLiteral("search_text"),
            QJsonObject{{QStringLiteral("pattern"), QStringLiteral("def")},
                        {QStringLiteral("path"), QStringLiteral("scripts")},
                        {QStringLiteral("limit"), 20}});
        const QJsonObject scopedData = scoped.data;
        const QJsonArray scopedMatches = scopedData.value(QStringLiteral("matches")).toArray();
        check(scoped.completed && scoped.gotToolResult && !scopedMatches.isEmpty(),
              QStringLiteral("search_text 子目录限定调用成功"),
              QJsonObject{{QStringLiteral("error"), scoped.error}});
        bool onlyScripts = true;
        for (const QJsonValue &value : scopedMatches) {
            if (!value.toObject().value(QStringLiteral("file")).toString()
                     .startsWith(QStringLiteral("scripts/")))
                onlyScripts = false;
        }
        check(onlyScripts, QStringLiteral("search_text 只返回限定目录内的命中"), scopedData);

        // 路径越界：指向工程根的上级目录（真实存在）必须被拒绝
        CaseOutcome escape = runCase(
            fixtureRoot, index, server, QStringLiteral("search_text"),
            QJsonObject{{QStringLiteral("pattern"), QStringLiteral("square")},
                        {QStringLiteral("path"), QStringLiteral("../..")}});
        check(escape.completed && escape.gotToolResult,
              QStringLiteral("search_text 越界路径仍走通工具链路"),
              QJsonObject{{QStringLiteral("error"), escape.error}});
        check(escape.data.value(QStringLiteral("error")).toString()
                  == QStringLiteral("path is outside the project"),
              QStringLiteral("search_text 拒绝工程外路径"), escape.data);

        // limit：命中数截断到上限，并标记还有更多
        CaseOutcome capped = runCase(
            fixtureRoot, index, server, QStringLiteral("search_text"),
            QJsonObject{{QStringLiteral("pattern"), QStringLiteral("value")},
                        {QStringLiteral("limit"), 2}});
        const QJsonObject cappedData = capped.data;
        check(capped.completed && capped.gotToolResult,
              QStringLiteral("search_text limit 调用成功"),
              QJsonObject{{QStringLiteral("error"), capped.error}});
        check(cappedData.value(QStringLiteral("count")).toInt() == 2,
              QStringLiteral("search_text 命中数被 limit 截断"), cappedData);
        check(cappedData.value(QStringLiteral("truncated")).toBool(),
              QStringLiteral("search_text 截断时标记 truncated"), cappedData);
    }

    // 15b. read_file ranges：相邻/重叠区间合并后分段返回
    {
        const QJsonArray ranges{QJsonArray{1, 2}, QJsonArray{2, 4}, QJsonArray{10, 12}};
        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("read_file"),
            QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                        {QStringLiteral("ranges"), ranges}});
        const QJsonObject data = outcome.data;
        const QJsonArray segments = data.value(QStringLiteral("segments")).toArray();
        check(outcome.completed && outcome.gotToolResult && segments.size() == 2,
              QStringLiteral("read_file ranges 合并相邻区间后返回 2 段"), data);
        if (segments.size() == 2) {
            const QJsonObject first = segments.at(0).toObject();
            check(first.value(QStringLiteral("start_line")).toInt() == 1
                      && first.value(QStringLiteral("end_line")).toInt() == 4,
                  QStringLiteral("read_file ranges 把 [1,2]+[2,4] 合并为 1-4"), first);
            check(first.value(QStringLiteral("content")).toString().contains(
                      QStringLiteral("int clampValue")),
                  QStringLiteral("read_file ranges 第一段包含目标行"), first);
            const QJsonObject second = segments.at(1).toObject();
            check(second.value(QStringLiteral("start_line")).toInt() == 10
                      && second.value(QStringLiteral("content")).toString().contains(
                          QStringLiteral("int square")),
                  QStringLiteral("read_file ranges 第二段包含目标行"), second);
        }
        check(data.value(QStringLiteral("total_lines")).toInt() == 15,
              QStringLiteral("read_file ranges 返回 total_lines"), data);
    }

    // 15b-2. 部分重叠的重复读：已覆盖 ≥80% 时只补发缺口，而不是整段重发
    {
        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{1, 8}}}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{3, 9}}}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{5, 15}}}}},
        };
        SequenceOutcome outcome =
            runSequence(fixtureRoot, index, server, calls, QString());
        check(outcome.completed && outcome.error.isEmpty() && outcome.results.size() == 3,
              QStringLiteral("部分重叠读：三次读取都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 3) {
            const QJsonObject partial = outcome.results.at(1);
            const QJsonArray alreadyRead = partial.value(QStringLiteral("already_read")).toArray();
            check(!alreadyRead.isEmpty(),
                  QStringLiteral("部分重叠读：回报已读区间 already_read"), partial);
            const QJsonArray segments = partial.value(QStringLiteral("segments")).toArray();
            check(segments.size() == 1,
                  QStringLiteral("部分重叠读：只返回 1 段缺口"), partial);
            if (segments.size() == 1) {
                const QJsonObject gap = segments.at(0).toObject();
                const QString content = gap.value(QStringLiteral("content")).toString();
                check(gap.value(QStringLiteral("start_line")).toInt() == 9
                          && gap.value(QStringLiteral("end_line")).toInt() == 9,
                      QStringLiteral("部分重叠读：缺口为第 9 行"), gap);
                check(content.contains(QStringLiteral("return value")),
                      QStringLiteral("部分重叠读：缺口内容正确"), gap);
                check(!content.contains(QStringLiteral("int clampValue")),
                      QStringLiteral("部分重叠读：已读正文不再重发"), gap);
            }

            // 覆盖率不足 80% 时不能只补缺口，否则模型会拿不到大部分正文
            const QJsonObject fresh = outcome.results.at(2);
            check(!fresh.contains(QStringLiteral("already_read")),
                  QStringLiteral("低重叠读：不省略正文"), fresh);
            const QJsonArray freshSegments = fresh.value(QStringLiteral("segments")).toArray();
            const QString freshContent = freshSegments.isEmpty()
                ? QString()
                : freshSegments.at(0).toObject().value(QStringLiteral("content")).toString();
            check(freshContent.contains(QStringLiteral("int square")),
                  QStringLiteral("低重叠读：返回完整请求区间"), fresh);
        }
    }

    // 15b-3. 相同调用的抑制：同 tool + 同参数第二次只回短指针，不重复执行/重发正文
    {
        const QJsonObject args{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                               {QStringLiteral("ranges"), QJsonArray{QJsonArray{1, 4}}}};
        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"), args},
            {QStringLiteral("read_file"), args},
        };
        SequenceOutcome outcome = runSequence(fixtureRoot, index, server, calls, QString());
        check(outcome.completed && outcome.error.isEmpty() && outcome.results.size() == 2,
              QStringLiteral("相同调用：两次读取都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 2) {
            const QJsonObject first = outcome.results.at(0);
            const QJsonArray firstSegments = first.value(QStringLiteral("segments")).toArray();
            check(!firstSegments.isEmpty()
                      && firstSegments.at(0).toObject()
                             .value(QStringLiteral("content"))
                             .toString()
                             .contains(QStringLiteral("int clampValue")),
                  QStringLiteral("相同调用：首次正常返回正文"), first);

            const QJsonObject second = outcome.results.at(1);
            check(second.value(QStringLiteral("repeated_call")).toBool(),
                  QStringLiteral("相同调用：第二次返回重复短指针"), second);
            check(!second.value(QStringLiteral("same_as_call_id")).toString().isEmpty(),
                  QStringLiteral("相同调用：短指针带上首次 call id"), second);
            check(second.value(QStringLiteral("segments")).toArray().isEmpty(),
                  QStringLiteral("相同调用：第二次不再重发正文"), second);
        }
    }

    // 15b-4. limit 是软下限：limit=2 也应返回整页（至少 400 行），分页仍可续读
    {
        QTemporaryDir pageDir;
        check(pageDir.isValid(), QStringLiteral("创建分页临时目录"));
        QFile pageFile(QDir(pageDir.path()).filePath(QStringLiteral("page.txt")));
        const bool wrote = pageFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
        if (wrote) {
            for (int i = 1; i <= 500; ++i)
                pageFile.write(QStringLiteral("line %1\n").arg(i).toUtf8());
            pageFile.close();
        }
        check(wrote, QStringLiteral("写入 500 行分页文件"));

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("page.txt")},
                         {QStringLiteral("offset"), 1},
                         {QStringLiteral("limit"), 2}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("page.txt")},
                         {QStringLiteral("offset"), 401},
                         {QStringLiteral("limit"), 2}}},
        };
        SequenceOutcome outcome = runSequence(pageDir.path(), CodeIndexSnapshotPtr(), server, calls,
                                              QString());
        check(outcome.completed && outcome.results.size() == 2,
              QStringLiteral("分页截断：两次读取都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 2) {
            const QJsonObject page = outcome.results.at(0);
            check(page.value(QStringLiteral("truncated")).toBool()
                      && page.value(QStringLiteral("truncated_by")).toString()
                             == QStringLiteral("limit"),
                  QStringLiteral("软下限：read_file 在满页时标明受 limit 截断"), page);
            check(page.value(QStringLiteral("start_line")).toInt() == 1
                      && page.value(QStringLiteral("end_line")).toInt() == 400
                      && page.value(QStringLiteral("next_offset")).toInt() == 401
                      && page.value(QStringLiteral("remaining_lines")).toInt() == 100,
                  QStringLiteral("软下限：limit=2 仍返回 400 行并给出续读位置"), page);

            const QJsonObject tail = outcome.results.at(1);
            check(!tail.value(QStringLiteral("truncated")).toBool()
                      && tail.value(QStringLiteral("start_line")).toInt() == 401
                      && tail.value(QStringLiteral("end_line")).toInt() == 500,
                  QStringLiteral("软下限：offset=401 取回剩余 100 行"), tail);
        }
    }

    // 15b-4b. 大文件（>256 KiB）显式 limit：不再被 400 行软下限放大成双倍结果
    {
        QTemporaryDir bigDir;
        check(bigDir.isValid(), QStringLiteral("创建大文件临时目录"));
        QFile bigFile(QDir(bigDir.path()).filePath(QStringLiteral("build.log")));
        const bool opened =
            bigFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
        if (opened) {
            const QByteArray payload(200, 'x');
            for (int i = 1; i <= 2000; ++i)
                bigFile.write(payload + " line " + QByteArray::number(i) + "\n");
            bigFile.close();
        }
        check(opened && QFileInfo(bigFile).size() > 256 * 1024,
              QStringLiteral("写入超过 256 KiB 的日志文件"));

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("build.log")},
                         {QStringLiteral("offset"), 1},
                         {QStringLiteral("limit"), 200}}},
        };
        SequenceOutcome outcome =
            runSequence(bigDir.path(), CodeIndexSnapshotPtr(), server, calls, QString());
        check(outcome.completed && outcome.results.size() == 1,
              QStringLiteral("大文件 limit=200 读取完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        if (outcome.results.size() == 1) {
            const QJsonObject page = outcome.results.at(0);
            const QJsonObject summary{
                {QStringLiteral("start_line"), page.value(QStringLiteral("start_line"))},
                {QStringLiteral("end_line"), page.value(QStringLiteral("end_line"))},
                {QStringLiteral("total_lines"), page.value(QStringLiteral("total_lines"))},
                {QStringLiteral("truncated_by"), page.value(QStringLiteral("truncated_by"))}};
            check(page.value(QStringLiteral("end_line")).toInt() == 200
                      && page.value(QStringLiteral("total_lines")).toInt() == 2000,
                  QStringLiteral("大文件：limit=200 只返回 200 行"), summary);
            check(page.value(QStringLiteral("truncated_by")).toString()
                      == QStringLiteral("limit"),
                  QStringLiteral("大文件：标明受 limit 截断"), summary);
        }
    }

    // 15b-4b2. 单行超过 48 KiB 页上限：返回行内前缀 + line_byte_offset 续读游标
    {
        QTemporaryDir longDir;
        check(longDir.isValid(), QStringLiteral("创建超长行临时目录"));
        QFile longFile(QDir(longDir.path()).filePath(QStringLiteral("one_line.txt")));
        const bool opened = longFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
        const int kLineBytes = 120 * 1024;
        if (opened) {
            longFile.write(QByteArray(kLineBytes, 'y'));
            longFile.close();
        }
        check(opened, QStringLiteral("写入单行 120 KiB 文件"));

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("one_line.txt")},
                         {QStringLiteral("offset"), 1}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("one_line.txt")},
                         {QStringLiteral("offset"), 1},
                         {QStringLiteral("line_byte_offset"), 49152},
                         {QStringLiteral("force"), true},
                         {QStringLiteral("reason"), QStringLiteral("probe: continue long line")}}},
        };
        SequenceOutcome outcome =
            runSequence(longDir.path(), CodeIndexSnapshotPtr(), server, calls, QString());
        check(outcome.completed && outcome.results.size() == 2,
              QStringLiteral("超长行：两次读取都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 2) {
            const QJsonObject head = outcome.results.at(0);
            const int nextByte = head.value(QStringLiteral("next_line_byte_offset")).toInt();
            const int remaining = head.value(QStringLiteral("remaining_line_bytes")).toInt();
            check(head.value(QStringLiteral("start_line")).toInt() == 1
                      && head.value(QStringLiteral("end_line")).toInt() == 1,
                  QStringLiteral("超长行：首页仍覆盖第 1 行"), head);
            check(nextByte > 0 && nextByte < kLineBytes && remaining > 0
                      && nextByte + remaining == kLineBytes,
                  QStringLiteral("超长行：给出 line_byte_offset 续读游标且字节可衔接"),
                  QJsonObject{{QStringLiteral("next_line_byte_offset"), nextByte},
                              {QStringLiteral("remaining_line_bytes"), remaining}});

            const QJsonObject tail = outcome.results.at(1);
            const QString tailContent = tail.value(QStringLiteral("content")).toString();
            // 续读仍受页字节预算约束：一次最多返回 48 KiB，剩余部分继续推进游标。
            const int expectedTail = qMin(remaining, 48 * 1024);
            check(tail.value(QStringLiteral("start_line")).toInt() == 1
                      && !tailContent.isEmpty()
                      && tailContent.size() == expectedTail,
                  QStringLiteral("超长行：line_byte_offset 续读拿到后续字节"),
                  QJsonObject{{QStringLiteral("bytes"), tailContent.size()},
                              {QStringLiteral("expected"), expectedTail}});
            check(tail.value(QStringLiteral("next_line_byte_offset")).isUndefined()
                      || tail.value(QStringLiteral("next_line_byte_offset")).toInt() > nextByte,
                  QStringLiteral("超长行：续读后游标前进"), tail);
        }
    }

    // 15b-4c. search_text 显式指向索引排除目录（build/）时仍应扫描该子树
    {
        const QString buildDir = QDir(fixtureRoot).filePath(QStringLiteral("build"));
        const QString probeFile =
            QDir(buildDir).filePath(QStringLiteral("probe_jack.mk"));
        QDir().mkpath(buildDir);
        QFile mk(probeFile);
        const bool opened = mk.open(QIODevice::WriteOnly | QIODevice::Truncate);
        if (opened) {
            mk.write("JACK_ADMIN_PROBE := 1\n");
            mk.close();
        }
        check(opened, QStringLiteral("写入 build/ 下的显式范围文件"));

        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("search_text"),
            QJsonObject{{QStringLiteral("pattern"), QStringLiteral("JACK_ADMIN_PROBE")},
                        {QStringLiteral("path"), QStringLiteral("build")}});
        const QJsonObject data = outcome.data;
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("search_text 显式 build/ 调用成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasReference(data, QStringLiteral("matches"),
                           QStringLiteral("build/probe_jack.mk"), 1),
              QStringLiteral("search_text 能搜索被索引排除的显式目录"), data);
        check(data.value(QStringLiteral("note")).toString().contains(
                  QStringLiteral("scanned directly")),
              QStringLiteral("search_text 说明显式目录已直接扫描"), data);

        QFile::remove(probeFile);
        QDir().rmdir(buildDir);
    }

    // 15b-5. search_text 分页：报 next_offset，并能用 offset 接着取
    {
        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("search_text"),
             QJsonObject{{QStringLiteral("pattern"), QStringLiteral("value")},
                         {QStringLiteral("limit"), 2}}},
            {QStringLiteral("search_text"),
             QJsonObject{{QStringLiteral("pattern"), QStringLiteral("value")},
                         {QStringLiteral("limit"), 2},
                         {QStringLiteral("offset"), 2}}},
        };
        SequenceOutcome outcome = runSequence(fixtureRoot, index, server, calls, QString());
        check(outcome.completed && outcome.results.size() == 2,
              QStringLiteral("分页截断：两次检索都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 2) {
            const QJsonObject firstSearch = outcome.results.at(0);
            check(firstSearch.value(QStringLiteral("count")).toInt() == 2
                      && firstSearch.value(QStringLiteral("truncated")).toBool()
                      && firstSearch.value(QStringLiteral("next_offset")).toInt() == 2,
                  QStringLiteral("分页截断：search_text 给出 next_offset"), firstSearch);

            const QJsonObject secondSearch = outcome.results.at(1);
            check(secondSearch.value(QStringLiteral("offset")).toInt() == 2,
                  QStringLiteral("分页截断：search_text 接受 offset"), secondSearch);
            const QJsonArray firstMatches = firstSearch.value(QStringLiteral("matches")).toArray();
            const QJsonArray secondMatches = secondSearch.value(QStringLiteral("matches")).toArray();
            const auto hitKey = [](const QJsonArray &arr) {
                if (arr.isEmpty())
                    return QString();
                const QJsonObject o = arr.at(0).toObject();
                return o.value(QStringLiteral("file")).toString() + QLatin1Char(':')
                    + QString::number(o.value(QStringLiteral("line")).toInt());
            };
            check(!firstMatches.isEmpty() && !secondMatches.isEmpty()
                      && hitKey(firstMatches) != hitKey(secondMatches),
                  QStringLiteral("分页截断：offset 后取到不同的命中"), secondSearch);
        }
    }

    // 15b-6. 同一文件的三段 ranges 读不是「整文件重复读」，不得触发收敛提示
    {
        QTemporaryDir rangesDir;
        check(rangesDir.isValid(), QStringLiteral("创建 ranges 分段临时目录"));
        QFile rangesFile(QDir(rangesDir.path()).filePath(QStringLiteral("ranges.txt")));
        const bool wrote = rangesFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
        if (wrote) {
            for (int i = 1; i <= 60; ++i)
                rangesFile.write(QStringLiteral("row %1\n").arg(i).toUtf8());
            rangesFile.close();
        }
        check(wrote, QStringLiteral("写入 60 行 ranges 文件"));

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("ranges.txt")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{1, 10}}}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("ranges.txt")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{21, 30}}}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("ranges.txt")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{41, 50}}}}},
        };
        SequenceOutcome outcome =
            runSequence(rangesDir.path(), CodeIndexSnapshotPtr(), server, calls, QString());
        check(outcome.completed && outcome.results.size() == 3,
              QStringLiteral("ranges 分段读：三次调用都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        bool repeatNotice = false;
        for (const QString &text : outcome.statuses) {
            if (text.contains(QStringLiteral("Repeated reads")))
                repeatNotice = true;
        }
        check(!repeatNotice,
              QStringLiteral("ranges 分段读不误触发重复读取收敛"),
              QJsonObject{{QStringLiteral("statuses"), outcome.statuses.join(QLatin1Char('|'))}});
    }

    // 15b-7. 老化丢弃后的重读计入 refetch_bytes / refetch_rounds
    {
        QTemporaryDir refetchDir;
        check(refetchDir.isValid(), QStringLiteral("创建老化重取临时目录"));
        QFile bigFile(QDir(refetchDir.path()).filePath(QStringLiteral("big.txt")));
        const bool wrote = bigFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
        if (wrote) {
            for (int i = 1; i <= 300; ++i) {
                bigFile.write(QStringLiteral("line %1 %2\n")
                                  .arg(i)
                                  .arg(QStringLiteral("abcdefghijklmnopqrstuvwxyz"))
                                  .toUtf8());
            }
            bigFile.close();
        }
        check(wrote, QStringLiteral("写入 300 行大文件"));

        // 读取 → 两轮空转（把首读挤出轮龄窗口）→ 用 ranges 读回同一段
        // （避开整文件缓存的别名键，确保真的执行读取路径）
        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("big.txt")}}},
            {QStringLiteral("list_files"),
             QJsonObject{{QStringLiteral("pattern"), QStringLiteral("*.txt")}}},
            {QStringLiteral("list_files"),
             QJsonObject{{QStringLiteral("pattern"), QStringLiteral("*.txt")}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("big.txt")},
                         {QStringLiteral("ranges"), QJsonArray{QJsonArray{1, 300}}}}},
        };
        SequenceOutcome outcome =
            runSequence(refetchDir.path(), CodeIndexSnapshotPtr(), server, calls, QString());
        check(outcome.completed && outcome.results.size() == 4,
              QStringLiteral("老化重取：四次调用都完成"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 4) {
            check(outcome.stats.refetchBytes > 0,
                  QStringLiteral("老化重取：重读字节计入 refetch_bytes（= %1）")
                      .arg(outcome.stats.refetchBytes));
            check(outcome.stats.refetchRounds == 1,
                  QStringLiteral("老化重取：同一轮只计一次 refetch_rounds（= %1）")
                      .arg(outcome.stats.refetchRounds));
            check(outcome.stats.totalBytes >= outcome.stats.refetchBytes,
                  QStringLiteral("老化重取：refetch 是 totalBytes 的子集"));
        }
    }

    // 15c. 显式 glob 的后缀不在文本索引时，目录检索回退磁盘扫描
    {
        QTemporaryDir temp;
        check(temp.isValid(), QStringLiteral("创建未索引后缀临时目录"));
        QDir dir(temp.path());
        auto writeFile = [&](const QString &name, const QByteArray &body) {
            QFile file(dir.filePath(name));
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            return file.write(body) == body.size();
        };
        check(writeFile(QStringLiteral("trace.log"), "needle_in_log\n")
                  && writeFile(QStringLiteral("notes.txt"), "hello\n"),
              QStringLiteral("写入 .log 与 .txt 语料"));
        const DirectoryIndexResult builtTemp = IndexBuilder::build(temp.path());
        check(!builtTemp.files.contains(QStringLiteral("trace.log"))
                  && builtTemp.files.contains(QStringLiteral("notes.txt")),
              QStringLiteral(".log 不在文本索引、.txt 在索引"),
              QJsonObject{{QStringLiteral("files"), builtTemp.files.join(QLatin1Char(','))}});

        auto tempSnapshot = QSharedPointer<CodeIndexSnapshot>::create();
        tempSnapshot->root = dir.canonicalPath();
        tempSnapshot->files = builtTemp.files;
        CaseOutcome outcome = runCase(
            dir.canonicalPath(), tempSnapshot, server, QStringLiteral("search_text"),
            QJsonObject{{QStringLiteral("pattern"), QStringLiteral("needle_in_log")},
                        {QStringLiteral("glob"), QStringLiteral("*.log")}});
        check(outcome.completed && outcome.data.value(QStringLiteral("count")).toInt() == 1,
              QStringLiteral("search_text 对未索引后缀回退磁盘扫描"), outcome.data);
        check(outcome.data.value(QStringLiteral("files_scanned")).toInt() == 1,
              QStringLiteral("search_text 回退扫描的文件数正确"), outcome.data);
    }

    // 15d. 指定 path 的零结果也要给提示（此前被 sub.isEmpty() 拦掉）
    {
        CaseOutcome outcome = runCase(
            fixtureRoot, index, server, QStringLiteral("search_text"),
            QJsonObject{{QStringLiteral("pattern"), QStringLiteral("absent_token")},
                        {QStringLiteral("path"), QStringLiteral("scripts")},
                        {QStringLiteral("glob"), QStringLiteral("*.log")}});
        check(outcome.completed && outcome.data.value(QStringLiteral("count")).toInt() == 0,
              QStringLiteral("search_text 指定 path 的零结果调用成功"), outcome.data);
        check(outcome.data.value(QStringLiteral("hint")).toString().contains(
                  QStringLiteral("glob")),
              QStringLiteral("search_text 指定 path 时零结果仍给 glob 提示"), outcome.data);
    }

    // 15e. KiCad 文本后缀纳入索引（原会话里 .kicad_pcb 目录+glob 搜不到）
    check(IndexBuilder::textFilters().contains(QStringLiteral("*.kicad_pcb"))
              && IndexBuilder::textFilters().contains(QStringLiteral("*.kicad_sch")),
          QStringLiteral("KiCad 文本后缀纳入 textFilters"));

    // 16. 暂存补丁的读侧一致性 + 执行侧拒绝 + 一次性提交（§2.6-1 / §2.6-3）
    {
        const QString fixtureFile = QDir(fixtureRoot).filePath(QStringLiteral("src/util.cpp"));
        QFile disk(fixtureFile);
        check(disk.open(QIODevice::ReadOnly), QStringLiteral("读取 fixture 磁盘内容"));
        const QString onDiskBefore = QString::fromUtf8(disk.readAll());
        disk.close();

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("apply_patch"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("old_text"), QStringLiteral("    return value;\n}")},
                         {QStringLiteral("new_text"), QStringLiteral("    return value + 1;\n}")}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")}}},
            {QStringLiteral("search_text"),
             QJsonObject{{QStringLiteral("pattern"), QStringLiteral("return value + 1")}}},
            {QStringLiteral("symbol_context"),
             QJsonObject{{QStringLiteral("name"), QStringLiteral("clampValue")}}},
            {QStringLiteral("index_summary"), QJsonObject()},
            {QStringLiteral("run_build"), QJsonObject()}};

        const SequenceOutcome outcome = runSequence(fixtureRoot, index, server, calls);
        check(outcome.completed && outcome.error.isEmpty() && outcome.results.size() == 6,
              QStringLiteral("暂存序列完整执行 6 轮工具"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 6) {
            const QJsonObject patch = outcome.results.at(0);
            check(patch.value(QStringLiteral("applied")).toBool(),
                  QStringLiteral("apply_patch 暂存成功"), patch);

            const QJsonObject read = outcome.results.at(1);
            check(read.value(QStringLiteral("source")).toString() == QStringLiteral("staged"),
                  QStringLiteral("read_file 内容源为暂存补丁"), read);
            check(read.value(QStringLiteral("pending")).toBool(),
                  QStringLiteral("read_file 标记 pending"), read);
            check(read.value(QStringLiteral("content")).toString().contains(
                      QStringLiteral("return value + 1;")),
                  QStringLiteral("read_file 读到暂存后的内容"), read);

            const QJsonObject search = outcome.results.at(2);
            check(search.value(QStringLiteral("count")).toInt() >= 1,
                  QStringLiteral("search_text 命中暂存内容"), search);
            check(search.value(QStringLiteral("pending")).toBool(),
                  QStringLiteral("search_text 标记 pending"), search);

            const QJsonObject symbol = outcome.results.at(3);
            check(symbol.value(QStringLiteral("code")).toString().contains(
                      QStringLiteral("return value + 1;")),
                  QStringLiteral("symbol_context 函数体来自暂存内容"), symbol);
            check(symbol.value(QStringLiteral("index_stale")).toBool(),
                  QStringLiteral("symbol_context 标记 index_stale"), symbol);

            const QJsonObject summary = outcome.results.at(4);
            check(summary.value(QStringLiteral("index_stale")).toBool(),
                  QStringLiteral("index_summary 标记 index_stale"), summary);

            const QJsonObject build = outcome.results.at(5);
            const QString buildError = build.value(QStringLiteral("error")).toString();
            check(buildError.contains(QStringLiteral("staged"))
                      && buildError.contains(QStringLiteral("start the build again")),
                  QStringLiteral("run_build 因未落盘暂存被拒绝"), build);
            check(buildError.contains(QStringLiteral("commit_edits")),
                  QStringLiteral("run_build 拒绝文案指向 commit_edits"), build);
        }

        check(outcome.proposals.size() == 1
                  && outcome.proposals.value(0).path == QStringLiteral("src/util.cpp")
                  && outcome.proposals.value(0).content.contains(QStringLiteral("return value + 1;")),
              QStringLiteral("回答结束时一次性提交一个暂存文件"),
              QJsonObject{{QStringLiteral("proposals"), outcome.proposals.size()}});

        QFile after(fixtureFile);
        check(after.open(QIODevice::ReadOnly), QStringLiteral("复查 fixture 磁盘内容"));
        const QString onDiskAfter = QString::fromUtf8(after.readAll());
        after.close();
        check(onDiskAfter == onDiskBefore,
              QStringLiteral("暂存与提交信号都不会直接写磁盘"));
    }

    // 17. 截断丢弃暂存（§2.6-2）
    {
        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("apply_patch"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("old_text"), QStringLiteral("    return value;\n}")},
                         {QStringLiteral("new_text"), QStringLiteral("    return value + 2;\n}")}}}};
        const SequenceOutcome outcome =
            runSequence(fixtureRoot, index, server, calls, QStringLiteral("length"));

        check(outcome.completed && outcome.error.isEmpty() && outcome.results.size() == 1,
              QStringLiteral("截断场景只执行了一轮暂存"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        check(outcome.results.value(0).value(QStringLiteral("applied")).toBool(),
              QStringLiteral("截断前补丁已暂存"), outcome.results.value(0));
        check(outcome.proposals.isEmpty(),
              QStringLiteral("截断后不提交暂存补丁"),
              QJsonObject{{QStringLiteral("proposals"), outcome.proposals.size()}});
        bool discarded = false;
        for (const QString &notice : outcome.notices) {
            if (notice.contains(QStringLiteral("truncated"))
                && notice.contains(QStringLiteral("discarded")))
                discarded = true;
        }
        check(discarded, QStringLiteral("截断时明确提示暂存已被丢弃"),
              QJsonObject{{QStringLiteral("notices"), outcome.notices.join(QStringLiteral(" | "))}});
    }

    // 18. apply_patch 严格匹配与多 hunk（§2.6-4）
    {
        auto patchCase = [&](const QJsonObject &args) {
            return runSequence(fixtureRoot, index, server,
                               {{QStringLiteral("apply_patch"), args}});
        };

        const SequenceOutcome zero = patchCase(
            QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                        {QStringLiteral("old_text"), QStringLiteral("this text does not exist")},
                        {QStringLiteral("new_text"), QStringLiteral("x")}});
        check(zero.results.value(0).value(QStringLiteral("error")).toString().contains(
                  QStringLiteral("was not found")),
              QStringLiteral("old_text 零命中时报错"), zero.results.value(0));

        const SequenceOutcome multiple = patchCase(
            QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                        {QStringLiteral("old_text"), QStringLiteral("return")},
                        {QStringLiteral("new_text"), QStringLiteral("ret")}});
        const QString multiError =
            multiple.results.value(0).value(QStringLiteral("error")).toString();
        check(multiError.contains(QStringLiteral("matches"))
                  && multiError.contains(QStringLiteral("locations")),
              QStringLiteral("old_text 多处命中时报错"), multiple.results.value(0));

        const SequenceOutcome wrongLine = patchCase(
            QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                        {QStringLiteral("old_text"), QStringLiteral("    return value;\n}")},
                        {QStringLiteral("new_text"), QStringLiteral("    return value + 3;\n}")},
                        {QStringLiteral("start_line"), 3}});
        check(wrongLine.results.value(0).value(QStringLiteral("error")).toString().contains(
                  QStringLiteral("is at line 9, not 3")),
              QStringLiteral("start_line 不一致时拒绝改写"), wrongLine.results.value(0));

        // 两个 hunk 一次提交：两个函数各改一行
        const QString diff = QStringLiteral(
            "@@ -5,4 +5,4 @@\n"
            "     if (value < low)\n"
            "-        return low;\n"
            "+        return low - 1;\n"
            "     if (value > high)\n"
            "         return high;\n"
            "@@ -12,4 +12,4 @@\n"
            " int square(int value)\n"
            " {\n"
            "-    return value * value;\n"
            "+    return value * value + 0;\n"
            " }\n");
        const SequenceOutcome hunks = runSequence(
            fixtureRoot, index, server,
            {{QStringLiteral("apply_patch"),
              QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                          {QStringLiteral("diff"), diff}}},
             {QStringLiteral("read_file"),
              QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")}}}});
        const QJsonObject hunkPatch = hunks.results.value(0);
        check(hunkPatch.value(QStringLiteral("applied")).toBool(),
              QStringLiteral("多 hunk diff 一次应用成功"), hunkPatch);
        check(hunkPatch.value(QStringLiteral("added_lines")).toInt() == 2
                  && hunkPatch.value(QStringLiteral("removed_lines")).toInt() == 2,
              QStringLiteral("多 hunk diff 行数统计正确"), hunkPatch);
        const QString hunkRead = hunks.results.value(1).value(QStringLiteral("content")).toString();
        check(hunkRead.contains(QStringLiteral("return low - 1;"))
                  && hunkRead.contains(QStringLiteral("return value * value + 0;")),
              QStringLiteral("多 hunk diff 两处改动都进入暂存"),
              QJsonObject{{QStringLiteral("content"), hunkRead.left(400)}});
    }

    // 流式：tool_calls 的 arguments 分两片到达，工具执行后再用分片文本收尾
    {
        server.setStreaming(true);
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("search_symbol"),
                                      QJsonObject{{QStringLiteral("query"), QStringLiteral("parse")},
                                                  {QStringLiteral("limit"), 10}});
        server.setStreaming(false);
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("流式 tool_calls 分片拼接后工具执行成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(hasSymbol(outcome.data, QStringLiteral("parseNumber")),
              QStringLiteral("流式工具参数拼接正确"), outcome.data);
        // 工具轮的前言（“先查一下”）保留在气泡里，不再回退
        check(outcome.text == QStringLiteral("先查一下done"),
              QStringLiteral("流式文本分片拼接正确"),
              QJsonObject{{QStringLiteral("text"), outcome.text}});
    }

    // 流式：纯文本回答分两片聚合
    {
        server.setStreaming(true);
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("search_symbol"),
                                      QJsonObject(), QString(), false);
        server.setStreaming(false);
        check(outcome.completed && outcome.text == QStringLiteral("streamed answer"),
              QStringLiteral("流式纯文本分片聚合正确"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("text"), outcome.text}});
    }

    // 流式：残片先实时显示，轮末判定为残片后 streamReset 回退并重试
    {
        server.setStreaming(true);
        server.setLeakFirst(true);
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("search_symbol"),
                                      QJsonObject{{QStringLiteral("query"), QStringLiteral("parse")},
                                                  {QStringLiteral("limit"), 10}});
        server.setLeakFirst(false);
        server.setStreaming(false);
        check(outcome.completed && outcome.gotToolResult,
              QStringLiteral("流式残片重试后工具执行成功"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        // 残片那一次已被回退；重试后的工具轮前言（“先查一下”）保留
        check(outcome.text == QStringLiteral("先查一下done"),
              QStringLiteral("残片草稿已通过 streamReset 回退"),
              QJsonObject{{QStringLiteral("text"), outcome.text}});
    }

    // 流式：模型陷入重复循环时熔断，界面不留退化文本
    {
        server.setStreaming(true);
        server.setDegenerate(true);
        CaseOutcome outcome = runCase(fixtureRoot, index, server, QStringLiteral("search_symbol"),
                                      QJsonObject(), QString(), false);
        server.setDegenerate(false);
        server.setStreaming(false);
        check(!outcome.completed && !outcome.error.isEmpty(),
              QStringLiteral("重复循环被熔断"),
              QJsonObject{{QStringLiteral("error"), outcome.error}});
        check(outcome.text.isEmpty(),
              QStringLiteral("退化草稿已回退"),
              QJsonObject{{QStringLiteral("text"), outcome.text}});
    }

    // 19. 同轮提交成功（§11.3）：apply_patch → commit_edits（接受）→ read_file 读磁盘
    {
        QTemporaryDir temp;
        check(temp.isValid(), QStringLiteral("创建临时工程目录"));
        QDir().mkpath(temp.path() + QStringLiteral("/src"));
        const QString tempFile = temp.path() + QStringLiteral("/src/util.cpp");
        check(QFile::copy(fixtureRoot + QStringLiteral("/src/util.cpp"), tempFile),
              QStringLiteral("复制 fixture 到临时工程"));

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("apply_patch"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("old_text"), QStringLiteral("    return value;\n}")},
                         {QStringLiteral("new_text"), QStringLiteral("    return value + 7;\n}")}}},
            {QStringLiteral("commit_edits"),
             QJsonObject{{QStringLiteral("reason"), QStringLiteral("编译验证改动")}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")}}}};

        const SequenceOutcome outcome =
            runSequence(temp.path(), index, server, calls, QString(), CommitPolicy::Accept);

        check(outcome.completed && outcome.error.isEmpty() && outcome.results.size() == 3,
              QStringLiteral("同轮提交序列完整执行 3 轮"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 3) {
            const QJsonObject commit = outcome.results.at(1);
            check(commit.value(QStringLiteral("applied")).toBool(),
                  QStringLiteral("commit_edits 确认后返回 applied=true"), commit);
            check(commit.value(QStringLiteral("files")).toArray().contains(
                      QStringLiteral("src/util.cpp")),
                  QStringLiteral("commit_edits 返回已提交文件"), commit);

            const QJsonObject read = outcome.results.at(2);
            check(read.value(QStringLiteral("source")).toString() == QStringLiteral("disk"),
                  QStringLiteral("提交后 read_file 内容源为磁盘"), read);
            check(!read.value(QStringLiteral("pending")).toBool(),
                  QStringLiteral("提交后 read_file 不再标记 pending"), read);
            check(read.value(QStringLiteral("content")).toString().contains(
                      QStringLiteral("return value + 7;")),
                  QStringLiteral("提交后 read_file 读到新内容"), read);
        }

        check(outcome.commitRequests == 1,
              QStringLiteral("commit_edits 只弹一次确认"),
              QJsonObject{{QStringLiteral("requests"), outcome.commitRequests}});
        check(outcome.commitSummary.contains(QStringLiteral("src/util.cpp"))
                  && outcome.commitSummary.contains(QStringLiteral("lines")),
              QStringLiteral("确认框文案包含文件与行数"),
              QJsonObject{{QStringLiteral("summary"), outcome.commitSummary}});
        check(outcome.commitReason == QStringLiteral("编译验证改动"),
              QStringLiteral("确认框带上模型给出的理由"),
              QJsonObject{{QStringLiteral("reason"), outcome.commitReason}});
        check(outcome.proposals.isEmpty(),
              QStringLiteral("同轮提交后回答结束不再重复提交"),
              QJsonObject{{QStringLiteral("proposals"), outcome.proposals.size()}});

        QFile disk(tempFile);
        check(disk.open(QIODevice::ReadOnly), QStringLiteral("读取临时工程文件"));
        const QString written = QString::fromUtf8(disk.readAll());
        disk.close();
        check(written.contains(QStringLiteral("return value + 7;")),
              QStringLiteral("确认后新内容已写入磁盘"),
              QJsonObject{{QStringLiteral("content"), written.left(400)}});
    }

    // 20. 用户拒绝同轮提交：暂存保留，run_build 仍被拒绝，回答结束再批量提交
    {
        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("apply_patch"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")},
                         {QStringLiteral("old_text"), QStringLiteral("    return value;\n}")},
                         {QStringLiteral("new_text"), QStringLiteral("    return value + 8;\n}")}}},
            {QStringLiteral("commit_edits"),
             QJsonObject{{QStringLiteral("reason"), QStringLiteral("尝试提交")}}},
            {QStringLiteral("read_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/util.cpp")}}},
            {QStringLiteral("run_build"), QJsonObject()}};

        const SequenceOutcome outcome =
            runSequence(fixtureRoot, index, server, calls, QString(), CommitPolicy::Decline);

        check(outcome.completed && outcome.error.isEmpty() && outcome.results.size() == 4,
              QStringLiteral("拒绝提交序列完整执行 4 轮"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 4) {
            const QJsonObject commit = outcome.results.at(1);
            check(!commit.value(QStringLiteral("applied")).toBool(),
                  QStringLiteral("拒绝后 commit_edits 返回 applied=false"), commit);
            check(commit.value(QStringLiteral("error")).toString().contains(
                      QStringLiteral("declined")),
                  QStringLiteral("拒绝原因回传给模型"), commit);
            check(commit.value(QStringLiteral("staged")).toBool(),
                  QStringLiteral("拒绝后暂存仍保留"), commit);

            const QJsonObject read = outcome.results.at(2);
            check(read.value(QStringLiteral("source")).toString() == QStringLiteral("staged")
                      && read.value(QStringLiteral("pending")).toBool(),
                  QStringLiteral("拒绝后 read_file 仍读到暂存内容"), read);

            const QJsonObject build = outcome.results.at(3);
            check(build.value(QStringLiteral("error")).toString().contains(
                      QStringLiteral("commit_edits")),
                  QStringLiteral("拒绝后 run_build 仍指向 commit_edits"), build);
        }

        check(outcome.proposals.size() == 1
                  && outcome.proposals.value(0).path == QStringLiteral("src/util.cpp"),
              QStringLiteral("拒绝同轮提交后，回答结束时仍批量提交"),
              QJsonObject{{QStringLiteral("proposals"), outcome.proposals.size()}});
    }

    // 21. 编辑器有未保存修改：commit_edits 直接拒绝，不弹确认
    {
        // 上一轮若中途失败可能留下文件，先清掉，否则 create_file 会直接拒绝，
        // 导致本用例误报「no staged edits to commit」。
        QFile::remove(fixtureRoot + QStringLiteral("/src/probe_dirty.cpp"));

        const QVector<QPair<QString, QJsonObject>> calls{
            {QStringLiteral("create_file"),
             QJsonObject{{QStringLiteral("path"), QStringLiteral("src/probe_dirty.cpp")},
                         {QStringLiteral("content"), QStringLiteral("int probeDirty = 1;\n")}}},
            {QStringLiteral("commit_edits"), QJsonObject()}};

        const SequenceOutcome outcome = runSequence(fixtureRoot, index, server, calls, QString(),
                                                    CommitPolicy::Accept,
                                                    QStringLiteral("src/probe_dirty.cpp"));

        check(outcome.completed && outcome.results.size() == 2,
              QStringLiteral("脏编辑器序列执行 2 轮"),
              QJsonObject{{QStringLiteral("error"), outcome.error},
                          {QStringLiteral("rounds"), outcome.results.size()}});
        if (outcome.results.size() == 2) {
            const QJsonObject commit = outcome.results.at(1);
            const QString error = commit.value(QStringLiteral("error")).toString();
            check(!commit.value(QStringLiteral("applied")).toBool()
                      && error.contains(QStringLiteral("unsaved editor changes"))
                      && error.contains(QStringLiteral("src/probe_dirty.cpp")),
                  QStringLiteral("脏编辑器时 commit_edits 拒绝并说明原因"), commit);
        }
        check(outcome.commitRequests == 0,
              QStringLiteral("脏编辑器时不弹确认框"),
              QJsonObject{{QStringLiteral("requests"), outcome.commitRequests}});
        check(!QFileInfo::exists(fixtureRoot + QStringLiteral("/src/probe_dirty.cpp")),
              QStringLiteral("脏编辑器拒绝后不会创建文件"));
    }

    // 22. 会话轨迹持久化：assistant 消息的 meta 落盘后仍可读回
    {
        QTemporaryDir temp;
        check(temp.isValid(), QStringLiteral("创建会话存储临时目录"));
        const QString sessionFile = temp.path() + QStringLiteral("/ai_sessions.json");

        AiSessionStore store;
        store.setFilePath(sessionFile);
        store.load(); // 空文件：自动建一个空会话
        store.pushMessage(QStringLiteral("user"), QStringLiteral("把 square 改成平方"));
        store.pushMessage(QStringLiteral("assistant"), QStringLiteral("已修改并验证。"));
        check(store.setLastMeta(QStringLiteral("assistant"),
                                QStringLiteral("修改 src/util.cpp")),
              QStringLiteral("写入本轮执行摘要"));
        check(store.save(), QStringLiteral("会话落盘成功"));

        AiSessionStore reloaded;
        reloaded.setFilePath(sessionFile);
        reloaded.load();
        const AiSession *session = reloaded.current();
        bool metaFound = false;
        if (session) {
            for (const AiSessionMessage &message : session->messages) {
                if (message.role == QLatin1String("assistant")
                    && message.meta == QStringLiteral("修改 src/util.cpp"))
                    metaFound = true;
            }
        }
        check(metaFound, QStringLiteral("重启后执行摘要仍在"),
              QJsonObject{{QStringLiteral("messages"), session ? session->messages.size() : -1}});

        // 纯工具回答没有正文：摘要要能独立承载，且重复写入是幂等的
        AiSessionStore bare;
        bare.setFilePath(temp.path() + QStringLiteral("/bare.json"));
        bare.load();
        bare.pushMessage(QStringLiteral("user"), QStringLiteral("跑一下测试"));
        check(bare.setLastMeta(QStringLiteral("assistant"), QStringLiteral("Tests passed")),
              QStringLiteral("纯工具回答可直接写摘要"));
        check(!bare.setLastMeta(QStringLiteral("assistant"), QStringLiteral("Tests passed")),
              QStringLiteral("相同摘要重复写入返回 false（幂等）"));
        check(bare.save(), QStringLiteral("纯工具回答会话落盘成功"));

        AiSessionStore bareReloaded;
        bareReloaded.setFilePath(temp.path() + QStringLiteral("/bare.json"));
        bareReloaded.load();
        const AiSession *bareSession = bareReloaded.current();
        bool bareOk = false;
        if (bareSession) {
            for (const AiSessionMessage &message : bareSession->messages) {
                if (message.role == QLatin1String("assistant") && message.text.isEmpty()
                    && message.meta == QStringLiteral("Tests passed"))
                    bareOk = true;
            }
        }
        check(bareOk, QStringLiteral("空正文 assistant 消息承载摘要且可读回"));

        // 新一轮还没产生 assistant 时，摘要不能挂到上一轮的回答上
        AiSessionStore rounds;
        rounds.setFilePath(temp.path() + QStringLiteral("/rounds.json"));
        rounds.load();
        rounds.pushMessage(QStringLiteral("user"), QStringLiteral("第一问"));
        rounds.pushMessage(QStringLiteral("assistant"), QStringLiteral("第一答"));
        rounds.setLastMeta(QStringLiteral("assistant"), QStringLiteral("修改 a.cpp"));
        rounds.pushMessage(QStringLiteral("user"), QStringLiteral("第二问"));
        rounds.setLastMeta(QStringLiteral("assistant"), QStringLiteral("执行命令：ctest"));
        const AiSession *roundsSession = rounds.current();
        bool firstKept = false;
        bool secondCreated = false;
        if (roundsSession) {
            for (const AiSessionMessage &message : roundsSession->messages) {
                if (message.role == QLatin1String("assistant")
                    && message.text == QStringLiteral("第一答")
                    && message.meta == QStringLiteral("修改 a.cpp"))
                    firstKept = true;
                if (message.role == QLatin1String("assistant") && message.text.isEmpty()
                    && message.meta == QStringLiteral("执行命令：ctest"))
                    secondCreated = true;
            }
        }
        check(firstKept, QStringLiteral("上一轮回答的摘要不被新一轮覆盖"));
        check(secondCreated, QStringLiteral("新一轮摘要挂到新答案而不是上一轮"));
    }

    qInfo().noquote() << QStringLiteral("\n结果：%1 项检查，%2 项失败")
                             .arg(g_checks)
                             .arg(g_failures);
    return g_failures == 0 ? 0 : 1;
}
