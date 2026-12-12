// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiModelProbe.h"

#include "OpenAiCompatProvider.h"
#include "TlsPolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace {

constexpr int kModelsTimeoutMs = 20000;
constexpr int kCandidateTimeoutMs = 8000;
constexpr int kMaxProbeCandidates = 8;
const QString kChatSuffix = QStringLiteral("/chat/completions");

QString modelsUrl(const QString &baseUrl)
{
    QString base = baseUrl.trimmed();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    if (base.endsWith(kChatSuffix))
        base.chop(kChatSuffix.size());
    return base + QStringLiteral("/models");
}

// Model catalog on the same host. Subscription-style gateways (e.g. Tencent Cloud TokenHub's
// /plan/v3) do not serve /models, but /v1/models at the same host root lists the catalog and can
// still supply candidates.
QString hostCatalogUrl(const QString &baseUrl)
{
    const QUrl url(baseUrl.trimmed());
    if (!url.isValid() || url.host().isEmpty())
        return QString();

    QUrl catalog;
    catalog.setScheme(url.scheme().isEmpty() ? QStringLiteral("https") : url.scheme());
    catalog.setHost(url.host());
    if (url.port() > 0)
        catalog.setPort(url.port());
    catalog.setPath(QStringLiteral("/v1/models"));
    return catalog.toString();
}

QStringList parseModelIds(const QByteArray &body)
{
    QStringList models;
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject())
        return models;

    const QJsonArray data = doc.object().value(QStringLiteral("data")).toArray();
    for (const QJsonValue &value : data) {
        const QString id = value.toObject().value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && !models.contains(id))
            models.append(id);
    }
    return models;
}

// Gateways report the context window in different fields: OpenRouter uses context_length,
// vLLM uses max_model_len, and some nest it under meta / limits.
int modelContextLength(const QJsonObject &model)
{
    static const QStringList kTopKeys = {
        QStringLiteral("context_length"), QStringLiteral("max_model_len"),
        QStringLiteral("context_window"), QStringLiteral("max_context_length"),
        QStringLiteral("max_input_tokens"),
    };
    static const QStringList kNestedKeys = {
        QStringLiteral("meta"), QStringLiteral("limits"), QStringLiteral("top_provider"),
    };
    const auto read = [](const QJsonObject &object) -> int {
        for (const QString &key : kTopKeys) {
            const int value = object.value(key).toInt(0);
            if (value > 0)
                return value;
        }
        return 0;
    };
    int value = read(model);
    if (value > 0)
        return value;
    for (const QString &key : kNestedKeys) {
        value = read(model.value(key).toObject());
        if (value > 0)
            return value;
    }
    return 0;
}

QHash<QString, int> parseModelContextLengths(const QByteArray &body)
{
    QHash<QString, int> lengths;
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject())
        return lengths;
    const QJsonArray data = doc.object().value(QStringLiteral("data")).toArray();
    for (const QJsonValue &value : data) {
        const QJsonObject model = value.toObject();
        const QString id = model.value(QStringLiteral("id")).toString();
        const int tokens = modelContextLength(model);
        if (!id.isEmpty() && tokens >= 1024)
            lengths.insert(id, tokens);
    }
    return lengths;
}

// Catalogs also list image/video/speech/embedding models; probing those is pointless
bool looksLikeChatModel(const QString &id)
{
    static const QStringList kNonChatKeywords = {
        QStringLiteral("image"),      QStringLiteral("video"),   QStringLiteral("3d"),
        QStringLiteral("asr"),        QStringLiteral("tts"),     QStringLiteral("speech"),
        QStringLiteral("voice"),      QStringLiteral("music"),   QStringLiteral("embedding"),
        QStringLiteral("rerank"),     QStringLiteral("dubbing"), QStringLiteral("avatar"),
        QStringLiteral("polygen"),    QStringLiteral("texture"), QStringLiteral("rigging"),
        QStringLiteral("retopology"), QStringLiteral("panorama"),
    };
    const QString lower = id.toLower();
    for (const QString &keyword : kNonChatKeywords) {
        if (lower.contains(keyword))
            return false;
    }
    return true;
}

// Take the leading letters of the model id as the family name: hy3 -> hy, deepseek-v4-pro -> deepseek
QString modelFamily(const QString &id)
{
    const QString lower = id.toLower();
    int index = 0;
    while (index < lower.size() && lower.at(index).isLetter())
        ++index;
    return lower.left(index);
}

