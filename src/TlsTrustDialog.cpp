// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TlsTrustDialog.h"

#include "TlsPolicy.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

QString issuerText(const QSslCertificate &certificate)
{
    QStringList organizations = certificate.issuerInfo(QSslCertificate::Organization);
    organizations.removeAll(QString());
    if (!organizations.isEmpty())
        return organizations.join(QStringLiteral(", "));

    QStringList commonNames = certificate.issuerInfo(QSslCertificate::CommonName);
    commonNames.removeAll(QString());
    if (!commonNames.isEmpty())
        return commonNames.join(QStringLiteral(", "));

    return QObject::tr("Unknown");
}

QString validityText(const QSslCertificate &certificate)
{
    const QDateTime from = certificate.effectiveDate().toLocalTime();
    const QDateTime to = certificate.expiryDate().toLocalTime();
    if (!from.isValid() || !to.isValid())
        return QObject::tr("Unknown");
    return QObject::tr("%1 to %2")
        .arg(from.toString(QStringLiteral("yyyy-MM-dd")),
             to.toString(QStringLiteral("yyyy-MM-dd")));
}

} // namespace

TlsTrustDialog::TlsTrustDialog(const QString &host, const QSslCertificate &certificate,
                               QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("First connection: confirm and record the certificate"));
    setModal(true);

    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(
        tr("Connecting to %1.\n\nThe host name matches and system CA validation passed. This"
           " time the public key fingerprint of the server certificate will be recorded, so"
           " later connections can be checked for replacement.")
            .arg(host),
        this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *form = new QFormLayout();
    form->addRow(tr("Host"), new QLabel(host, this));
    form->addRow(tr("Issuer"), new QLabel(issuerText(certificate), this));
    form->addRow(tr("Valid"), new QLabel(validityText(certificate), this));

    const QString pin = TlsPolicy::spkiSha256(certificate);
    auto *pinEdit = new QLineEdit(pin.isEmpty() ? tr("(no certificate obtained)") : pin, this);
    pinEdit->setReadOnly(true);
    pinEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    pinEdit->setCursorPosition(0);

    auto *pinRow = new QHBoxLayout();
    pinRow->addWidget(pinEdit, 1);
    auto *copyButton = new QPushButton(tr("Copy fingerprint"), this);
    copyButton->setEnabled(!pin.isEmpty());
    pinRow->addWidget(copyButton);
    form->addRow(tr("Public key fingerprint (SHA-256)"), pinRow);
    layout->addLayout(form);

    auto *note = new QLabel(
        tr("On the first connection a fingerprint cannot reveal a man-in-the-middle: it"
           " only proves identity when compared with a value obtained through an"
           " out-of-band channel.\n\nIf you are on a public network, check whether the"
           " \"Issuer\" above is the gateway's TLS inspection proxy; if you cannot tell,"
           " cancel and connect from a trusted network instead. You do not need to judge"
           " whether the fingerprint itself is \"safe\"; it is recorded so that later"
           " connections can be checked for changes."),
        this);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: #666;"));
    layout->addWidget(note);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Continue and record"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    layout->addWidget(buttons);

    connect(copyButton, &QPushButton::clicked, this, [copyButton, pin]() {
        QApplication::clipboard()->setText(pin);
        copyButton->setText(tr("Copied"));
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // The body wraps to the window width, but sizeHint() underestimates the height for the
    // ideal width and the layout clips the wrapped labels top and bottom. So fix the content
    // width first, then let heightForWidth() compute the real height at that width.
    layout->activate();
    const int width = 620;
    const int height = qMax(layout->heightForWidth(width), layout->minimumSize().height());
    resize(width, height);
    setMinimumSize(width, height);
}
