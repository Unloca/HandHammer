// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIHTTPSETTINGSDIALOG_H
#define AIHTTPSETTINGSDIALOG_H

#include "AiModelStore.h"
#include "OpenAiCompatProvider.h"

#include <QDialog>
#include <QVector>

class QShowEvent;

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QDoubleSpinBox;
class QSpinBox;
class AiModelProbe;

// AI model settings: manage the model list on the left, edit the URL/key/model name of a
// single model on the right, with presets for common services such as Tencent Cloud;
// behavior options like timeout and retries apply to all models.
class AiHttpSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    AiHttpSettingsDialog(const QVector<AiModelProfile> &profiles, int currentIndex,
                         const OpenAiCompatProvider::Config &baseConfig,
                         QWidget *parent = nullptr);

    QVector<AiModelProfile> profiles() const { return m_profiles; }
    int currentIndex() const { return m_current; }
    OpenAiCompatProvider::Config config() const; // global options + connection info of the current model

    void accept() override;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void fillPresets();
    void applyPreset(int index);
    void addProfile();
    void removeProfile();
    void refreshList(int selectRow);
    void loadCurrentIntoForm();
    bool commitCurrent(); // write the form back into the current entry
    // Capability fields (window/price) are stored per current model id; on a model switch the
    // form is written back to the old model first
    void loadModelCapsIntoForm(const AiModelProfile &profile, const QString &modelId);
    void storeFormCaps(AiModelProfile &profile, const QString &modelId);
    void syncModelCapsWithEdit();
    OpenAiCompatProvider::Config configFromWidgets() const;
    void runTest();
    void startChatPing();                       // after a probe, send a real message to verify generation
    void runProbe(bool acceptAfterProbe);       // probe the key and list the available models
    void applyProbeResult(bool ok, const QStringList &models, bool listed, const QString &message);
    void updateAvailableModels(const QStringList &models);
    bool currentCredentialsVerified() const;
    bool isModified() const; // compare against the open-time snapshot to see if anything changed
    void updateInsecureHttpHint();
    bool confirmInsecureHttp(); // reject non-loopback http URLs outright
    void fitToContent();        // recompute the window size from the content (grow only), no clipping
    void scheduleFitToContent(); // compute once now, correct again after this event loop turn
    void updatePinLabel();      // refresh the certificate pinning state of the current entry
    void rememberPin(const QString &host, const QString &pinSha256,
                     const QSslCertificate &certificate);
    void applyPinToCurrent(const QString &host, const QString &pinSha256,
                           const QSslCertificate &certificate);
    void rememberPendingPinChange(const QString &host, const QStringList &expectedPins,
                                  const QString &actualPin,
                                  const QSslCertificate &certificate);
    void clearPendingPinChange();
    void handlePinChange();     // open the diff dialog and update the fingerprint after risk grading
    void resetPin();

    QVector<AiModelProfile> m_profiles;
    int m_current = 0;
    bool m_loading = false; // suppress commit while switching entries
    // Snapshot taken at open: clicking "OK" with no changes is treated as cancel, with no
    // network probing
    QVector<AiModelProfile> m_originalProfiles;
    int m_originalCurrent = 0;
    OpenAiCompatProvider::Config m_originalConfig;

    QListWidget *m_list = nullptr;
    QWidget *m_content = nullptr; // hosts all settings, used to size the window to the content
    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_presetBox = nullptr;
    QLineEdit *m_urlEdit = nullptr;
    QLineEdit *m_keyEdit = nullptr;
    QLineEdit *m_modelEdit = nullptr;
    QComboBox *m_availableBox = nullptr; // probed available models; selecting one fills in its name
    QSpinBox *m_timeoutSpin = nullptr;
    QSpinBox *m_retriesSpin = nullptr;
    QLabel *m_contextLabel = nullptr;  // "上下文窗口（当前模型）" label
    QSpinBox *m_contextSpin = nullptr; // context window of the current model (tokens)
    QString m_capsModel;               // which model id the capability fields in the form belong to
    QSpinBox *m_roundsSpin = nullptr;  // hard cap on tool-call rounds per answer
    QSpinBox *m_maxPromptSpin = nullptr; // input token budget per answer (0 = unlimited)
    QDoubleSpinBox *m_priceInSpin = nullptr;  // input price (CNY per million tokens)
    QDoubleSpinBox *m_priceOutSpin = nullptr; // output price (CNY per million tokens)
    QPlainTextEdit *m_systemEdit = nullptr;
    QCheckBox *m_streamCheck = nullptr;
    QCheckBox *m_editsCheck = nullptr;
    QCheckBox *m_patchVerifyCheck = nullptr; // auto syntax check after staging C/C++ edits
    QCheckBox *m_toolsCheck = nullptr;
    QCheckBox *m_commandsCheck = nullptr;
    QCheckBox *m_confirmSwitchCheck = nullptr; // whether to confirm before switching backend/model
    bool m_originalConfirmSwitch = true;
    QLabel *m_note = nullptr;
    QLabel *m_httpWarning = nullptr; // persistent plain-HTTP warning
    QLabel *m_pinLabel = nullptr;    // certificate pinning state of the current entry
    QPushButton *m_pinCopyButton = nullptr;
    QPushButton *m_pinResetButton = nullptr;
    QPushButton *m_pinChangeButton = nullptr; // enters the diff/update flow when the certificate changed
    QPushButton *m_addButton = nullptr;
    QPushButton *m_removeButton = nullptr;
    QPushButton *m_testButton = nullptr;
    QPlainTextEdit *m_testOutput = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    OpenAiCompatProvider *m_testProvider = nullptr;
    AiModelProbe *m_probe = nullptr;
    bool m_acceptPending = false;   // probe triggered by "OK"; closes automatically on success
    bool m_tlsRejected = false;     // this probe was aborted due to a certificate pinning mismatch
    bool m_trustRejected = false;   // this probe was aborted because the user declined the trust prompt
    QString m_verifiedFor;          // already verified "url|key", to avoid re-probing

    // Most recent certificate change detected; the "handle certificate change..." flow shows
    // the old/new diff from this
    bool m_hasPendingPinChange = false;
    QString m_pendingPinHost;
    QStringList m_pendingPinExpected;
    QString m_pendingPinActual;
    QSslCertificate m_pendingPinCertificate;
    QString m_pendingPinStoredIssuer;
    QString m_pendingPinStoredSubject;
    QString m_pendingPinStoredValidity;
};

#endif // AIHTTPSETTINGSDIALOG_H
