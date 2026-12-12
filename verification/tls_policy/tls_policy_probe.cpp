// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// TLS 策略验证探针：不启动 GUI，也不访问网络，直接验证 TlsPolicy 的三条安全约束。
// 复现方式见同目录 run.sh。

#include "TlsPolicy.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QList>
#include <QNetworkRequest>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QString>
#include <QTextStream>
#include <QUrl>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const QString &name, const QString &detail = QString())
{
    ++g_checks;
    QTextStream out(stdout);
    if (condition) {
        out << "PASS  " << name << '\n';
        return;
    }
    ++g_failures;
    out << "FAIL  " << name;
    if (!detail.isEmpty())
        out << "  (" << detail << ')';
    out << '\n';
}

QList<QSslCertificate> loadCertificates(const QString &path)
{
    return QSslCertificate::fromPath(path, QSsl::Pem);
}

QString certificateFingerprint(const QSslCertificate &certificate)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(certificate.toDer(), QCryptographicHash::Sha256).toHex());
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const QString fixtureDir = QStringLiteral(HANDHAMMER_SOURCE_DIR)
        + QStringLiteral("/verification/tls_policy/fixtures");
    const QString leafPath = fixtureDir + QStringLiteral("/leaf.crt");
    const QString roguePath = fixtureDir + QStringLiteral("/rogue-ca.crt");

    // ---- 1. 只允许 https；本机回环可用 http ----
    check(TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("https://api.openai.com/v1"))),
          "https 允许");
    check(TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://127.0.0.1:8000/v1"))),
          "http 回环 127.0.0.1 允许");
    check(TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://127.0.0.2:8000/v1"))),
          "http 回环 127.0.0.2 允许");
    check(TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://localhost:8080/v1"))),
          "http localhost 允许");
    check(TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://[::1]:8080/v1"))),
          "http IPv6 回环允许");

    check(!TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://api.openai.com/v1"))),
          "http 公网主机拒绝");
    check(!TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://192.168.1.10:8000/v1"))),
          "http 局域网主机拒绝");
    check(!TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("http://10.0.0.5/v1"))),
          "http 私网 10/8 拒绝");
    check(!TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("ftp://example.com/x"))),
          "非 http(s) 协议拒绝");
    check(!TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("https://user:pass@example.com/v1"))),
          "URL 内嵌凭据拒绝");
    check(!TlsPolicy::isAllowedEndpoint(QUrl(QStringLiteral("api.openai.com/v1"))),
          "缺少 scheme 拒绝");

    // ---- 2. 显式 CA：环境变量指向攻击者 CA 时也不能加载它 ----
    const QList<QSslCertificate> caCertificates = TlsPolicy::caCertificates();
    check(!caCertificates.isEmpty(), "显式 CA 列表非空",
          QStringLiteral("source=%1").arg(TlsPolicy::trustedCaSource()));
    check(TlsPolicy::sslConfiguration().caCertificates().size() == caCertificates.size(),
          "请求 SSL 配置使用显式 CA 列表");
    check(TlsPolicy::sslConfiguration().protocol() == QSsl::TlsV1_2OrLater,
          "最低协议版本为 TLS 1.2");
    check(TlsPolicy::sslConfiguration().peerVerifyMode() == QSslSocket::VerifyPeer,
          "强制校验对端证书");

    QNetworkRequest prepared;
    TlsPolicy::prepareRequest(prepared);
    check(prepared.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt()
              == QNetworkRequest::ManualRedirectPolicy,
          "请求禁止自动跨主机重定向");
    check(prepared.sslConfiguration().caCertificates().size() == caCertificates.size(),
          "prepareRequest 实际套用了显式 CA");

    const QList<QSslCertificate> rogueCertificates = loadCertificates(roguePath);
    check(rogueCertificates.size() == 1, "攻击者 CA 夹具可加载");
    if (rogueCertificates.size() == 1) {
        const QString rogueFingerprint = certificateFingerprint(rogueCertificates.first());
        bool rogueTrusted = false;
        for (const QSslCertificate &certificate : caCertificates) {
            if (certificateFingerprint(certificate) == rogueFingerprint) {
                rogueTrusted = true;
                break;
            }
        }
        if (TlsPolicy::trustedCaSource() == QLatin1String("qt-system")) {
            QTextStream(stdout) << "SKIP  固定 CA 包不存在，无法验证环境变量隔离\n";
        } else {
            check(!rogueTrusted, "SSL_CERT_FILE/SSL_CERT_DIR 指定的攻击者 CA 未被信任");
        }
    }

    // ---- 3. SPKI 固定：首次学习、命中、不一致拒绝 ----
    const QList<QSslCertificate> leafCertificates = loadCertificates(leafPath);
    check(leafCertificates.size() == 1, "叶子证书夹具可加载");
    if (leafCertificates.size() != 1)
        return 1;

    // 由 fixtures/leaf.crt 计算：
    // openssl x509 -in leaf.crt -pubkey -noout | openssl pkey -pubin -outform der | sha256sum
    // 重新生成夹具证书时需同步更新此常量。
    const QString expectedPin =
        QStringLiteral("5bf5abee1def4872472f6f8b45de8a4e14b351c8d03b3873e06b6cbccb0b3a5c");
    const QString pin = TlsPolicy::spkiSha256(leafCertificates.first());
    check(pin == expectedPin, "叶子证书 SPKI SHA-256 与 openssl 结果一致", pin);
    check(TlsPolicy::leafSpkiSha256(leafCertificates) == expectedPin,
          "证书链取第一张（叶子）计算指纹");

    QString spaced = pin.toUpper();
    for (int i = spaced.size() - 2; i > 0; i -= 2)
        spaced.insert(i, QLatin1Char(':'));
    check(TlsPolicy::normalizePin(spaced) == pin, "指纹大小写/冒号归一化");
    check(TlsPolicy::isPinFormatValid(pin), "64 位十六进制指纹格式有效");
    check(!TlsPolicy::isPinFormatValid(pin.left(63)), "截断指纹格式无效");
    check(!TlsPolicy::isPinFormatValid(QString(64, QLatin1Char('z'))), "非十六进制指纹格式无效");

    TlsPolicy::PinDecision decision = TlsPolicy::checkPin(
        leafCertificates, QStringLiteral("api.example.com"), QString(), QStringList());
    check(decision.result == TlsPolicy::PinResult::Learned
              && decision.actualPin == expectedPin,
          "首次连接按 TOFU 学习指纹");

    decision = TlsPolicy::checkPin(leafCertificates, QStringLiteral("api.example.com"),
                                   QStringLiteral("old.example.com"), QStringList{pin});
    check(decision.result == TlsPolicy::PinResult::Learned,
          "接口主机变更后重新学习，不复用旧主机指纹");

    decision = TlsPolicy::checkPin(leafCertificates, QStringLiteral("api.example.com"),
                                   QStringLiteral("API.EXAMPLE.COM"), QStringList{spaced});
    check(decision.result == TlsPolicy::PinResult::Matched, "主机大小写与指纹格式归一化后命中");

    decision = TlsPolicy::checkPin(leafCertificates, QStringLiteral("api.example.com"),
                                   QStringLiteral("api.example.com"),
                                   QStringList{QString(64, QLatin1Char('0'))});
    check(decision.result == TlsPolicy::PinResult::Mismatch && !decision.message.isEmpty(),
          "指纹不一致时拒绝并给出原因");

    // 多 pin 集合：命中任意一条即通过，服务端换证时旧指纹仍可作为备用
    decision = TlsPolicy::checkPin(
        leafCertificates, QStringLiteral("api.example.com"), QStringLiteral("api.example.com"),
        QStringList{QString(64, QLatin1Char('0')), pin});
    check(decision.result == TlsPolicy::PinResult::Matched, "备用指纹命中即视为一致");

    const QStringList appended =
        TlsPolicy::appendPin(QStringList{QString(64, QLatin1Char('0'))}, pin);
    check(appended.size() == 2 && appended.first() == expectedPin,
          "新指纹排在最前，旧指纹保留为备用");
    check(TlsPolicy::appendPin(appended, pin).size() == 2, "重复追加不产生重复项");
    check(TlsPolicy::appendPin(QStringList{}, pin, 1).size() == 1, "集合上限生效");

    decision = TlsPolicy::checkPin(QList<QSslCertificate>(), QStringLiteral("api.example.com"),
                                   QStringLiteral("api.example.com"), QStringList{pin});
    check(decision.result == TlsPolicy::PinResult::Unavailable,
          "拿不到对端证书时拒绝");

    // 证书变更分级：只比较颁发者与主体，Renewal 仍需界面显式确认
    const QSslCertificate &leaf = leafCertificates.first();
    const QString issuer = TlsPolicy::certificateIssuer(leaf);
    const QString subject = TlsPolicy::certificateSubject(leaf);
    check(issuer != QStringLiteral("Unknown") && !issuer.isEmpty(),
          "可从证书读取颁发者", issuer);
    check(subject != QStringLiteral("Unknown") && !subject.isEmpty(),
          "可从证书读取主体", subject);
    check(TlsPolicy::certificateValidity(leaf) != QStringLiteral("Unknown"),
          "可从证书读取有效期", TlsPolicy::certificateValidity(leaf));
    check(TlsPolicy::classifyPinChange(issuer, subject, leaf)
              == TlsPolicy::PinChangeRisk::Renewal,
          "颁发者与主体一致时判为疑似正常续期");
    check(TlsPolicy::classifyPinChange(issuer, subject + QStringLiteral(" (old)"), leaf)
              == TlsPolicy::PinChangeRisk::Changed,
          "主体变化时判为高风险");
    check(TlsPolicy::classifyPinChange(QString(), subject, leaf)
              == TlsPolicy::PinChangeRisk::Unknown,
          "旧记录缺少元数据时判为无法判断");

    QTextStream out(stdout);
    out << "\n" << (g_failures == 0 ? "OK" : "FAILED") << ": " << g_checks
        << " checks, " << g_failures << " failure(s)\n";
    return g_failures == 0 ? 0 : 1;
}
