// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TLSPOLICY_H
#define TLSPOLICY_H

#include <QByteArray>
#include <QList>
#include <QLoggingCategory>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QString>
#include <QStringList>

Q_DECLARE_LOGGING_CATEGORY(lcTls)

class QNetworkRequest;
class QUrl;

// Transport-layer policy for AI requests. Centralizes three concerns so each network
// entry point does not reimplement them:
//   1. Allow only https (http is allowed for loopback), keeping plaintext keys/source off the wire;
//   2. Pin an explicit trust anchor, bypassing OpenSSL's SSL_CERT_FILE/SSL_CERT_DIR overrides;
//   3. Record the leaf public-key fingerprint on first connect (TOFU), then reject any mismatch.
namespace TlsPolicy {

// An empty string means allowed; otherwise returns a reason that can be shown to the user.
QString endpointError(const QUrl &url);
bool isAllowedEndpoint(const QUrl &url);
bool isLoopbackHost(const QString &host);

// Explicit trust anchors: prefer the CA bundle at the distro's fixed path (which already
// includes admin-installed enterprise CAs) and fall back to Qt's default store only when
// it is missing. The result is cached on demand.
QList<QSslCertificate> caCertificates();
QString trustedCaSource(); // CA source actually used, for logs and verification probes

// Shared SSL configuration for AI requests: TLS 1.2+, mandatory peer verification, explicit CA list.
QSslConfiguration sslConfiguration();
// Applies the configuration above to a request and forbids automatic cross-host redirects
// (so Authorization is never carried to another host).
void prepareRequest(QNetworkRequest &request);

// SHA-256 of the leaf certificate public key (SubjectPublicKeyInfo), 64 lowercase hex chars.
QString spkiSha256(const QSslCertificate &certificate);
QString leafSpkiSha256(const QList<QSslCertificate> &chain);
QString normalizePin(const QString &pin);
bool isPinFormatValid(const QString &pin);

enum class PinResult {
    Matched,     // Matches the stored fingerprint
    Learned,     // First connect or host change: accept and record
    Mismatch,    // Differs from the stored fingerprint: must reject
    Unavailable, // Peer certificate unavailable (not TLS, or handshake unfinished)
};

struct PinDecision
{
    PinResult result = PinResult::Unavailable;
    QString host;      // Host of this connection
    QString actualPin; // Actual leaf fingerprint (may be empty)
    QString message;   // Reason shown to the user on rejection
};

// Treats a storedHost/urlHost mismatch (including first use) as TOFU and returns Learned.
// storedPins is the fingerprint set for one host: matching any entry passes. When a server
// rotates its certificate, or rotates between several CDN nodes, old and new certificates
// can alternate, so keeping a few standby pins avoids false alarms.
PinDecision checkPin(const QList<QSslCertificate> &chain, const QString &urlHost,
                     const QString &storedHost, const QStringList &storedPins);
// Convenience overload for QNetworkReply::sslConfiguration(); falls back to peerCertificate when the chain is empty.
PinDecision checkPin(const QSslConfiguration &configuration, const QString &urlHost,
                     const QString &storedHost, const QStringList &storedPins);

// Appends a new fingerprint to the set: normalized, deduplicated, newest first;
// drops the oldest standby entry beyond limit. Returns whether anything changed.
QStringList appendPin(const QStringList &pins, const QString &pin, int limit = 3);

// Records one pin event (learned/matched/mismatch/updated/rejected) in tls_pins.log under
// AppDataLocation, rotating to .1 once the file exceeds 256 KiB.
// The log holds only host, fingerprint, and certificate display fields, never API keys or request bodies.
void logPinEvent(const QString &event, const QString &host, const QStringList &storedPins,
                 const QString &actualPin, const QSslCertificate &certificate);

// ---- Certificate display fields and fingerprint-change grading ----
// Issuer prefers Organization, then CommonName; subject reports both organization and host name.
// Returns "未知" when unavailable.
QString certificateIssuer(const QSslCertificate &certificate);
QString certificateSubject(const QSslCertificate &certificate);
QString certificateValidity(const QSslCertificate &certificate); // yyyy-MM-dd to yyyy-MM-dd

// Risk grading for a fingerprint change. Renewal only means issuer and subject are unchanged;
// it does not prove the change is safe, and the UI still needs explicit user confirmation
// before updating the pin.
enum class PinChangeRisk {
    Renewal, // Issuer and subject identical: likely a normal server-side renewal
    Changed, // Issuer or subject changed: high risk
    Unknown, // Old record lacks certificate info (pin saved before the upgrade), cannot tell
};
PinChangeRisk classifyPinChange(const QString &storedIssuer, const QString &storedSubject,
                                const QSslCertificate &current);

} // namespace TlsPolicy

#endif // TLSPOLICY_H
