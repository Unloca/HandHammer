// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P2-1 clangd LSP 阶段一专项探针：
// 用「同一可执行文件的 --stub-server 模式」充当 LSP 服务端，验证
// initialize / didOpen / didChange / publishDiagnostics / hover / completion / rename
// 的完整往返。这样不依赖本机安装 clangd。

#include "LspClient.h"
#include "LspManager.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <cstdio>
#include <functional>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_total = 0;

void check(bool condition, const QString &label)
{
    ++g_total;
    if (condition)
        ++g_passed;
    std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", qUtf8Printable(label));
}

bool waitFor(const std::function<bool()> &predicate, int timeoutMs = 4000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return predicate();
}

// ---------- 桩服务端 ----------
QByteArray readHeaderLine()
{
    QByteArray line;
    int c = 0;
    while ((c = std::cin.get()) != EOF) {
        if (c == '\r')
            continue;
        if (c == '\n')
            break;
        line.append(char(c));
    }
    return line;
}

void writeFrame(const QJsonObject &message)
{
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    std::fwrite("Content-Length: ", 1, 16, stdout);
    const QByteArray length = QByteArray::number(body.size());
    std::fwrite(length.constData(), 1, size_t(length.size()), stdout);
    std::fwrite("\r\n\r\n", 1, 4, stdout);
    std::fwrite(body.constData(), 1, size_t(body.size()), stdout);
    std::fflush(stdout);
}

