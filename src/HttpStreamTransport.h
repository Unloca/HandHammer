// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef HTTPSTREAMTRANSPORT_H
#define HTTPSTREAMTRANSPORT_H

#include <QByteArray>
#include <QNetworkReply>
#include <QObject>
#include <QSslCertificate>
#include <QString>
#include <QStringList>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QUrl;

// One-shot HTTP transport straight to /chat/completions: request building, TLS pinning,
// backoff retries, SSE/JSON parsing. It only reports incremental text and the terminal state
// upward; it owns no session, tool, or scratch state.
class HttpStreamTransport : public QObject
{
    Q_OBJECT

public:
    struct Config
    {
        QString baseUrl;
        QString apiKey;
        bool stream = true;
        int timeoutSec = 120;
        int maxRetries = 2; // Max retries for retryable errors (network failure / 408 / 429 / 5xx)
        QString tlsPinHost;
        QStringList tlsPins;
    };

    explicit HttpStreamTransport(QObject *parent = nullptr);
    ~HttpStreamTransport() override;

    void setConfig(const Config &config) { m_config = config; }
    Config config() const { return m_config; }

    // Issues one request. The body is built by the caller; endpoint is a validated full chat URL.
    void start(const QByteArray &requestBody, const QString &endpoint);
    void cancel();
    bool isActive() const { return m_active; }

    // First-connect confirmation: accepting records the fingerprint and resends (body never sent yet);
    // rejecting aborts.
    void resolveTlsTrust(bool accepted);
    // Outcome for a stored-pin mismatch: accepting appends the new pin and resends; rejecting aborts.
    void resolveTlsPinUpdate(bool accepted);
    bool awaitingTrust() const { return m_awaitingTrust; }
    bool awaitingPinUpdate() const { return m_awaitingPinUpdate; }

    // Completes the base URL into a chat endpoint; returns it unchanged if it already ends with /chat/completions.
    static QString chatCompletionsUrl(const QString &baseUrl);

signals:
    void textChunk(const QString &text);
    // Normal terminal state; truncated means the server stopped with finish_reason=length.
    void completed(bool truncated);
    void requestFailed(const QString &message);
    void notice(const QString &message);
    void tlsPinLearned(const QString &host, const QString &pinSha256,
                       const QSslCertificate &certificate);
    void tlsPinMismatch(const QString &host, const QStringList &expectedPins,
                        const QString &actualPin, const QSslCertificate &certificate);
    void tlsTrustRequired(const QString &host, const QSslCertificate &certificate);

private:
    void startRequest(); // Actually issues one request (shared by the first attempt and retries)
    // Verifies certificate pinning after the TLS handshake but before the body is sent; a mismatch aborts.
    void onTlsHandshake(const QUrl &url);
    // Schedules one backoff retry for a retryable transient error and returns true; false means fail now
    bool maybeRetry(int status, QNetworkReply::NetworkError error, int retryAfterSec,
                    const QString &reason);

    void onReadyRead();
    void onReplyFinished();
    void onTimeout();
    void armTimeout(); // Resets the idle timeout timer
    void consumeData(const QByteArray &data);
    void handleSseLine(const QByteArray &line);
    void handleJsonResponse(const QByteArray &body);
    void reportFailure(const QByteArray &body, const QString &fallback);
    void abortOversize(int limitBytes); // Buffer over limit: abort this request to avoid unbounded growth

    Config m_config;
    QString m_endpoint;
    QNetworkAccessManager *m_manager = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeout = nullptr;
    QTimer *m_retryTimer = nullptr; // Backoff wait; the next attempt starts when it times out
    QByteArray m_requestBody;       // Prepared request body, reused on retries
    int m_attempt = 0;              // Attempts made so far (including retries)
    bool m_active = false;          // Whole-request state from start() to the terminal state (incl. backoff)
    QByteArray m_lineBuffer; // Partial SSE line left over
    QByteArray m_rawBody;    // Non-streaming response body / error body
    int m_answerBytes = 0;   // Body bytes delivered so far, for the size limit and "no retry once content is shown"
    bool m_reported = false; // Error already reported, avoid duplicates
    bool m_canceled = false; // Request aborted: no more reading the reply, no terminal state either
    bool m_truncated = false; // Server stopped with finish_reason=length: answer cut off by the token limit
    QString m_tlsError;      // Pinning failure reason; reported from onReplyFinished
    // First connect waiting for user confirmation: the connection is already aborted and the
    // body unsent; accepting starts a fresh request
    bool m_awaitingTrust = false;
    QString m_pendingTrustHost;
    QString m_pendingTrustPin;
    QSslCertificate m_pendingTrustCertificate;
    // Pin mismatch waiting for UI confirmation: accepting appends the new pin and resends
    bool m_awaitingPinUpdate = false;
    QString m_pendingPinHost;
    QString m_pendingPinActual;
    QSslCertificate m_pendingPinCertificate;
};

#endif // HTTPSTREAMTRANSPORT_H
