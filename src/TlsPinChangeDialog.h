// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TLSPINCHANGEDIALOG_H
#define TLSPINCHANGEDIALOG_H

#include "TlsPolicy.h"

#include <QDialog>
#include <QSslCertificate>
#include <QString>

class QCheckBox;
class QPushButton;

// Shown when the stored public-key pin differs from this handshake: diff plus graded confirmation.
// It only presents the evidence: default action is abort; 「更新指纹」 needs the ack box.
// The caller decides whether/where to update the pin; this dialog only returns updateRequested().
class TlsPinChangeDialog : public QDialog
{
    Q_OBJECT
public:
    TlsPinChangeDialog(const QString &host, const QStringList &storedPins,
                       const QString &storedIssuer, const QString &storedSubject,
                       const QString &storedValidity,
                       const QSslCertificate &currentCertificate,
                       QWidget *parent = nullptr);

    TlsPolicy::PinChangeRisk risk() const { return m_risk; }
    bool updateRequested() const { return m_updateRequested; }

private:
    TlsPolicy::PinChangeRisk m_risk = TlsPolicy::PinChangeRisk::Unknown;
    bool m_updateRequested = false;
    QCheckBox *m_ack = nullptr;
    QPushButton *m_update = nullptr;
};

#endif // TLSPINCHANGEDIALOG_H
