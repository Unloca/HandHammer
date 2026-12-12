// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TlsPolicy.h"

#include "LegacyPaths.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QLoggingCategory>
#include <QNetworkRequest>
#include <QSslKey>
#include <QSslSocket>
#include <QStringList>
#include <QUrl>

Q_LOGGING_CATEGORY(lcTls, "handhammer.tls")

namespace {

QStringList trustedBundlePaths()
{
    // These files are produced by each distribution's update-ca-certificates/update-ca-trust;
    // enterprise CAs installed by the administrator are merged into them, but process environment
    // variables are not consulted.
    return {
        QStringLiteral("/etc/ssl/certs/ca-certificates.crt"),              // Debian/Ubuntu
        QStringLiteral("/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem"), // Fedora/RHEL
        QStringLiteral("/etc/pki/tls/certs/ca-bundle.crt"),                // RHEL/CentOS
        QStringLiteral("/etc/ssl/ca-bundle.pem"),                          // openSUSE
        QStringLiteral("/etc/ssl/cert.pem"),                               // Alpine/some macOS setups
        QStringLiteral("/usr/local/etc/openssl/cert.pem"),                 // Manually installed OpenSSL
        QStringLiteral("/usr/local/share/certs/ca-root-nss.crt"),          // FreeBSD
    };
}

struct CaBundle
{
    QList<QSslCertificate> certificates;
    QString source;
};

const CaBundle &caBundle()
{
    static const CaBundle bundle = [] {
        CaBundle result;
        const bool trustOverride = qEnvironmentVariableIsSet("SSL_CERT_FILE")
            || qEnvironmentVariableIsSet("SSL_CERT_DIR");
        for (const QString &path : trustedBundlePaths()) {
            if (!QFileInfo::exists(path))
                continue;
            const QList<QSslCertificate> certificates =
                QSslCertificate::fromPath(path, QSsl::Pem);
            if (!certificates.isEmpty()) {
                result.certificates = certificates;
                result.source = path;
                qCInfo(lcTls) << "loaded trust anchors from" << path
                              << "count=" << certificates.size();
                if (trustOverride) {
                    qCWarning(lcTls) << "SSL_CERT_FILE/SSL_CERT_DIR is set; "
                                        "ignored in favor of the fixed system CA bundle";
                }
                return result;
            }
        }

        // Without a fixed CA bundle (e.g. Windows/macOS) the only fallback is Qt's system trust store.
        // That path may be affected by SSL_CERT_FILE/SSL_CERT_DIR, so the log states it explicitly.
        result.certificates = QSslConfiguration::systemCaCertificates();
        result.source = QStringLiteral("qt-system");
        qCWarning(lcTls) << "no fixed CA bundle found; falling back to Qt system store"
                         << "count=" << result.certificates.size();
        return result;
    }();
    return bundle;
}

// Drop empties and duplicates so a certificate field never shows "foo, , foo"
QStringList cleanedInfo(const QStringList &values)
{
    QStringList result;
    for (const QString &value : values) {
        const QString trimmed = value.trimmed();
        if (!trimmed.isEmpty() && !result.contains(trimmed))
            result.append(trimmed);
    }
    return result;
}

} // namespace

namespace TlsPolicy {

bool isLoopbackHost(const QString &host)
{
    if (host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0)
        return true;
    // The reserved localhost subdomains in RFC 6761 likewise never leave the machine
    if (host.endsWith(QLatin1String(".localhost"), Qt::CaseInsensitive))
        return true;

    QHostAddress address;
    if (address.setAddress(host))
        return address.isLoopback();
    return false;
}

QString endpointError(const QUrl &url)
{
    if (!url.isValid() || url.host().isEmpty())
        return QCoreApplication::translate(
            "TlsPolicy","Invalid endpoint URL: it must include a host name, for example https://api.example.com/v1");

    if (!url.userInfo().isEmpty())
        return QCoreApplication::translate(
            "TlsPolicy","The endpoint URL must not contain a user name or password; put the credentials in the API key field.");

    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("https"))
        return QString();

    if (scheme == QLatin1String("http")) {
        if (isLoopbackHost(url.host()))
            return QString(); // Loopback services such as a local vLLM/Ollama never leave the machine
        return QCoreApplication::translate(
            "TlsPolicy","Only https is allowed: this address uses plain http, so the API key, your prompts and source code can be read directly by a gateway or onlooker on the same network. Loopback addresses (127.0.0.1/::1/localhost) may still use http.");
    }

