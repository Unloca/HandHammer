// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "LspClient.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kInitializeTimeoutMs = 8000;

QString uriForPath(const QString &path)
{
    return QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toString();
}

QString pathForUri(const QString &uri)
{
    return QUrl(uri).toLocalFile();
}

} // namespace

LspClient::LspClient(QObject *parent)
    : QObject(parent)
{
}

LspClient::~LspClient()
{
    stop();
}

void LspClient::setServerProgram(const QString &program, const QStringList &arguments)
{
    m_program = program;
    m_arguments = arguments;
}

bool LspClient::start(const QString &rootPath, QString *error)
{
    stop();
    if (m_program.isEmpty()) {
        if (error)
            *error = tr("No LSP server program configured");
        return false;
    }

    m_rootUri = QUrl::fromLocalFile(QFileInfo(rootPath).absoluteFilePath()).toString();
    m_buffer.clear();
    m_pending.clear();
    m_versions.clear();
    m_languageIds.clear();
    m_ready = false;
    m_starting = true;
    m_nextId = 2; // id=1 is reserved for initialize

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    m_process->setWorkingDirectory(QFileInfo(rootPath).absoluteFilePath());
    connect(m_process, &QProcess::readyReadStandardOutput, this, &LspClient::handleStdout);
    connect(m_process, &QProcess::readyReadStandardError, this, &LspClient::handleStderr);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError processError) {
        if (processError == QProcess::FailedToStart) {
            m_starting = false;
            m_ready = false;
            emit failed(tr("Failed to start the LSP server: %1").arg(m_program));
        }
    });
    connect(m_process, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus status) {
                m_ready = false;
                m_starting = false;
                failPending(tr("The LSP server exited"));
                if (status == QProcess::CrashExit)
                    emit failed(tr("The LSP server exited unexpectedly (code=%1)").arg(exitCode));
            });

    m_process->start(m_program, m_arguments);
    if (!m_process->waitForStarted(3000)) {
        m_starting = false;
        if (error)
            *error = m_process->errorString();
        return false;
    }

    QJsonObject textDocument{
        {QStringLiteral("synchronization"),
         QJsonObject{{QStringLiteral("dynamicRegistration"), false},
                     {QStringLiteral("didSave"), true}}},
        {QStringLiteral("publishDiagnostics"),
         QJsonObject{{QStringLiteral("relatedInformation"), true},
                     {QStringLiteral("versionSupport"), false}}},
        {QStringLiteral("hover"),
         QJsonObject{{QStringLiteral("contentFormat"),
                      QJsonArray{QStringLiteral("plaintext"), QStringLiteral("markdown")}}}},
        {QStringLiteral("completion"),
         QJsonObject{{QStringLiteral("completionItem"),
                      QJsonObject{{QStringLiteral("snippetSupport"), false}}}}},
        {QStringLiteral("rename"), QJsonObject{{QStringLiteral("prepareSupport"), false}}}};

    const QJsonObject params{
        {QStringLiteral("processId"), double(QCoreApplication::applicationPid())},
        {QStringLiteral("rootUri"), m_rootUri},
        {QStringLiteral("capabilities"),
         QJsonObject{{QStringLiteral("textDocument"), textDocument},
                     {QStringLiteral("workspace"),
                      QJsonObject{{QStringLiteral("workspaceEdit"),
                                   QJsonObject{{QStringLiteral("documentChanges"), false}}}}}}},
        {QStringLiteral("clientInfo"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("HandHammer")},
                     {QStringLiteral("version"), QStringLiteral("1.0")}}}};
    sendRequest(QStringLiteral("initialize"), params, 1);

    // The initialize response is handled in handleMessage; here we just wait briefly for the
    // server to become ready, and LspManager sends the real didOpen after the initialized() signal.
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &LspClient::initialized, &loop, &QEventLoop::quit);
    timer.start(kInitializeTimeoutMs);
    if (!m_ready)
        loop.exec();
    if (!m_ready) {
        if (error)
            *error = tr("LSP initialization timed out");
        stop();
        return false;
    }
    return true;
}

void LspClient::stop()
{
    if (!m_process)
        return;
    QProcess *process = m_process;
    m_process = nullptr;
    m_ready = false;
    m_starting = false;
    failPending(tr("The LSP server stopped"));
    if (process->state() != QProcess::NotRunning) {
        const QJsonObject shutdown{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                   {QStringLiteral("id"), m_nextId++},
                                   {QStringLiteral("method"), QStringLiteral("shutdown")}};
        // Write the raw frame: m_process is already cleared here, so sendPayload cannot be reused
        const QByteArray body = QJsonDocument(shutdown).toJson(QJsonDocument::Compact);
        process->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        const QJsonObject exitNotification{
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("method"), QStringLiteral("exit")}};
        const QByteArray exitBody =
            QJsonDocument(exitNotification).toJson(QJsonDocument::Compact);
        process->write("Content-Length: " + QByteArray::number(exitBody.size()) + "\r\n\r\n"
                       + exitBody);
        process->waitForFinished(400);
    }
    if (process->state() != QProcess::NotRunning)
        process->kill();
    process->deleteLater();
}