int runStubServer()
{
    while (true) {
        QByteArray header;
        while (true) {
            const QByteArray line = readHeaderLine();
            if (line.isEmpty()) {
                if (header.isEmpty())
                    return 0; // stdin 关闭
                break;
            }
            header += line + "\r\n";
        }
        int length = -1;
        for (const QByteArray &line : header.split('\n')) {
            const QByteArray trimmed = line.trimmed();
            if (trimmed.toLower().startsWith("content-length:"))
                length = trimmed.mid(15).trimmed().toInt();
        }
        if (length < 0)
            return 1;
        QByteArray body(length, '\0');
        std::cin.read(body.data(), length);
        const QJsonObject message = QJsonDocument::fromJson(body).object();
        const QString method = message.value(QStringLiteral("method")).toString();
        const QJsonValue id = message.value(QStringLiteral("id"));

        if (method == QLatin1String("initialize")) {
            writeFrame(QJsonObject{
                {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                {QStringLiteral("id"), id},
                {QStringLiteral("result"),
                 QJsonObject{{QStringLiteral("capabilities"),
                              QJsonObject{{QStringLiteral("textDocumentSync"), 1}}}}}});
            continue;
        }
        if (method == QLatin1String("initialized"))
            continue;
        if (method == QLatin1String("shutdown")) {
            writeFrame(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                   {QStringLiteral("id"), id},
                                   {QStringLiteral("result"), QJsonValue()}});
            continue;
        }
        if (method == QLatin1String("exit"))
            return 0;

        if (method == QLatin1String("textDocument/didOpen")
            || method == QLatin1String("textDocument/didChange")) {
            const QString uri = message.value(QStringLiteral("params"))
                                    .toObject()
                                    .value(QStringLiteral("textDocument"))
                                    .toObject()
                                    .value(QStringLiteral("uri"))
                                    .toString();
            const bool opened = method == QLatin1String("textDocument/didOpen");
            const QJsonObject diagnostic{
                {QStringLiteral("range"),
                 QJsonObject{{QStringLiteral("start"),
                              QJsonObject{{QStringLiteral("line"), opened ? 0 : 1},
                                          {QStringLiteral("character"), 2}}},
                             {QStringLiteral("end"),
                              QJsonObject{{QStringLiteral("line"), opened ? 0 : 1},
                                          {QStringLiteral("character"), 8}}}}},
                {QStringLiteral("severity"), 1},
                {QStringLiteral("message"), opened ? QStringLiteral("expected ';'")
                                                   : QStringLiteral("unused variable")},
                {QStringLiteral("source"), QStringLiteral("clang")}};
            writeFrame(QJsonObject{
                {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                {QStringLiteral("method"), QStringLiteral("textDocument/publishDiagnostics")},
                {QStringLiteral("params"),
                 QJsonObject{{QStringLiteral("uri"), uri},
                             {QStringLiteral("diagnostics"), QJsonArray{diagnostic}}}}});
            continue;
        }
        if (method == QLatin1String("textDocument/hover")) {
            writeFrame(QJsonObject{
                {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                {QStringLiteral("id"), id},
                {QStringLiteral("result"),
                 QJsonObject{{QStringLiteral("contents"),
                              QJsonObject{{QStringLiteral("kind"), QStringLiteral("markdown")},
                                          {QStringLiteral("value"),
                                           QStringLiteral("int alpha(int x)")}}}}}});
            continue;
        }
        if (method == QLatin1String("textDocument/completion")) {
            const QJsonArray items{
                QJsonObject{{QStringLiteral("label"), QStringLiteral("alpha")},
                            {QStringLiteral("insertText"), QStringLiteral("alpha")}},
                QJsonObject{{QStringLiteral("label"), QStringLiteral("beta")},
                            {QStringLiteral("insertText"), QStringLiteral("beta")}}};
            writeFrame(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                   {QStringLiteral("id"), id},
                                   {QStringLiteral("result"), items}});
            continue;
        }
        if (method == QLatin1String("textDocument/rename")) {
            const QString uri = message.value(QStringLiteral("params"))
                                    .toObject()
                                    .value(QStringLiteral("textDocument"))
                                    .toObject()
                                    .value(QStringLiteral("uri"))
                                    .toString();
            const QJsonObject range{
                {QStringLiteral("start"),
                 QJsonObject{{QStringLiteral("line"), 0}, {QStringLiteral("character"), 4}}},
                {QStringLiteral("end"),
                 QJsonObject{{QStringLiteral("line"), 0}, {QStringLiteral("character"), 9}}}};
            const QJsonObject textEdit{{QStringLiteral("range"), range},
                                       {QStringLiteral("newText"), QStringLiteral("renamed")}};
            const QJsonObject changes{ {uri, QJsonArray{textEdit}} };
            writeFrame(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                   {QStringLiteral("id"), id},
                                   {QStringLiteral("result"), QJsonObject{{QStringLiteral("changes"), changes}}}});
            continue;
        }
        // 其他请求一律返回 null，避免客户端超时
        if (id.isDouble()) {
            writeFrame(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                   {QStringLiteral("id"), id},
                                   {QStringLiteral("result"), QJsonValue()}});
        }
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--stub-server")))
        return runStubServer();

    QTemporaryDir workDir;
    check(workDir.isValid(), QStringLiteral("创建临时工作目录"));
    const QString filePath = workDir.filePath(QStringLiteral("sample.cpp"));
    QFile file(filePath);
    check(file.open(QIODevice::WriteOnly), QStringLiteral("创建 sample.cpp"));
    file.write("int alpha() { return 1; }\n");
    file.close();

    LspClient client;
    client.setServerProgram(QCoreApplication::applicationFilePath(),
                            {QStringLiteral("--stub-server")});

    QVector<LspDiagnostic> diagnostics;
    int diagnosticsCount = 0;
    QString diagnosticsPath;
    QObject::connect(&client, &LspClient::diagnosticsReady,
                     [&](const QString &path, const QVector<LspDiagnostic> &items) {
                         diagnosticsPath = path;
                         diagnostics = items;
                         ++diagnosticsCount;
                     });

    QString error;
    check(client.start(workDir.path(), &error), QStringLiteral("LSP initialize 成功：%1").arg(error));
    check(client.isReady(), QStringLiteral("initialize 后进入就绪态"));

    client.didOpen(filePath, QStringLiteral("cpp"), QStringLiteral("int alpha() { return 1; }\n"));
    check(waitFor([&]() { return diagnosticsCount >= 1; }),
          QStringLiteral("didOpen 后收到 publishDiagnostics"));
    check(QFileInfo(diagnosticsPath).absoluteFilePath() == QFileInfo(filePath).absoluteFilePath(),
          QStringLiteral("诊断路径与打开文件一致"));
    check(diagnostics.size() == 1 && diagnostics.first().line == 0
              && diagnostics.first().character == 2
              && diagnostics.first().message == QLatin1String("expected ';'"),
          QStringLiteral("诊断行列与消息解析正确"));

    client.didChange(filePath, QStringLiteral("int alpha() { int unused; return 1; }\n"));
    check(waitFor([&]() { return diagnosticsCount >= 2; }),
          QStringLiteral("didChange 后收到新的诊断"));
    check(diagnostics.first().line == 1, QStringLiteral("增量同步后诊断位置更新"));

    bool ok = false;
    const QJsonObject hover = client.requestSync(
        QStringLiteral("textDocument/hover"),
        QJsonObject{{QStringLiteral("textDocument"),
                     QJsonObject{{QStringLiteral("uri"),
                                  QUrl::fromLocalFile(filePath).toString()}}},
                    {QStringLiteral("position"),
                     QJsonObject{{QStringLiteral("line"), 0}, {QStringLiteral("character"), 4}}}},
        1500, &ok);
    check(ok && hover.value(QStringLiteral("contents"))
                    .toObject()
                    .value(QStringLiteral("value"))
                    .toString()
                    == QLatin1String("int alpha(int x)"),
          QStringLiteral("hover 同步请求返回类型信息"));

    const QJsonValue completion = client.requestSyncValue(
        QStringLiteral("textDocument/completion"),
        QJsonObject{{QStringLiteral("textDocument"),
                     QJsonObject{{QStringLiteral("uri"),
                                  QUrl::fromLocalFile(filePath).toString()}}},
                    {QStringLiteral("position"),
                     QJsonObject{{QStringLiteral("line"), 0}, {QStringLiteral("character"), 4}}}},
        1500, &ok);
    check(ok && completion.toArray().size() == 2
              && completion.toArray().first()
                         .toObject()
                         .value(QStringLiteral("insertText"))
                         .toString()
                     == QLatin1String("alpha"),
          QStringLiteral("completion 同步请求返回候选"));

    const QJsonObject rename = client.requestSync(
        QStringLiteral("textDocument/rename"),
        QJsonObject{{QStringLiteral("textDocument"),
                     QJsonObject{{QStringLiteral("uri"),
                                  QUrl::fromLocalFile(filePath).toString()}}},
                    {QStringLiteral("position"),
                     QJsonObject{{QStringLiteral("line"), 0}, {QStringLiteral("character"), 4}}},
                    {QStringLiteral("newName"), QStringLiteral("renamed")}},
        1500, &ok);
    const auto edits = LspManager::parseWorkspaceEdit(rename);
    check(ok && edits.size() == 1,
          QStringLiteral("rename 返回 WorkspaceEdit"));
    if (!edits.isEmpty()) {
        const QVector<LspTextEdit> list = edits.constBegin().value();
        check(list.size() == 1 && list.first().newText == QLatin1String("renamed")
                  && list.first().startLine == 0 && list.first().startCharacter == 4
                  && list.first().endCharacter == 9,
              QStringLiteral("WorkspaceEdit 行列与新名称解析正确"));
    } else {
        check(false, QStringLiteral("WorkspaceEdit 行列与新名称解析正确"));
    }

    check(LspManager::supportsPath(QStringLiteral("a.cpp"))
              && LspManager::supportsPath(QStringLiteral("a.h"))
              && !LspManager::supportsPath(QStringLiteral("a.py")),
          QStringLiteral("只对 C/C++ 源文件启用"));

    client.stop();
    check(!client.isReady(), QStringLiteral("stop 后退出就绪态"));

    std::printf("\nlsp_probe: %d/%d checks passed\n", g_passed, g_total);
    return g_passed == g_total ? 0 : 1;
}