// Order: current model > same family followed by a version digit (hy3/hy4-preview) > other
// models in the family (hy-mt2-pro) > everything else
int candidateTier(const QString &id, const QString &current, const QString &family)
{
    if (!current.isEmpty() && id.compare(current, Qt::CaseInsensitive) == 0)
        return 0;

    const QString lower = id.toLower();
    if (!family.isEmpty() && lower.startsWith(family) && lower.size() > family.size())
        return lower.at(family.size()).isDigit() ? 1 : 2;
    return 3;
}

// Some catalogs are incomplete (measured: Tencent Cloud TokenHub's hy4 works but is missing from
// /v1/models), so known vendors get a fallback candidate list to avoid missing a usable model.
QStringList knownCandidates(const QString &baseUrl)
{
    const QString lower = baseUrl.toLower();
    if (lower.contains(QLatin1String("tencentmaas")) || lower.contains(QLatin1String("tokenhub"))) {
        return {QStringLiteral("hy3"), QStringLiteral("hy4"), QStringLiteral("hy4-preview")};
    }
    return QStringList();
}

// Merge the catalog and the fallback candidates, order by priority and truncate to cap the
// number of probe requests
QStringList buildCandidates(const QStringList &catalog, const QString &current,
                            const QStringList &extra)
{
    const QString active = current.trimmed();
    const QString family = modelFamily(active);

    QStringList candidates;
    const auto append = [&candidates](const QString &id) {
        if (!id.isEmpty() && !candidates.contains(id, Qt::CaseInsensitive))
            candidates.append(id);
    };

    append(active);
    for (const QString &id : catalog) {
        if (looksLikeChatModel(id))
            append(id);
    }
    for (const QString &id : extra)
        append(id);

    std::stable_sort(candidates.begin(), candidates.end(),
                     [&active, &family](const QString &left, const QString &right) {
                         const int leftTier = candidateTier(left, active, family);
                         const int rightTier = candidateTier(right, active, family);
                         if (leftTier != rightTier)
                             return leftTier < rightTier;
                         if (left.size() != right.size())
                             return left.size() < right.size();
                         return left < right;
                     });

    if (candidates.size() > kMaxProbeCandidates)
        candidates = candidates.mid(0, kMaxProbeCandidates);
    return candidates;
}

QNetworkRequest chatRequest(const QString &baseUrl, const QString &apiKey)
{
    QNetworkRequest request(QUrl(OpenAiCompatProvider::chatCompletionsUrl(baseUrl)));
    TlsPolicy::prepareRequest(request);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + apiKey.toUtf8());
    return request;
}

QByteArray chatPayload(const QString &model)
{
    QJsonObject message;
    message.insert(QStringLiteral("role"), QStringLiteral("user"));
    message.insert(QStringLiteral("content"), QStringLiteral("ping"));

    QJsonObject payload;
    payload.insert(QStringLiteral("model"), model);
    payload.insert(QStringLiteral("messages"), QJsonArray{message});
    payload.insert(QStringLiteral("max_tokens"), 8);
    payload.insert(QStringLiteral("stream"), false);
    return QJsonDocument(payload).toJson(QJsonDocument::Compact);
}

// Best-effort readable reason from an error response; falls back to the raw response snippet
QString errorText(const QByteArray &body, int status, const QString &networkError)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject()) {
        const QJsonObject object = doc.object();
        const QJsonObject error = object.value(QStringLiteral("error")).toObject();
        QString message = error.value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = object.value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = object.value(QStringLiteral("message_zh")).toString();
        if (!message.isEmpty())
            return message;
    }

    const QString raw = QString::fromUtf8(body).trimmed();
    if (!raw.isEmpty())
        return raw.left(300);
    if (!networkError.isEmpty())
        return networkError;
    return QStringLiteral("HTTP %1").arg(status);
}

QByteArray bearer(const QString &apiKey)
{
    return QByteArrayLiteral("Bearer ") + apiKey.toUtf8();
}

} // namespace

AiModelProbe::AiModelProbe(QObject *parent)
    : QObject(parent)
{
    m_network = new QNetworkAccessManager(this);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        if (m_reply)
            m_reply->abort();
    });
}

