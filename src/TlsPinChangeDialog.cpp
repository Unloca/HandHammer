// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TlsPinChangeDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

TlsPinChangeDialog::TlsPinChangeDialog(const QString &host, const QStringList &storedPins,
                                       const QString &storedIssuer, const QString &storedSubject,
                                       const QString &storedValidity,
                                       const QSslCertificate &currentCertificate, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("TLS certificate fingerprint changed"));

    const QString actualPin = TlsPolicy::spkiSha256(currentCertificate);
    m_risk = TlsPolicy::classifyPinChange(storedIssuer, storedSubject, currentCertificate);

    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(
        tr("The certificate presented in the TLS handshake with %1 does not match the saved"
           " pin.\nThe request was aborted before the API key and source code were sent, so"
           " the server never received this request body.")
            .arg(host),
        this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *riskLabel = new QLabel(this);
    riskLabel->setWordWrap(true);
    switch (m_risk) {
    case TlsPolicy::PinChangeRisk::Renewal:
        riskLabel->setText(
            tr("Assessment: issuer and subject are unchanged, so this may be a normal server"
               " renewal.\nA fingerprint change alone does not prove safety, though; update only"
               " if you trust the current network."));
        riskLabel->setStyleSheet(QStringLiteral("color: #b9770e; font-weight: bold;"));
        break;
    case TlsPolicy::PinChangeRisk::Changed:
        riskLabel->setText(
            tr("Assessment: issuer or subject changed, which is a higher risk.\nA server"
               " certificate change or a CDN node switch can cause this, but it may also mean"
               " the certificate is being replaced by an intermediate gateway. Confirm that the"
               " current network is trustworthy, and verify it through an out-of-band channel"
               " if necessary."));
        riskLabel->setStyleSheet(QStringLiteral("color: #c0392b; font-weight: bold;"));
        break;
    case TlsPolicy::PinChangeRisk::Unknown:
        riskLabel->setText(
            tr("Assessment: the old record has no certificate details (the fingerprint was"
               " saved before the upgrade), so a normal renewal cannot be ruled in or"
               " out.\nTreat it as high risk: verify it through an out-of-band channel before"
               " deciding whether to update."));
        riskLabel->setStyleSheet(QStringLiteral("color: #c0392b; font-weight: bold;"));
        break;
    }
    layout->addWidget(riskLabel);

    auto makePinEdit = [this](const QString &value, const QString &placeholder) {
        auto *edit = new QLineEdit(this);
        edit->setReadOnly(true);
        edit->setText(value.isEmpty() ? placeholder : value);
        edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        edit->setCursorPosition(0);
        edit->setToolTip(tr("Full SHA-256 fingerprint; select it to copy"));
        return edit;
    };
    auto makeValueLabel = [this](const QString &value) {
        auto *label = new QLabel(value.isEmpty() ? tr("(not recorded)") : value, this);
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return label;
    };

    auto *form = new QFormLayout();
    form->addRow(tr("Host"), makeValueLabel(host));
    form->addRow(tr("Saved fingerprint"), makePinEdit(storedPins.value(0), tr("(not recorded)")));
    if (storedPins.size() > 1) {
        form->addRow(tr("Backup fingerprints"),
                     makeValueLabel(tr("%1 entries:\n%2")
                                        .arg(storedPins.size() - 1)
                                        .arg(storedPins.mid(1).join(QLatin1Char('\n')))));
    }
    form->addRow(tr("Current fingerprint"), makePinEdit(actualPin, tr("(could not read the certificate)")));
    form->addRow(tr("Saved issuer"), makeValueLabel(storedIssuer));
    form->addRow(tr("Current issuer"),
                 makeValueLabel(TlsPolicy::certificateIssuer(currentCertificate)));
    form->addRow(tr("Saved subject"), makeValueLabel(storedSubject));
    form->addRow(tr("Current subject"),
                 makeValueLabel(TlsPolicy::certificateSubject(currentCertificate)));
    form->addRow(tr("Saved validity"), makeValueLabel(storedValidity));
    form->addRow(tr("Current validity"),
                 makeValueLabel(TlsPolicy::certificateValidity(currentCertificate)));
    layout->addLayout(form);

    auto *note = new QLabel(
        tr("Updating only changes the fingerprint saved on this machine (the old one is"
           " kept as a backup); the aborted request is retried automatically."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    m_ack = new QCheckBox(
        m_risk == TlsPolicy::PinChangeRisk::Renewal
            ? tr("I confirm this is a normal server renewal and I trust the current network")
            : tr("I have verified this certificate change (for example a server certificate"
                 " change or a CDN switch) and want to update the pin"),
        this);
    layout->addWidget(m_ack);

    auto *buttons = new QDialogButtonBox(this);
    auto *abortButton = buttons->addButton(tr("Abort only, do not update"), QDialogButtonBox::RejectRole);
    m_update = buttons->addButton(tr("Update fingerprint"), QDialogButtonBox::AcceptRole);
    m_update->setEnabled(false);
    // Default action and Esc both abort, so the update button cannot be hit by accident
    abortButton->setDefault(true);
    connect(m_ack, &QCheckBox::toggled, this, [this](bool checked) {
        m_update->setEnabled(checked);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        m_updateRequested = true;
        accept();
    });
    layout->addWidget(buttons);

    // Two full fingerprint rows plus multi-line notes: fixed width gives true height, no clipping
    layout->activate();
    const int width = 760;
    const int height = qMax(layout->heightForWidth(width), layout->minimumSize().height());
    resize(width, height);
    setMinimumSize(width, height);
}