void LspClient::didOpen(const QString &path, const QString &languageId, const QString &text)
{
    if (!m_ready || !m_process)
        return;
    const QString uri = uriForPath(path);
    m_versions[uri] = 1;
    m_languageIds[uri] = languageId;
    sendNotification(
        QStringLiteral("textDocument/didOpen"),
        QJsonObject{{QStringLiteral("textDocument"),
                     QJsonObject{{QStringLiteral("uri"), uri},
                                 {QStringLiteral("languageId"), languageId},
                                 {QStringLiteral("version"), 1},
                                 {QStringLiteral("text"), text}}}});
}

void LspClient::didChange(const QString &path, const QString &text)
{
    if (!m_ready || !m_process)
        return;
    const QString uri = uriForPath(path);
    const int version = m_versions.value(uri, 0) + 1;
    m_versions[uri] = version;
    sendNotification(
        QStringLiteral("textDocument/didChange"),
        QJsonObject{{QStringLiteral("textDocument"),
                     QJsonObject{{QStringLiteral("uri"), uri}, {QStringLiteral("version"), version}}},
                    {QStringLiteral("contentChanges"),
                     QJsonArray{QJsonObject{{QStringLiteral("text"), text}}}}});
}

void LspClient::didClose(const QString &path)
{
    if (!m_ready || !m_process)
        return;
    const QString uri = uriForPath(path);
    m_versions.remove(uri);
    m_languageIds.remove(uri);
    sendNotification(QStringLiteral("textDocument/didClose"),
                     QJsonObject{{QStringLiteral("textDocument"),
                                  QJsonObject{{QStringLiteral("uri"), uri}}}});
}

QJsonObject LspClient::requestSync(const QString &method, const QJsonObject &params,
                                   int timeoutMs, bool *ok)
{
    return requestSyncValue(method, params, timeoutMs, ok).toObject();
}

QJsonValue LspClient::requestSyncValue(const QString &method, const QJsonObject &params,
                                       int timeoutMs, bool *ok)
{
    if (ok)
        *ok = false;
    if (!m_ready || !m_process)
        return {};

    const int id = m_nextId++;
    Pending pending;
    QEventLoop loop;
    pending.loop = &loop;
    m_pending.insert(id, &pending);

    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, [&pending, &loop]() {
        pending.timedOut = true;
        loop.quit();
    });
    timer.start(qMax(1, timeoutMs));

    sendRequest(method, params, id);
    loop.exec();
    m_pending.remove(id);

    if (ok)
        *ok = pending.ok && !pending.timedOut;
    return pending.result;
}

void LspClient::sendPayload(const QJsonObject &payload)
{
    if (!m_process || m_process->state() == QProcess::NotRunning)
        return;
    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    m_process->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
}

void LspClient::sendNotification(const QString &method, const QJsonObject &params)
{
    sendPayload(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                            {QStringLiteral("method"), method},
                            {QStringLiteral("params"), params}});
}

void LspClient::sendRequest(const QString &method, const QJsonObject &params, int id)
{
    sendPayload(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                            {QStringLiteral("id"), id},
                            {QStringLiteral("method"), method},
                            {QStringLiteral("params"), params}});
}

void LspClient::handleStderr()
{
    if (!m_process)
        return;
    const QString text = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
    if (!text.isEmpty())
        emit log(text.right(2000));
}

void LspClient::handleStdout()
{
    if (!m_process)
        return;
    m_buffer += m_process->readAllStandardOutput();

    while (true) {
        const int headerEnd = m_buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            break;

        int contentLength = -1;
        const QByteArray header = m_buffer.left(headerEnd);
        for (const QByteArray &line : header.split('\n')) {
            const QByteArray trimmed = line.trimmed();
            if (trimmed.toLower().startsWith("content-length:")) {
                bool ok = false;
                contentLength = trimmed.mid(15).trimmed().toInt(&ok);
                if (!ok)
                    contentLength = -1;
            }
        }
        if (contentLength < 0) {
            // Corrupt header: drop this segment to avoid an endless loop
            m_buffer.remove(0, headerEnd + 4);
            continue;
        }
        const int bodyStart = headerEnd + 4;
        if (m_buffer.size() < bodyStart + contentLength)
            break;

        const QByteArray body = m_buffer.mid(bodyStart, contentLength);
        m_buffer.remove(0, bodyStart + contentLength);
        const QJsonDocument document = QJsonDocument::fromJson(body);
        if (document.isObject())
            handleMessage(document.object());
    }
}