void AiModelProbe::cancel()
{
    m_timer->stop();
    m_candidates.clear();
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    m_resumeAfterTrust = nullptr;
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
}

void AiModelProbe::probe(const QString &baseUrl, const QString &apiKey, const QString &model,
                         const QString &tlsPinHost, const QStringList &tlsPins)
{
    cancel();
    m_baseUrl = baseUrl;
    m_apiKey = apiKey;
    m_model = model;
    m_pinHost = tlsPinHost;
    m_pins = tlsPins;
    m_tlsError.clear();
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    m_resumeAfterTrust = nullptr;
    m_discovered.clear();
    m_contextLengths.clear();
    m_hasList = false;
    m_verified.clear();
    m_reason.clear();
    m_currentError.clear();

    const QString endpointError = TlsPolicy::endpointError(QUrl(modelsUrl(m_baseUrl)));
    if (!endpointError.isEmpty()) {
        finish(false, QStringList(), false, endpointError);
        return;
    }
    requestModels();
}

QNetworkRequest AiModelProbe::requestFor(const QString &url) const
{
    QNetworkRequest request{QUrl(url)};
    TlsPolicy::prepareRequest(request);
    return request;
}

// Verify the certificate pin after the handshake completes but before the request body is sent,
// so a probe never hands the API key to an intercepting gateway
void AiModelProbe::watchTls(QNetworkReply *reply, const QUrl &url)
{
    connect(reply, &QNetworkReply::encrypted, this, [this, reply, url]() {
        if (reply != m_reply)
            return; // Already cancelled or a new request took over
        const TlsPolicy::PinDecision decision = TlsPolicy::checkPin(
            reply->sslConfiguration(), url.host(),
            m_pinHost, m_pins);
        switch (decision.result) {
        case TlsPolicy::PinResult::Learned:
            // First connection or host change: pause probing until the UI confirms, then record
            // the pin and continue
            m_awaitingTrust = true;
            m_pendingTrustHost = decision.host;
            m_pendingTrustPin = decision.actualPin;
            m_pendingTrustCertificate = reply->sslConfiguration().peerCertificate();
            reply->abort();
            emit tlsTrustRequired(decision.host, m_pendingTrustCertificate);
            break;
        case TlsPolicy::PinResult::Mismatch: {
            const QSslCertificate certificate = reply->sslConfiguration().peerCertificate();
            qCWarning(lcTls) << "event=pin_mismatch phase=probe host=" << decision.host
                             << "expected=" << m_pins
                             << "actual=" << decision.actualPin;
            m_tlsError = decision.message;
            TlsPolicy::logPinEvent(QStringLiteral("mismatch"), decision.host, m_pins,
                                   decision.actualPin, certificate);
            // Pause probing and wait for the UI: on confirm append the new pin and continue,
            // on reject stop
            m_awaitingPinUpdate = true;
            m_pendingPinHost = decision.host;
            m_pendingPinActual = decision.actualPin;
            m_pendingPinCertificate = certificate;
            // The settings-page connection only records the pending change and shows no modal;
            // abort after notifying
            emit tlsPinMismatch(decision.host, m_pins, decision.actualPin, certificate);
            reply->abort();
            break;
        }
        case TlsPolicy::PinResult::Unavailable:
            m_tlsError = decision.message;
            reply->abort();
            break;
        case TlsPolicy::PinResult::Matched:
            break;
        }
    });
}

void AiModelProbe::armTimeout(int timeoutMs)
{
    m_timer->start(timeoutMs);
}

void AiModelProbe::requestModels()
{
    m_resumeAfterTrust = [this]() { requestModels(); };
    const QString url = modelsUrl(m_baseUrl);
    QNetworkRequest request = requestFor(url);
    request.setRawHeader("Authorization", bearer(m_apiKey));
    request.setRawHeader("Accept", "application/json");

    m_reply = m_network->get(request);
    watchTls(m_reply, QUrl(url));
    armTimeout(kModelsTimeoutMs);
    connect(m_reply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return; // Already cancelled
        m_reply = nullptr;
        m_timer->stop();

        if (m_awaitingTrust || m_awaitingPinUpdate) {
            reply->deleteLater();
            return; // This abort waits for user confirmation, it is not a failure
        }

        if (!m_tlsError.isEmpty()) {
            const QString message = m_tlsError;
            m_tlsError.clear();
            reply->deleteLater();
            finish(false, QStringList(), false, message);
            return;
        }

        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString networkError = reply->errorString();
        reply->deleteLater();

        const QStringList models = status == 200 ? parseModelIds(body) : QStringList();
        if (!models.isEmpty()) {
            // The listing may be public and require no auth, so a real chat call must confirm the key works
            m_discovered = models;
            m_contextLengths = parseModelContextLengths(body);
            m_hasList = true;
            if (m_model.trimmed().isEmpty()) {
                finish(true, models, true, QString());
                return;
            }
            requestChatFallback(QString());
            return;
        }

        // This endpoint serves no model list (404 is common on subscription gateways): use
        // /v1/models on the same host for candidates
        requestCatalogFallback(errorText(body, status, networkError));
    });
}

