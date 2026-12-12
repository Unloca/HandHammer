// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "HttpStreamTransport.h"

#include "TlsPolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrl>

namespace {

// Upper bound for internal diagnostic buffers (incomplete SSE lines, error bodies).
// A normal single SSE line is far smaller; the cap exists so that a server pushing data
// without newlines cannot grow the buffer without limit and eventually kill the process.
constexpr int kMaxBufferedBytes = 4 * 1024 * 1024; // 4 MiB
// Cap on accumulated assistant text: it must be kept to parse trailing tool-call fragments, but not forever
constexpr int kMaxAnswerBytes = 16 * 1024 * 1024;  // 16 MiB

// Whether a transient failure is worth retrying: network-layer failures, or 408 / 429 / 5xx.
// Other 4xx usually mean the request itself is wrong (key, model name, params); retrying is pointless.
bool isRetryableFailure(int status, QNetworkReply::NetworkError error)
{
    if (status <= 0) {
        // No HTTP response at all: a pure network-layer failure, decide by the error code
        switch (error) {
        case QNetworkReply::ConnectionRefusedError:
        case QNetworkReply::RemoteHostClosedError:
        case QNetworkReply::HostNotFoundError:
        case QNetworkReply::TimeoutError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::NetworkSessionFailedError:
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyConnectionClosedError:
        case QNetworkReply::ProxyTimeoutError:
        case QNetworkReply::UnknownNetworkError:
            return true;
        default:
            return false;
        }
    }
    if (status == 408 || status == 429)
        return true;
    return status >= 500 && status <= 599;
}

// Parses Retry-After (seconds); returns 0 when absent or unrecognized
int retryAfterSeconds(QNetworkReply *reply)
{
    const QByteArray value = reply->rawHeader("Retry-After").trimmed();
    if (value.isEmpty())
        return 0;
    bool ok = false;
    const int sec = value.toInt(&ok);
    if (!ok || sec <= 0)
        return 0;
    return qMin(sec, 60);
}

// Exponential backoff with jitter; a server-provided Retry-After wins
int backoffMs(int attempt, int retryAfterSec)
{
    if (retryAfterSec > 0)
        return retryAfterSec * 1000;
    int delay = 500 * (1 << qMin(attempt, 4)); // 0.5s -> 1s -> 2s -> 4s -> 8s (capped)
    delay = qMin(delay, 8000);
    return delay + QRandomGenerator::global()->bounded(0, 250); // jitter, so many clients do not retry at once
}

} // namespace

HttpStreamTransport::HttpStreamTransport(QObject *parent)
    : QObject(parent)
{
}

HttpStreamTransport::~HttpStreamTransport()
{
    cancel();
}

QString HttpStreamTransport::chatCompletionsUrl(const QString &baseUrl)
{
    QString url = baseUrl.trimmed();
    if (url.isEmpty())
        return QString();
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    if (!url.endsWith(QLatin1String("/chat/completions")))
        url += QStringLiteral("/chat/completions");
    return url;
}

void HttpStreamTransport::start(const QByteArray &requestBody, const QString &endpoint)
{
    m_requestBody = requestBody;
    m_endpoint = endpoint;
    m_attempt = 0;
    m_active = true;
    startRequest();
}

void HttpStreamTransport::startRequest()
{
    ++m_attempt;

    m_lineBuffer.clear();
    m_rawBody.clear();
    m_reported = false;
    m_canceled = false;
    m_truncated = false;
    m_answerBytes = 0;

    QNetworkRequest networkRequest{QUrl(m_endpoint)};
    TlsPolicy::prepareRequest(networkRequest);
    networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!m_config.apiKey.isEmpty()) {
        networkRequest.setRawHeader("Authorization", "Bearer " + m_config.apiKey.toUtf8());
    }
    networkRequest.setRawHeader("Accept",
                                m_config.stream ? "text/event-stream" : "application/json");

    if (!m_manager)
        m_manager = new QNetworkAccessManager(this);

    m_reply = m_manager->post(networkRequest, m_requestBody);
    // Verify the pin once the handshake completes and before the body is sent; disconnect on mismatch to keep the key safe.
    connect(m_reply, &QNetworkReply::encrypted, this,
            [this, url = m_endpoint]() { onTlsHandshake(QUrl(url)); });
    connect(m_reply, &QNetworkReply::readyRead, this, &HttpStreamTransport::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &HttpStreamTransport::onReplyFinished);

    if (!m_timeout) {
        m_timeout = new QTimer(this);
        m_timeout->setSingleShot(true);
        connect(m_timeout, &QTimer::timeout, this, &HttpStreamTransport::onTimeout);
    }
    armTimeout();
}

