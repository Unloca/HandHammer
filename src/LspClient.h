// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef LSPCLIENT_H
#define LSPCLIENT_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVector>

class QEventLoop;

// Editor diagnostics: lines and columns are 0-based (LSP convention), severity 1=Error 2=Warning 3=Info 4=Hint.
struct LspDiagnostic
{
    int line = 0;
    int character = 0;
    int endLine = 0;
    int endCharacter = 0;
    int severity = 1;
    QString message;
    QString source;
};

// Minimal LSP client: JSON-RPC with Content-Length framing, covering only the subset the editor needs
// (initialize / didOpen / didChange / didClose / publishDiagnostics, plus synchronous
// hover / completion / rename requests). Not a full LSP implementation: unused capabilities are not subscribed.
class LspClient : public QObject
{
    Q_OBJECT

public:
    explicit LspClient(QObject *parent = nullptr);
    ~LspClient() override;

    // Tests can substitute a stub server; by default LspManager passes the clangd path.
    void setServerProgram(const QString &program, const QStringList &arguments = {});
    bool start(const QString &rootPath, QString *error = nullptr);
    void stop();
    bool isReady() const { return m_ready; }

    void didOpen(const QString &path, const QString &languageId, const QString &text);
    void didChange(const QString &path, const QString &text);
    void didClose(const QString &path);

    // Synchronous request: runs a local event loop with a timeout, for one-shot interactions
    // such as hover/completion/rename. Returns an empty object / undefined and sets *ok to false
    // on timeout or when the server is not ready.
    QJsonObject requestSync(const QString &method, const QJsonObject &params, int timeoutMs = 900,
                            bool *ok = nullptr);
    QJsonValue requestSyncValue(const QString &method, const QJsonObject &params,
                                int timeoutMs = 900, bool *ok = nullptr);

signals:
    void initialized();
    void diagnosticsReady(const QString &path, const QVector<LspDiagnostic> &diagnostics);
    void failed(const QString &message);
    void log(const QString &message);

private:
    struct Pending
    {
        QJsonValue result;
        bool done = false;
        bool ok = false;
        bool timedOut = false;
        QEventLoop *loop = nullptr;
    };

    void handleStdout();
    void handleStderr();
    void handleMessage(const QJsonObject &message);
    void sendNotification(const QString &method, const QJsonObject &params);
    void sendRequest(const QString &method, const QJsonObject &params, int id);
    void sendPayload(const QJsonObject &payload);
    void failPending(const QString &reason);

    QProcess *m_process = nullptr;
    QString m_program;
    QStringList m_arguments;
    QString m_rootUri;
    QByteArray m_buffer;
    bool m_ready = false;
    bool m_starting = false;
    int m_nextId = 1;
    QHash<int, Pending *> m_pending;
    QHash<QString, int> m_versions;
    QHash<QString, QString> m_languageIds;
};

#endif // LSPCLIENT_H