void AiModelProbe::requestCatalogFallback(const QString &reason)
{
    const QString catalogUrl = hostCatalogUrl(m_baseUrl);
    if (catalogUrl.isEmpty()) {
        requestChatFallback(reason);
        return;
    }

    QNetworkRequest request = requestFor(catalogUrl);
    request.setRawHeader("Authorization", bearer(m_apiKey));
    request.setRawHeader("Accept", "application/json");

    m_resumeAfterTrust = [this, reason]() { requestCatalogFallback(reason); };
    m_reply = m_network->get(request);
    watchTls(m_reply, QUrl(catalogUrl));
    armTimeout(kModelsTimeoutMs);
    connect(m_reply, &QNetworkReply::finished, this, [this, reason]() {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        m_reply = nullptr;
        m_timer->stop();

        if (m_awaitingTrust || m_awaitingPinUpdate) {
            reply->deleteLater();
            return;
        }

        if (!m_tlsError.isEmpty()) {
            const QString message = m_tlsError;
            m_tlsError.clear();
            reply->deleteLater();
            finish(false, QStringList(), false, message);
            return;
        }

        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();

        const QStringList catalog = status == 200 ? parseModelIds(body) : QStringList();
        if (catalog.isEmpty()) {
            // No catalog either: fall back to verifying the current model only
            requestChatFallback(reason);
            return;
        }
        m_contextLengths = parseModelContextLengths(body);

        m_candidates = buildCandidates(catalog, m_model, knownCandidates(m_baseUrl));
        if (m_candidates.isEmpty()) {
            requestChatFallback(reason);
            return;
        }

        m_reason = reason;
        probeNextCandidate();
    });
}

void AiModelProbe::probeNextCandidate()
{
    if (m_candidates.isEmpty()) {
        finishCandidateProbe();
        return;
    }

    probeModel(m_candidates.takeFirst());
}

void AiModelProbe::probeModel(const QString &model)
{
    m_resumeAfterTrust = [this, model]() { probeModel(model); };
    m_reply = m_network->post(chatRequest(m_baseUrl, m_apiKey), chatPayload(model));
    watchTls(m_reply, QUrl(OpenAiCompatProvider::chatCompletionsUrl(m_baseUrl)));
    armTimeout(kCandidateTimeoutMs);
    connect(m_reply, &QNetworkReply::finished, this, [this, model]() {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        m_reply = nullptr;
        m_timer->stop();

        if (m_awaitingTrust || m_awaitingPinUpdate) {
            reply->deleteLater();
            return;
        }

        if (!m_tlsError.isEmpty()) {
            const QString message = m_tlsError;
            m_tlsError.clear();
            reply->deleteLater();
            finish(false, QStringList(), false, message);
            return;
        }

        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString networkError = reply->errorString();
        reply->deleteLater();

        if (status == 200)
            m_verified.append(model);
        else if (m_currentError.isEmpty()
                 && model.compare(m_model.trimmed(), Qt::CaseInsensitive) == 0)
            m_currentError = errorText(body, status, networkError);

        probeNextCandidate();
    });
}

void AiModelProbe::finishCandidateProbe()
{
    const QString current = m_model.trimmed();
    if (m_verified.isEmpty()) {
        finish(false, QStringList(), false,
               m_currentError.isEmpty() ? m_reason : m_currentError);
        return;
    }

    // Some candidates work but the configured model is not among them: hand back the usable list
    // so the user can switch directly
    if (!current.isEmpty() && !m_verified.contains(current)) {
        finish(false, m_verified, true,
               m_currentError.isEmpty() ? m_reason : m_currentError);
        return;
    }

    finish(true, m_verified, true, QString());
}