// Pin check during the handshake. At encrypted() Qt has not sent the HTTP request body yet,
// so disconnecting here never hands the API key or source code to an intercepting gateway.
void HttpStreamTransport::onTlsHandshake(const QUrl &url)
{
    if (!m_reply)
        return;

    const TlsPolicy::PinDecision decision = TlsPolicy::checkPin(
        m_reply->sslConfiguration(), url.host(),
        m_config.tlsPinHost, m_config.tlsPins);

    switch (decision.result) {
    case TlsPolicy::PinResult::Learned:
        // First connection / host change: record nothing and send no body until the UI confirms
        m_awaitingTrust = true;
        m_pendingTrustHost = decision.host;
        m_pendingTrustPin = decision.actualPin;
        m_pendingTrustCertificate = m_reply->sslConfiguration().peerCertificate();
        m_reply->abort();
        emit tlsTrustRequired(decision.host, m_pendingTrustCertificate);
        break;
    case TlsPolicy::PinResult::Mismatch: {
        const QSslCertificate certificate = m_reply->sslConfiguration().peerCertificate();
        qCWarning(lcTls) << "event=pin_mismatch phase=provider host=" << decision.host
                         << "expected=" << m_config.tlsPins
                         << "actual=" << decision.actualPin;
        m_tlsError = decision.message;
        TlsPolicy::logPinEvent(QStringLiteral("mismatch"), decision.host, m_config.tlsPins,
                               decision.actualPin, certificate);
        // Pause the request and wait for the UI: confirming appends the new pin and resends, rejecting aborts
        m_awaitingPinUpdate = true;
        m_pendingPinHost = decision.host;
        m_pendingPinActual = decision.actualPin;
        m_pendingPinCertificate = certificate;
        // Notify synchronously first (the UI side uses a queued connection, so no modal dialog here), then abort,
        // so the body has already stopped sending before the UI handles it
        emit tlsPinMismatch(decision.host, m_config.tlsPins, decision.actualPin, certificate);
        m_reply->abort();
        break;
    }
    case TlsPolicy::PinResult::Unavailable:
        m_tlsError = decision.message;
        m_reply->abort();
        break;
    case TlsPolicy::PinResult::Matched:
        break;
    }
}

// Idle timeout: re-armed on every chunk. A long answer is not killed by a total-duration limit,
// yet a half-dead connection that is up but silent is still caught in time.
void HttpStreamTransport::armTimeout()
{
    if (!m_timeout)
        return;
    m_timeout->start(qMax(1, m_config.timeoutSec) * 1000);
}

void HttpStreamTransport::cancel()
{
    if (!m_active)
        return;
    m_active = false;
    m_canceled = true;
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    if (m_retryTimer)
        m_retryTimer->stop(); // may be waiting in backoff, in which case m_reply is null
    if (m_timeout)
        m_timeout->stop();
    if (m_reply)
        m_reply->abort();
}

void HttpStreamTransport::resolveTlsTrust(bool accepted)
{
    if (!m_awaitingTrust)
        return;

    m_awaitingTrust = false;
    if (!accepted) {
        m_active = false;
        emit requestFailed(tr("Canceled: the certificate fingerprint of the first connection was not trusted,"
                              " so the request was not sent."));
        return;
    }

    m_config.tlsPinHost = m_pendingTrustHost;
    m_config.tlsPins = TlsPolicy::appendPin(m_config.tlsPins, m_pendingTrustPin);
    TlsPolicy::logPinEvent(QStringLiteral("learned"), m_pendingTrustHost, m_config.tlsPins,
                           m_pendingTrustPin, m_pendingTrustCertificate);
    emit tlsPinLearned(m_pendingTrustHost, m_pendingTrustPin, m_pendingTrustCertificate);

    // Handshake already succeeded and the body was never sent; restart the same request after confirmation.
    // The resend does not count as a retry, so the time the user takes does not eat the retry budget.
    m_tlsError.clear();
    m_reported = false;
    m_canceled = false;
    m_attempt = 0;
    startRequest();
}

void HttpStreamTransport::resolveTlsPinUpdate(bool accepted)
{
    if (!m_awaitingPinUpdate)
        return;

    m_awaitingPinUpdate = false;
    if (!accepted) {
        TlsPolicy::logPinEvent(QStringLiteral("rejected"), m_pendingPinHost, m_config.tlsPins,
                               m_pendingPinActual, m_pendingPinCertificate);
        m_active = false;
        emit requestFailed(tr("Aborted: the certificate fingerprint was not updated, so this request was not"
                              " sent."));
        return;
    }

    m_config.tlsPinHost = m_pendingPinHost;
    m_config.tlsPins = TlsPolicy::appendPin(m_config.tlsPins, m_pendingPinActual);
    TlsPolicy::logPinEvent(QStringLiteral("updated"), m_pendingPinHost, m_config.tlsPins,
                           m_pendingPinActual, m_pendingPinCertificate);
    emit tlsPinLearned(m_pendingPinHost, m_pendingPinActual, m_pendingPinCertificate);

    // The body was never sent: resend the same request after confirmation, without spending a retry
    m_tlsError.clear();
    m_reported = false;
    m_canceled = false;
    m_attempt = 0;
    startRequest();
}