    if (scheme.isEmpty())
        return QCoreApplication::translate("TlsPolicy","The endpoint URL is missing the https:// prefix.");

    return QCoreApplication::translate("TlsPolicy","Only https is supported; loopback addresses may also use http.");
}

bool isAllowedEndpoint(const QUrl &url)
{
    return endpointError(url).isEmpty();
}

QList<QSslCertificate> caCertificates()
{
    return caBundle().certificates;
}

QString trustedCaSource()
{
    return caBundle().source;
}

QSslConfiguration sslConfiguration()
{
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setCaCertificates(caCertificates());
    configuration.setProtocol(QSsl::TlsV1_2OrLater);
    configuration.setPeerVerifyMode(QSslSocket::VerifyPeer);
    return configuration;
}

void prepareRequest(QNetworkRequest &request)
{
    request.setSslConfiguration(sslConfiguration());
    // Automatic redirects would carry the request to another host, while certificate pinning only
    // covers the original one. Switch to manual: callers treat 3xx as an error so Authorization is
    // never forwarded.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
}

QString normalizePin(const QString &pin)
{
    QString normalized;
    normalized.reserve(pin.size());
    for (const QChar ch : pin) {
        if (ch == QLatin1Char(':') || ch == QLatin1Char('-') || ch.isSpace())
            continue;
        normalized.append(ch.toLower());
    }
    return normalized;
}

bool isPinFormatValid(const QString &pin)
{
    const QString normalized = normalizePin(pin);
    if (normalized.size() != 64)
        return false;
    for (const QChar ch : normalized) {
        const ushort code = ch.unicode();
        const bool hex = (code >= '0' && code <= '9') || (code >= 'a' && code <= 'f');
        if (!hex)
            return false;
    }
    return true;
}

QString spkiSha256(const QSslCertificate &certificate)
{
    if (certificate.isNull())
        return QString();
    const QSslKey key = certificate.publicKey();
    if (key.isNull())
        return QString();
    // The DER encoding of a public key is exactly the SubjectPublicKeyInfo that pinning needs.
    return QString::fromLatin1(
        QCryptographicHash::hash(key.toDer(), QCryptographicHash::Sha256).toHex());
}

QString leafSpkiSha256(const QList<QSslCertificate> &chain)
{
    if (chain.isEmpty())
        return QString();
    return spkiSha256(chain.first());
}

QString certificateIssuer(const QSslCertificate &certificate)
{
    if (certificate.isNull())
        return QCoreApplication::translate("TlsPolicy","Unknown");

    const QStringList organizations =
        cleanedInfo(certificate.issuerInfo(QSslCertificate::Organization));
    if (!organizations.isEmpty())
        return organizations.join(QStringLiteral(", "));

    const QStringList commonNames = cleanedInfo(certificate.issuerInfo(QSslCertificate::CommonName));
    if (!commonNames.isEmpty())
        return commonNames.join(QStringLiteral(", "));

    return QCoreApplication::translate("TlsPolicy","Unknown");
}

QString certificateSubject(const QSslCertificate &certificate)
{
    if (certificate.isNull())
        return QCoreApplication::translate("TlsPolicy","Unknown");

    const QStringList organizations =
        cleanedInfo(certificate.subjectInfo(QSslCertificate::Organization));
    const QStringList commonNames =
        cleanedInfo(certificate.subjectInfo(QSslCertificate::CommonName));

    if (!organizations.isEmpty() && !commonNames.isEmpty()) {
        return organizations.join(QStringLiteral(", ")) + QStringLiteral(" / ")
            + commonNames.join(QStringLiteral(", "));
    }
    if (!organizations.isEmpty())
        return organizations.join(QStringLiteral(", "));
    if (!commonNames.isEmpty())
        return commonNames.join(QStringLiteral(", "));
    return QCoreApplication::translate("TlsPolicy","Unknown");
}

QString certificateValidity(const QSslCertificate &certificate)
{
    const QDateTime from = certificate.effectiveDate().toLocalTime();
    const QDateTime to = certificate.expiryDate().toLocalTime();
    if (!from.isValid() || !to.isValid())
        return QCoreApplication::translate("TlsPolicy","Unknown");
    return QCoreApplication::translate("TlsPolicy","%1 to %2")
        .arg(from.toString(QStringLiteral("yyyy-MM-dd")),
             to.toString(QStringLiteral("yyyy-MM-dd")));
}