void AiModelProbe::requestChatFallback(const QString &reason)
{
    if (m_model.trimmed().isEmpty()) {
        finish(m_hasList, m_discovered, m_hasList, reason);
        return;
    }

    m_resumeAfterTrust = [this, reason]() { requestChatFallback(reason); };
    m_reply = m_network->post(chatRequest(m_baseUrl, m_apiKey), chatPayload(m_model.trimmed()));
    watchTls(m_reply, QUrl(OpenAiCompatProvider::chatCompletionsUrl(m_baseUrl)));
    armTimeout(kModelsTimeoutMs);
    connect(m_reply, &QNetworkReply::finished, this, [this, reason]() {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        m_reply = nullptr;
        m_timer->stop();

        if (m_awaitingTrust || m_awaitingPinUpdate) {
            reply->deleteLater();
            return;
        }

        if (!m_tlsError.isEmpty()) {
            const QString message = m_tlsError;
            m_tlsError.clear();
            reply->deleteLater();
            finish(false, QStringList(), false, message);
            return;
        }

        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString networkError = reply->errorString();
        reply->deleteLater();

        if (status == 200) {
            const QStringList models = m_hasList ? m_discovered
                                                 : QStringList{m_model.trimmed()};
            finish(true, models, m_hasList, reason);
            return;
        }
        finish(false, m_hasList ? m_discovered : QStringList(), m_hasList,
               errorText(body, status, networkError));
    });
}

void AiModelProbe::resolveTlsTrust(bool accepted)
{
    if (!m_awaitingTrust)
        return;
    m_awaitingTrust = false;

    if (!accepted) {
        m_resumeAfterTrust = nullptr;
        finish(false, QStringList(), false,
               tr("Canceled: the certificate fingerprint of the first connection was not trusted,"
                  " so the probe request was not sent."));
        return;
    }

    m_pinHost = m_pendingTrustHost;
    m_pins = TlsPolicy::appendPin(m_pins, m_pendingTrustPin);
    TlsPolicy::logPinEvent(QStringLiteral("learned"), m_pendingTrustHost, m_pins,
                           m_pendingTrustPin, m_pendingTrustCertificate);
    emit tlsPinLearned(m_pendingTrustHost, m_pendingTrustPin, m_pendingTrustCertificate);

    // Resume from the step that was aborted: listing, catalog, single candidate or fallback chat
    auto resume = m_resumeAfterTrust;
    m_resumeAfterTrust = nullptr;
    if (resume)
        resume();
    else
        finish(false, QStringList(), false, tr("The probe cannot be resumed after the certificate confirmation; please retry."));
}

void AiModelProbe::resolveTlsPinUpdate(bool accepted)
{
    if (!m_awaitingPinUpdate)
        return;
    m_awaitingPinUpdate = false;

    if (!accepted) {
        m_resumeAfterTrust = nullptr;
        TlsPolicy::logPinEvent(QStringLiteral("rejected"), m_pendingPinHost, m_pins,
                               m_pendingPinActual, m_pendingPinCertificate);
        finish(false, QStringList(), false,
               tr("Aborted: the certificate fingerprint was not updated, so the probe request was"
                  " not sent."));
        return;
    }

    m_pinHost = m_pendingPinHost;
    m_pins = TlsPolicy::appendPin(m_pins, m_pendingPinActual);
    TlsPolicy::logPinEvent(QStringLiteral("updated"), m_pendingPinHost, m_pins,
                           m_pendingPinActual, m_pendingPinCertificate);
    emit tlsPinLearned(m_pendingPinHost, m_pendingPinActual, m_pendingPinCertificate);

    // Resume probing from the step that was aborted
    auto resume = m_resumeAfterTrust;
    m_resumeAfterTrust = nullptr;
    if (resume)
        resume();
    else
        finish(false, QStringList(), false, tr("The probe cannot be resumed after the certificate confirmation; please retry."));
}

void AiModelProbe::finish(bool ok, const QStringList &models, bool listed, const QString &message)
{
    m_timer->stop();
    m_awaitingTrust = false;
    m_awaitingPinUpdate = false;
    m_resumeAfterTrust = nullptr;
    emit probed(ok, models, listed, message);
}