// Schedules a backoff retry for retryable transient failures. Once content has been delivered there is
// no retry, or the user would see a duplicated answer.
bool HttpStreamTransport::maybeRetry(int status, QNetworkReply::NetworkError error,
                                     int retryAfterSec, const QString &reason)
{
    if (m_config.maxRetries <= 0 || m_attempt > m_config.maxRetries)
        return false;
    if (!isRetryableFailure(status, error))
        return false;
    if (m_answerBytes > 0)
        return false;

    const int delay = backoffMs(m_attempt - 1, retryAfterSec);
    emit notice(tr("Request failed (%1); retrying in %2 s (attempt %3/%4)")
                    .arg(reason)
                    .arg(QString::number(delay / 1000.0, 'f', 1))
                    .arg(m_attempt)
                    .arg(m_config.maxRetries));

    if (!m_retryTimer) {
        m_retryTimer = new QTimer(this);
        m_retryTimer->setSingleShot(true);
        connect(m_retryTimer, &QTimer::timeout, this, &HttpStreamTransport::startRequest);
    }
    m_retryTimer->start(delay);
    return true;
}

void HttpStreamTransport::onTimeout()
{
    if (!m_reply)
        return;
    m_reported = true;
    m_canceled = true;
    m_active = false;
    emit requestFailed(tr("Connection idle timeout (no data for over %1 s)").arg(qMax(1, m_config.timeoutSec)));
    m_reply->abort();
}

void HttpStreamTransport::onReadyRead()
{
    if (!m_reply)
        return;
    consumeData(m_reply->readAll());
    if (m_reply) // data received counts as activity, so reset the idle timeout
        armTimeout();
}

void HttpStreamTransport::consumeData(const QByteArray &data)
{
    if (data.isEmpty())
        return;

    if (!m_config.stream) {
        m_rawBody += data;
        if (m_rawBody.size() > kMaxBufferedBytes)
            abortOversize(kMaxBufferedBytes);
        return;
    }

    m_lineBuffer += data;
    int index = -1;
    while ((index = m_lineBuffer.indexOf('\n')) >= 0) {
        QByteArray line = m_lineBuffer.left(index);
        m_lineBuffer.remove(0, index + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.startsWith("data:")) {
            handleSseLine(line);
        } else {
            // On error the server returns plain JSON (not SSE); keep it so the original error text can surface
            m_rawBody += line;
            m_rawBody += '\n';
            if (m_rawBody.size() > kMaxBufferedBytes) {
                abortOversize(kMaxBufferedBytes);
                return;
            }
        }
    }
    // Too much left over after splitting full lines means the server never sends a newline (not valid SSE).
    // This must be checked after splitting: one read may contain many valid short lines,
    // and checking before would flag normal responses as oversized.
    if (m_lineBuffer.size() > kMaxBufferedBytes)
        abortOversize(kMaxBufferedBytes);
}

void HttpStreamTransport::handleSseLine(const QByteArray &line)
{
    if (m_reported || m_canceled) // already terminated: drop further data so nothing surfaces after an error/cancel
        return;
    if (line.isEmpty() || !line.startsWith("data:"))
        return;

    const QByteArray payload = line.mid(5).trimmed();
    if (payload.isEmpty())
        return;
    if (payload == "[DONE]")
        return;

    const QJsonDocument doc = QJsonDocument::fromJson(payload);
    if (!doc.isObject())
        return;

    const QJsonObject object = doc.object();
    if (object.contains(QStringLiteral("error"))) {
        reportFailure(payload, QString());
        // The server may keep streaming: hang up now so nothing leaks out after the failure
        if (m_reply) {
            m_canceled = true;
            m_reply->abort();
        }
        return;
    }

    const QJsonArray choices = object.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty())
        return;

    const QJsonObject choice = choices.first().toObject();
    // finish_reason may appear in any chunk; length means the answer was cut by the length cap
    if (choice.value(QStringLiteral("finish_reason")).toString() == QLatin1String("length"))
        m_truncated = true;
    // Streaming puts content in delta.content; some compatible implementations put the whole text in message.content
    QString text = choice.value(QStringLiteral("delta")).toObject()
                       .value(QStringLiteral("content"))
                       .toString();
    if (text.isEmpty()) {
        text = choice.value(QStringLiteral("message")).toObject()
                   .value(QStringLiteral("content"))
                   .toString();
    }
    if (text.isEmpty())
        return;

    // The text must be kept to parse trailing tool-call fragments later, but must not grow without limit
    if (m_answerBytes + text.size() > kMaxAnswerBytes) {
        abortOversize(kMaxAnswerBytes);
        return;
    }
    m_answerBytes += text.size();
    emit textChunk(text);
}

