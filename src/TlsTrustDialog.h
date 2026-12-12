// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TLSTRUSTDIALOG_H
#define TLSTRUSTDIALOG_H

#include <QDialog>
#include <QSslCertificate>

// Certificate confirmation dialog for the first connection (or when the endpoint host changes).
//
// The information shown here supports recording the certificate for later change detection
// and judging whether the issuer fits the current network environment. It does not suggest
// that a fingerprint alone lets the user decide whether the server is trustworthy.
class TlsTrustDialog : public QDialog
{
    Q_OBJECT

public:
    TlsTrustDialog(const QString &host, const QSslCertificate &certificate,
                   QWidget *parent = nullptr);
};

#endif // TLSTRUSTDIALOG_H
