// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AISETTINGSDIALOG_H
#define AISETTINGSDIALOG_H

#include "ExternalCommandProvider.h"

#include <QDialog>

class QComboBox;
class QDialogButtonBox;
class QEvent;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QSpinBox;
class QToolButton;

// AI settings: choose a preset (TRAE CLI / custom / loopback self-test), edit the external command
// parameters, and self-test the protocol on the spot
class AiSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AiSettingsDialog(const ExternalCommandProvider::Config &config, QWidget *parent = nullptr);
    ~AiSettingsDialog() override;

    ExternalCommandProvider::Config config() const;
    void setConfig(const ExternalCommandProvider::Config &config);

    // Preset commands
    static QString traePresetCommand();   // traecli exec --json (requires traecli login first)
    static QString traePresetRequestMode(); // request mode for the preset: "traecli"
    static QString echoPresetCommand();   // loopback self-test: checks the protocol without network

signals:
    // The user clicked 「登录」: the main window reuses the existing terminal login flow
    void loginRequested(const QString &cliPath);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override; // re-check login state when the window is reactivated

private:
    void applyPreset(int index);
    void updateNote(int index);
    void runTest();
    void updateDetection();     // probe for traecli and refresh the status text
    void checkLoginStatus();    // query traecli login status asynchronously
    void updateAccountInfo();   // read the current account from traecli's credential file
    void updateStatusLabel();   // combine the 「探测 / 登录 / 账号」 status lines
    void syncWrappedHeights();  // recompute wrapped label heights for the current width so they are not squashed
    void logoutCli();           // log out the current traecli account
    void browseCommand();       // pick the traecli executable manually
    void loadAvailableModels(); // run `traecli models` asynchronously and fill the model combo
    void updateModelRow();      // the model combo only shows in traecli event-stream mode
    QString detectedCli() const; // executable path for the current command (empty when not found)
    ExternalCommandProvider::Config configFromWidgets() const;

    QComboBox *m_presetBox = nullptr;
    QLabel *m_statusLabel = nullptr;
    QToolButton *m_advancedToggle = nullptr;
    QWidget *m_advancedPanel = nullptr;
    QLineEdit *m_commandEdit = nullptr;
    QLineEdit *m_workDirEdit = nullptr;
    QSpinBox *m_timeoutSpin = nullptr;
    QSpinBox *m_idleTimeoutSpin = nullptr;
    QComboBox *m_encodingBox = nullptr;
    QComboBox *m_requestModeBox = nullptr;
    // TRAE CLI built-in models: editable combo, candidates from `traecli models`, manual input allowed.
    QComboBox *m_modelBox = nullptr;
    QWidget *m_modelLabel = nullptr;
    QString m_modelsLoadedFor;   // executable path whose model list loaded successfully, skips repeat queries
    QProcess *m_modelsProcess = nullptr; // process currently loading the model list
    QString m_detectionText;   // probe result text; login state and account get separate lines
    QString m_loginText;
    QString m_accountText;
    QProcess *m_statusProcess = nullptr;
    bool m_loginCheckTimedOut = false;
    QPushButton *m_browseButton = nullptr;
    QPushButton *m_loginButton = nullptr;
    QPushButton *m_logoutButton = nullptr;
    // The sandbox level moved to the bottom of the AI panel; the existing value is kept as-is here
    // so saving the settings does not reset it
    ExternalCommandProvider::Config::SandboxMode m_sandboxMode =
        ExternalCommandProvider::Config::SandboxMode::WorkspaceWrite;
    QPlainTextEdit *m_envEdit = nullptr;
    QLabel *m_note = nullptr;
    QPlainTextEdit *m_testOutput = nullptr;
    QPushButton *m_testButton = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    ExternalCommandProvider *m_testProvider = nullptr;
};

#endif // AISETTINGSDIALOG_H
