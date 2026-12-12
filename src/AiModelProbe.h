// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIMODELPROBE_H
#define AIMODELPROBE_H

#include <QHash>
#include <QObject>
#include <QSslCertificate>
#include <QString>
#include <QStringList>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;
class QTimer;
class QUrl;

// Probe an OpenAI-compatible endpoint:
//   1. GET {base}/models first to fetch the available model list;
//   2. when the endpoint offers no list (a 404 is common on plan gateways), fall back to
//      /v1/models on the same host for candidates;
//   3. probe each candidate with a minimal chat request and keep only the models that work;
//   4. if still no candidates, degrade to one minimal request with the given model to verify
//      the key.
class AiModelProbe : public QObject
{
    Q_OBJECT

public:
    explicit AiModelProbe(QObject *parent = nullptr);

    void probe(const QString &baseUrl, const QString &apiKey, const QString &model,
               const QString &tlsPinHost = QString(),
               const QStringList &tlsPins = QStringList());
    void cancel();
    // First-connection confirmation: if accepted, record the fingerprint and continue from
    // the step that was aborted
    void resolveTlsTrust(bool accepted);
    // Outcome of a saved-fingerprint mismatch: if accepted, append the new fingerprint and
    // continue; if rejected, stop probing
    void resolveTlsPinUpdate(bool accepted);
    bool isRunning() const { return m_reply != nullptr; }
    // Context windows declared in /models metadata (model id -> tokens); models without a
    // declaration are absent.
    QHash<QString, int> contextLengths() const { return m_contextLengths; }

signals:
    // On ok=false, message is the failure reason; listed=true means models is the usable list
    // after liveness filtering, listed=false means only the single model was verified.
    void probed(bool ok, const QStringList &models, bool listed, const QString &message);
    // Leaf certificate public-key fingerprint learned on first connection (or when the
    // endpoint host changed)
    void tlsPinLearned(const QString &host, const QString &pinSha256,
                       const QSslCertificate &certificate);
    // The saved fingerprint does not match this handshake; the probe request was aborted
    // before sending the body
    void tlsPinMismatch(const QString &host, const QStringList &expectedPins,
                        const QString &actualPin, const QSslCertificate &certificate);
    // First connection (or host change): the UI must confirm whether to record this
    // certificate fingerprint before continuing
    void tlsTrustRequired(const QString &host, const QSslCertificate &certificate);

private:
    void requestModels();
    void requestCatalogFallback(const QString &reason);
    void requestChatFallback(const QString &reason);
    void probeNextCandidate();
    void probeModel(const QString &model);
    void finishCandidateProbe();
    void finish(bool ok, const QStringList &models, bool listed, const QString &message);
    void armTimeout(int timeoutMs);
    // Apply the shared TLS configuration to probe requests and enforce certificate pinning
    // during the handshake
    QNetworkRequest requestFor(const QString &url) const;
    void watchTls(QNetworkReply *reply, const QUrl &url);

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timer = nullptr;
    QString m_baseUrl;
    QString m_apiKey;
    QString m_model;
    QStringList m_discovered; // list returned by /models (possibly empty)
    QHash<QString, int> m_contextLengths; // context windows from /models metadata
    bool m_hasList = false;
    QStringList m_candidates; // candidate models to probe one by one
    QStringList m_verified;   // models that passed the liveness probe
    QString m_reason;         // reason for the first failure of the list endpoint
    QString m_currentError;   // reason the current model failed its liveness probe
    QString m_pinHost;        // TOFU certificate pinning
    QStringList m_pins;
    QString m_tlsError;       // reason the certificate pinning failed
    bool m_awaitingTrust = false;
    QString m_pendingTrustHost;
    QString m_pendingTrustPin;
    QSslCertificate m_pendingTrustCertificate;
    std::function<void()> m_resumeAfterTrust; // continue from the aborted step after confirmation
    // Fingerprint mismatch awaiting UI confirmation: on confirm, append the new fingerprint
    // and continue from the interruption point
    bool m_awaitingPinUpdate = false;
    QString m_pendingPinHost;
    QString m_pendingPinActual;
    QSslCertificate m_pendingPinCertificate;
};

#endif // AIMODELPROBE_H
