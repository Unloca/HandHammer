// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AICOMMANDDIALOG_H
#define AICOMMANDDIALOG_H

#include "CommandAllowList.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QString>

class QCheckBox;
class QEvent;
class QKeyEvent;
class QLabel;
class QPlainTextEdit;
class QShowEvent;

// Confirmation dialog for commands that an AI request wants to run locally.
// Commands can be long (multi-line scripts or huge argument lists); putting them into a label
// would stretch the window past the screen and truncate the content, so they are always shown
// in full inside a read-only text box with scrollbars.
//
// Key handling (guarding against accidental actions):
//   - no default button, so Enter neither runs nor cancels;
//   - running requires Ctrl+Enter, canceling is Esc;
//   - any Enter/Esc arriving within 400 ms of the dialog appearing is dropped -- when the user
//     has just pressed Enter to send a prompt in the AI panel, the dialog that pops up right after
//     would treat that same Enter as a refusal, making the AI abandon or rewrite its plan
//     without the user noticing.
class AiCommandDialog : public QDialog
{
    Q_OBJECT

public:
    // riskLevel: 0/1/2 map to low/medium/high risk, used only for hint text and colors;
    // riskReason: the reason given by local rules; purpose: the model's self-described intent (may be empty).
    AiCommandDialog(const QString &command, const QString &workingDir, const QString &program,
                    QWidget *parent = nullptr, int riskLevel = 2,
                    const QString &riskReason = QString(),
                    const QString &purpose = QString());

    // Allow scope chosen by the user. Meaningful only when exec() returns Accepted;
    // anything other than Once means "do not ask again for the same command in the same directory".
    CommandAllowScope allowScope() const;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Returns true when this dialog consumed the key press; it is not propagated further
    bool handleCommandKey(QKeyEvent *event);

    QPlainTextEdit *m_commandView = nullptr;
    QCheckBox *m_sessionCheck = nullptr;
    QCheckBox *m_persistCheck = nullptr;
    QLabel *m_riskLabel = nullptr;
    QLabel *m_purposeLabel = nullptr;
    // Start of the key guard window: timing begins at construction
    QElapsedTimer m_ready;
};

#endif // AICOMMANDDIALOG_H