PinChangeRisk classifyPinChange(const QString &storedIssuer, const QString &storedSubject,
                                const QSslCertificate &current)
{
    if (storedIssuer.trimmed().isEmpty() || storedSubject.trimmed().isEmpty()
        || current.isNull()) {
        return PinChangeRisk::Unknown;
    }

    const bool sameIssuer =
        storedIssuer.trimmed().compare(certificateIssuer(current), Qt::CaseSensitive) == 0;
    const bool sameSubject =
        storedSubject.trimmed().compare(certificateSubject(current), Qt::CaseSensitive) == 0;
    return sameIssuer && sameSubject ? PinChangeRisk::Renewal : PinChangeRisk::Changed;
}

PinDecision checkPin(const QList<QSslCertificate> &chain, const QString &urlHost,
                     const QString &storedHost, const QStringList &storedPins)
{
    PinDecision decision;
    decision.host = urlHost;
    decision.actualPin = leafSpkiSha256(chain);

    if (decision.actualPin.isEmpty()) {
        decision.result = PinResult::Unavailable;
        decision.message = QCoreApplication::translate("TlsPolicy","The server certificate public key could not be read, so this request was"
                                                                   " rejected.");
        return decision;
    }

    QStringList normalized;
    for (const QString &pin : storedPins) {
        const QString value = normalizePin(pin);
        if (!value.isEmpty() && !normalized.contains(value))
            normalized.append(value);
    }
    if (normalized.isEmpty() || storedHost.compare(urlHost, Qt::CaseInsensitive) != 0) {
        // First connection (or the user changed the endpoint host): record the current pin, TOFU style.
        decision.result = PinResult::Learned;
        return decision;
    }

    if (normalized.contains(decision.actualPin)) {
        decision.result = PinResult::Matched;
        return decision;
    }

    decision.result = PinResult::Mismatch;
    decision.message =
        QCoreApplication::translate(
            "TlsPolicy","The server certificate public-key fingerprint does not match the stored one (host %1). The server may have changed its certificate or switched CDN nodes, or an intermediary gateway may have replaced the certificate. The request was not sent; if you confirm that the server really changed its certificate, you can update the fingerprint in the AI model settings.")
            .arg(urlHost);
    return decision;
}

PinDecision checkPin(const QSslConfiguration &configuration, const QString &urlHost,
                     const QString &storedHost, const QStringList &storedPins)
{
    QList<QSslCertificate> chain = configuration.peerCertificateChain();
    if (chain.isEmpty()) {
        const QSslCertificate peer = configuration.peerCertificate();
        if (!peer.isNull())
            chain.append(peer);
    }
    return checkPin(chain, urlHost, storedHost, storedPins);
}

QStringList appendPin(const QStringList &pins, const QString &pin, int limit)
{
    const QString normalized = normalizePin(pin);
    QStringList result;
    if (!normalized.isEmpty())
        result.append(normalized);
    for (const QString &existing : pins) {
        const QString value = normalizePin(existing);
        if (value.isEmpty() || result.contains(value))
            continue;
        result.append(value);
    }
    const int bounded = qMax(1, limit);
    if (result.size() > bounded)
        result = result.mid(0, bounded);
    return result;
}

void logPinEvent(const QString &event, const QString &host, const QStringList &storedPins,
                 const QString &actualPin, const QSslCertificate &certificate)
{
    const QString dir = LegacyPaths::appDataDir();
    if (dir.isEmpty())
        return;
    QDir().mkpath(dir);
    const QString path = dir + QStringLiteral("/tls_pins.log");

    // Simple rotation: the log only serves post-mortem debugging, so not much history is needed
    constexpr qint64 kMaxLogBytes = 256 * 1024;
    if (QFileInfo(path).size() > kMaxLogBytes) {
        const QString rotated = path + QStringLiteral(".1");
        QFile::remove(rotated);
        QFile::rename(path, rotated);
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return;

    QString line = QStringLiteral("%1 event=%2 host=%3 pins=%4 actual=%5")
                       .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                            event,
                            host,
                            storedPins.join(QLatin1Char(',')),
                            actualPin);
    if (!certificate.isNull()) {
        line += QStringLiteral(" issuer=\"%1\" subject=\"%2\" validity=\"%3\"")
                    .arg(certificateIssuer(certificate), certificateSubject(certificate),
                         certificateValidity(certificate));
    }
    file.write(line.toUtf8());
    file.write("\n");
}

} // namespace TlsPolicy