void HttpStreamTransport::handleJsonResponse(const QByteArray &body)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) {
        reportFailure(body, tr("Failed to parse the response"));
        return;
    }

    const QJsonObject object = doc.object();
    if (object.contains(QStringLiteral("error"))) {
        reportFailure(body, QString());
        return;
    }

    const QJsonArray choices = object.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) {
        reportFailure(body, tr("The response contains no usable content"));
        return;
    }

    const QJsonObject choice = choices.first().toObject();
    if (choice.value(QStringLiteral("finish_reason")).toString() == QLatin1String("length"))
        m_truncated = true;
    const QString text = choice.value(QStringLiteral("message")).toObject()
                             .value(QStringLiteral("content")).toString();
    if (!text.isEmpty()) {
        if (text.size() > kMaxAnswerBytes) {
            abortOversize(kMaxAnswerBytes);
            return;
        }
        m_answerBytes += text.size();
        emit textChunk(text);
    }
}

// Buffer over the cap: no sane response is this large, so it is a broken or malicious server.
// Fail and disconnect here without retrying (the same server would just push it all again).
void HttpStreamTransport::abortOversize(int limitBytes)
{
    if (m_reported || m_canceled)
        return;
    m_reported = true;
    m_canceled = true;
    m_active = false;
    if (m_timeout)
        m_timeout->stop();
    m_lineBuffer.clear();
    m_rawBody.clear();
    emit requestFailed(tr("Response too large (over %1 MB), aborted").arg(limitBytes / (1024 * 1024)));
    if (m_reply)
        m_reply->abort();
}

void HttpStreamTransport::reportFailure(const QByteArray &body, const QString &fallback)
{
    if (m_reported || m_canceled)
        return;
    m_reported = true;
    m_active = false;

    // Prefer surfacing the server's error.message, which makes key/model-name problems easy to locate
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject()) {
        const QJsonValue error = doc.object().value(QStringLiteral("error"));
        if (error.isObject()) {
            const QString message = error.toObject().value(QStringLiteral("message")).toString();
            if (!message.isEmpty()) {
                emit requestFailed(message);
                return;
            }
        }
    }

    if (!fallback.isEmpty()) {
        emit requestFailed(fallback);
        return;
    }

    const QString text = QString::fromUtf8(body).trimmed();
    emit requestFailed(text.isEmpty() ? tr("The API returned an unknown error") : text.left(400));
}

void HttpStreamTransport::onReplyFinished()
{
    if (m_timeout)
        m_timeout->stop();

    QNetworkReply *reply = m_reply;
    if (!reply)
        return;
    m_reply = nullptr;
    reply->disconnect(this);
    reply->deleteLater();

    // User cancel or idle timeout: the connection was aborted and the device closed, so neither read nor report
    if (m_canceled)
        return;

    // Waiting for user confirmation on the first connection: this abort is expected, the request restarts after
    if (m_awaitingTrust)
        return;

    // Waiting for user confirmation on a pin mismatch: same here, the pin is appended and the request resent
    if (m_awaitingPinUpdate)
        return;

    // Pin verification failed: m_tlsError was set during the handshake, so report it once from here
    if (!m_tlsError.isEmpty()) {
        const QString message = m_tlsError;
        m_tlsError.clear();
        reportFailure(QByteArray(), message);
        return;
    }

    const QByteArray tail = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    const int retryAfter = retryAfterSeconds(reply);
    const QString reason = status > 0 ? QStringLiteral("HTTP %1").arg(status) : errorString;

    if (m_config.stream) {
        // The tail may still hold a final SSE chunk (some servers do not end with a newline)
        consumeData(tail);
        if (status >= 200 && status < 300 && error == QNetworkReply::NoError) {
            // An error may already have been reported mid-stream (an SSE error event); completed must not be emitted now
            if (m_reported)
                return;
            m_active = false;
            emit completed(m_truncated);
            return;
        }
        // The error body may lack a trailing newline and still sit in the partial-line buffer
        if (!m_lineBuffer.isEmpty()) {
            m_rawBody += m_lineBuffer;
            m_lineBuffer.clear();
        }
        if (maybeRetry(status, error, retryAfter, reason))
            return;
        reportFailure(m_rawBody, errorString);
        return;
    }

    m_rawBody += tail;
    if (status >= 200 && status < 300 && error == QNetworkReply::NoError) {
        handleJsonResponse(m_rawBody);
        if (!m_reported) {
            m_active = false;
            emit completed(m_truncated);
        }
        return;
    }
    if (maybeRetry(status, error, retryAfter, reason))
        return;
    reportFailure(m_rawBody, errorString);
}