void LspClient::handleMessage(const QJsonObject &message)
{
    const QJsonValue idValue = message.value(QStringLiteral("id"));
    const QString method = message.value(QStringLiteral("method")).toString();

    // initialize response: become ready and send the initialized notification
    if (idValue.isDouble() && method.isEmpty() && idValue.toInt() == 1 && m_starting) {
        m_starting = false;
        const QJsonObject error = message.value(QStringLiteral("error")).toObject();
        if (!error.isEmpty()) {
            emit failed(tr("LSP initialization failed: %1")
                            .arg(error.value(QStringLiteral("message")).toString()));
            return;
        }
        m_ready = true;
        sendNotification(QStringLiteral("initialized"), QJsonObject{});
        emit initialized();
        return;
    }

    // Normal response: wake the pending synchronous request
    if (idValue.isDouble() && method.isEmpty()) {
        const int id = idValue.toInt();
        auto it = m_pending.find(id);
        if (it == m_pending.end())
            return;
        Pending *pending = it.value();
        const QJsonObject error = message.value(QStringLiteral("error")).toObject();
        if (error.isEmpty()) {
            pending->result = message.value(QStringLiteral("result"));
            pending->ok = true;
        }
        pending->done = true;
        if (pending->loop)
            pending->loop->quit();
        return;
    }

    // Server-initiated requests: answer everything with an empty result so clangd never blocks
    // waiting for the client
    if (idValue.isDouble() && !method.isEmpty()) {
        if (method == QLatin1String("workspace/configuration")) {
            QJsonArray items;
            const QJsonArray requested =
                message.value(QStringLiteral("params"))
                    .toObject()
                    .value(QStringLiteral("items"))
                    .toArray();
            for (int i = 0; i < requested.size(); ++i)
                items.append(QJsonObject{});
            sendPayload(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                    {QStringLiteral("id"), idValue},
                                    {QStringLiteral("result"), items}});
        } else {
            sendPayload(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                    {QStringLiteral("id"), idValue},
                                    {QStringLiteral("result"), QJsonValue()}});
        }
        return;
    }

    if (method == QLatin1String("textDocument/publishDiagnostics")) {
        const QJsonObject params = message.value(QStringLiteral("params")).toObject();
        const QString path = pathForUri(params.value(QStringLiteral("uri")).toString());
        QVector<LspDiagnostic> diagnostics;
        for (const QJsonValue &value : params.value(QStringLiteral("diagnostics")).toArray()) {
            const QJsonObject item = value.toObject();
            LspDiagnostic diagnostic;
            diagnostic.line = item.value(QStringLiteral("range"))
                                  .toObject()
                                  .value(QStringLiteral("start"))
                                  .toObject()
                                  .value(QStringLiteral("line"))
                                  .toInt();
            diagnostic.character = item.value(QStringLiteral("range"))
                                       .toObject()
                                       .value(QStringLiteral("start"))
                                       .toObject()
                                       .value(QStringLiteral("character"))
                                       .toInt();
            diagnostic.endLine = item.value(QStringLiteral("range"))
                                     .toObject()
                                     .value(QStringLiteral("end"))
                                     .toObject()
                                     .value(QStringLiteral("line"))
                                     .toInt();
            diagnostic.endCharacter = item.value(QStringLiteral("range"))
                                          .toObject()
                                          .value(QStringLiteral("end"))
                                          .toObject()
                                          .value(QStringLiteral("character"))
                                          .toInt();
            diagnostic.severity = item.value(QStringLiteral("severity")).toInt(1);
            diagnostic.message = item.value(QStringLiteral("message")).toString();
            diagnostic.source = item.value(QStringLiteral("source")).toString();
            if (!diagnostic.message.isEmpty())
                diagnostics.append(diagnostic);
        }
        emit diagnosticsReady(path, diagnostics);
        return;
    }

    if (method == QLatin1String("window/showMessage")) {
        const QString text = message.value(QStringLiteral("params"))
                                 .toObject()
                                 .value(QStringLiteral("message"))
                                 .toString();
        if (!text.isEmpty())
            emit log(text);
    }
}

void LspClient::failPending(const QString &reason)
{
    Q_UNUSED(reason);
    for (Pending *pending : m_pending) {
        pending->done = true;
        if (pending->loop)
            pending->loop->quit();
    }
    m_pending.clear();
}
