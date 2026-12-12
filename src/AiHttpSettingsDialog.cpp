// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiHttpSettingsDialog.h"

#include "AiModelProbe.h"
#include "TlsPinChangeDialog.h"
#include "TlsPolicy.h"
#include "TlsTrustDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr int kDialogHMargin = 8;
constexpr int kDialogVMargin = 4;

bool sameProfile(const AiModelProfile &a, const AiModelProfile &b)
{
    return a.name == b.name && a.baseUrl == b.baseUrl && a.apiKey == b.apiKey
        && a.model == b.model && a.models == b.models && a.tlsPinHost == b.tlsPinHost
        && a.tlsPins == b.tlsPins && a.tlsPinIssuer == b.tlsPinIssuer
        && a.tlsPinSubject == b.tlsPinSubject && a.tlsPinValidity == b.tlsPinValidity
        && a.contextTokens == b.contextTokens && a.maxToolRounds == b.maxToolRounds
        && a.maxPromptTokens == b.maxPromptTokens
        && qFuzzyCompare(a.priceInPerMTok + 1.0, b.priceInPerMTok + 1.0)
        && qFuzzyCompare(a.priceOutPerMTok + 1.0, b.priceOutPerMTok + 1.0)
        && a.modelCaps == b.modelCaps;
}

} // namespace

AiHttpSettingsDialog::AiHttpSettingsDialog(const QVector<AiModelProfile> &profiles,
                                           int currentIndex,
                                           const OpenAiCompatProvider::Config &baseConfig,
                                           QWidget *parent)
    : QDialog(parent)
    , m_profiles(profiles)
{
    if (m_profiles.isEmpty()) {
        AiModelProfile profile;
        profile.name = QStringLiteral("OpenAI");
        profile.baseUrl = QStringLiteral("https://api.openai.com/v1");
        profile.model = QStringLiteral("gpt-4o-mini");
        m_profiles.append(profile);
    }
    if (currentIndex < 0 || currentIndex >= m_profiles.size())
        currentIndex = 0;

    setWindowTitle(tr("AI Model Settings"));

    // One size smaller than the system default: there are many settings, and the three columns then fit
    // a normal resolution without scrollbars (the dialog and its child widgets inherit this font)
    QFont compactFont = font();
    if (compactFont.pointSizeF() > 0)
        compactFont.setPointSizeF(qMax(7.0, compactFont.pointSizeF() - 1.0));
    else if (compactFont.pixelSize() > 0)
        compactFont.setPixelSize(qMax(9, compactFont.pixelSize() - 2));
    setFont(compactFont);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(kDialogHMargin, kDialogVMargin, kDialogHMargin, kDialogVMargin);
    layout->setSpacing(4);

    // Content is laid out directly in the dialog with no scroll area: the window opens at the real
    // content size and the minimum size is locked to it, so shrinking cannot cause scrollbars or clipping
    auto *content = new QWidget(this);
    m_content = content;
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(4);

    // Three columns: model list / connection info / model parameters and global options, to keep the
    // dialog short
    auto *columns = new QHBoxLayout();
    auto *listColumn = new QVBoxLayout();
    m_list = new QListWidget(this);
    m_list->setFixedWidth(150);
    listColumn->addWidget(m_list, 1);
    auto *listButtons = new QHBoxLayout();
    m_addButton = new QPushButton(tr("Add"), this);
    m_removeButton = new QPushButton(tr("Delete"), this);
    listButtons->addWidget(m_addButton);
    listButtons->addWidget(m_removeButton);
    listButtons->addStretch(1);
    listColumn->addLayout(listButtons);
    // Placed below the list rather than in the right column: no extra dialog height and the text fits
    m_confirmSwitchCheck = new QCheckBox(tr("Confirm before switching"), this);
    m_confirmSwitchCheck->setToolTip(
        tr("When the current session has already sent requests, ask before switching the AI"
           " backend or model; uncheck to stop asking."));
    m_originalConfirmSwitch =
        QSettings().value(QStringLiteral("ai/confirmSourceSwitch"), true).toBool();
    m_confirmSwitchCheck->setChecked(m_originalConfirmSwitch);
    listColumn->addWidget(m_confirmSwitchCheck);
    columns->addLayout(listColumn);

    auto *connectionColumn = new QVBoxLayout();
    auto *form = new QFormLayout();
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);
    // Cap field widths so long URLs/fingerprints do not stretch the column
    constexpr int kShortFieldWidth = 280;
    constexpr int kUrlFieldWidth = 360;
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setPlaceholderText(tr("Shown in the model drop-down of the AI panel"));
    m_nameEdit->setMaximumWidth(kShortFieldWidth);
    m_presetBox = new QComboBox(this);
    m_presetBox->setMaximumWidth(kShortFieldWidth);
    m_urlEdit = new QLineEdit(this);
    m_urlEdit->setPlaceholderText(QStringLiteral("https://api.lkeap.cloud.tencent.com/v1"));
    m_urlEdit->setMaximumWidth(kUrlFieldWidth);
    m_urlEdit->setToolTip(tr("You can enter a base URL (for example https://…/v1) and /chat/completions is"
                             " appended automatically, or a full /chat/completions URL."));
    m_keyEdit = new QLineEdit(this);
    m_keyEdit->setEchoMode(QLineEdit::Password);
    m_keyEdit->setMaximumWidth(kUrlFieldWidth);
    m_modelEdit = new QLineEdit(this);
    m_modelEdit->setPlaceholderText(QStringLiteral("deepseek-v3"));
    m_modelEdit->setMaximumWidth(kUrlFieldWidth);
    m_availableBox = new QComboBox(this);
    m_availableBox->setMaximumWidth(kUrlFieldWidth);
    m_availableBox->setEnabled(false);

    form->addRow(tr("Name"), m_nameEdit);
    form->addRow(tr("Preset"), m_presetBox);
    form->addRow(tr("Request URL"), m_urlEdit);
    m_httpWarning = new QLabel(this);
    m_httpWarning->setWordWrap(true);
    m_httpWarning->setStyleSheet(QStringLiteral("color: #c0392b;"));
    m_httpWarning->setVisible(false);
    form->addRow(m_httpWarning);

    // Certificate pin status: recorded automatically on first connection, reset here when the
    // certificate changes or an intercepting gateway swaps it.
    // The pin text can be long (full SHA-256 + issuer): ignore its single-line width hint and let the
    // full row width decide the wrapping, so long text does not widen the window.
    m_pinLabel = new QLabel(this);
    m_pinLabel->setWordWrap(true);
    QSizePolicy pinPolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pinPolicy.setHeightForWidth(true);
    m_pinLabel->setSizePolicy(pinPolicy);
    m_pinLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // Pin details are half a point smaller than the body text, so long issuer names wrap one line less
    QFont pinFont = compactFont;
    if (pinFont.pointSizeF() > 0)
        pinFont.setPointSizeF(qMax(7.0, pinFont.pointSizeF() - 0.5));
    m_pinLabel->setFont(pinFont);
    m_pinResetButton = new QPushButton(tr("Reset"), this);
    m_pinResetButton->setToolTip(tr("Clear the saved public key fingerprint; the next connection asks for"
                                    " confirmation again"));
    m_pinCopyButton = new QPushButton(tr("Copy fingerprint"), this);
    m_pinCopyButton->setToolTip(tr("Copy the full public key fingerprint so it can be compared with the value from"
                                   " your administrator"));
    m_pinChangeButton = new QPushButton(tr("Handle certificate change…"), this);
    m_pinChangeButton->setToolTip(tr("Show the differences between this certificate and the saved one, and decide by"
                                     " risk level whether to update the fingerprint"));
    m_pinChangeButton->setEnabled(false);
    auto *pinButtons = new QHBoxLayout();
    pinButtons->addWidget(m_pinChangeButton);
    pinButtons->addWidget(m_pinCopyButton);
    pinButtons->addWidget(m_pinResetButton);
    pinButtons->addStretch(1);
    auto *pinBox = new QWidget(this);
    auto *pinLayout = new QVBoxLayout(pinBox);
    pinLayout->setContentsMargins(0, 0, 0, 0);
    pinLayout->addWidget(m_pinLabel);
    pinLayout->addLayout(pinButtons);
    connect(m_pinCopyButton, &QPushButton::clicked, this, [this]() {
        if (m_current < 0 || m_current >= m_profiles.size())
            return;
        QApplication::clipboard()->setText(m_profiles.at(m_current).tlsPins.value(0));
        m_pinCopyButton->setText(tr("Copied"));
    });
    connect(m_pinChangeButton, &QPushButton::clicked, this,
            &AiHttpSettingsDialog::handlePinChange);
    connect(m_pinResetButton, &QPushButton::clicked, this, &AiHttpSettingsDialog::resetPin);

    form->addRow(tr("API key"), m_keyEdit);
    form->addRow(tr("Model"), m_modelEdit);
    form->addRow(tr("Available models"), m_availableBox);
    connectionColumn->addLayout(form);
    connectionColumn->addStretch(1);
    columns->addLayout(connectionColumn, 1);

    auto *detailColumn = new QVBoxLayout();
    auto *paramForm = new QFormLayout();
    paramForm->setHorizontalSpacing(8);
    paramForm->setVerticalSpacing(4);
    m_contextSpin = new QSpinBox(this);
    m_contextSpin->setRange(4096, 2000000);
    m_contextSpin->setSingleStep(8192);
    m_contextSpin->setSuffix(tr(" tokens"));
    m_contextSpin->setToolTip(tr("Context window of the current model. Before each request it is used to estimate"
                                 " the total size of system + history + tool results; when over budget, old tool"
                                 " results are stubbed first, then the oldest round is dropped."));
    m_contextLabel = new QLabel(tr("Context window"), this);
    paramForm->addRow(m_contextLabel, m_contextSpin);
    m_roundsSpin = new QSpinBox(this);
    m_roundsSpin->setRange(8, 512);
    m_roundsSpin->setSingleStep(8);
    m_roundsSpin->setSuffix(tr(" rounds"));
    m_roundsSpin->setToolTip(tr("Hard limit on model round trips per answer. At about 5/8 the model is first"
                                " asked to converge and conclude; at the hard limit tools are disabled and the"
                                " answer is force-closed instead of failing outright."));
    paramForm->addRow(tr("Tool round limit"), m_roundsSpin);
    m_maxPromptSpin = new QSpinBox(this);
    m_maxPromptSpin->setRange(0, 2000000);
    m_maxPromptSpin->setSingleStep(50000);
    m_maxPromptSpin->setSuffix(tr(" tokens"));
    m_maxPromptSpin->setSpecialValueText(tr("Unlimited"));
    m_maxPromptSpin->setToolTip(tr("Upper limit on cumulative input tokens per answer. When reached, a dialog asks"
                                   " whether to extend the budget; 0 means unlimited. With roughly 65k tokens per"
                                   " round, 400k covers about 6 rounds."));
    paramForm->addRow(tr("Input token budget"), m_maxPromptSpin);
    m_priceInSpin = new QDoubleSpinBox(this);
    m_priceInSpin->setRange(0, 100000);
    m_priceInSpin->setDecimals(4);
    m_priceInSpin->setSingleStep(0.1);
    m_priceInSpin->setSuffix(tr(" CNY per million tokens"));
    m_priceInSpin->setToolTip(tr("Price per input (prompt) token. Leave 0 to skip cost estimation, in which case"
                                 " the usage hint only shows token counts."));
    paramForm->addRow(tr("Input price"), m_priceInSpin);
    m_priceOutSpin = new QDoubleSpinBox(this);
    m_priceOutSpin->setRange(0, 100000);
    m_priceOutSpin->setDecimals(4);
    m_priceOutSpin->setSingleStep(0.1);
    m_priceOutSpin->setSuffix(tr(" CNY per million tokens"));
    m_priceOutSpin->setToolTip(tr("Price per output (completion) token. Leave 0 to skip cost estimation."));
    paramForm->addRow(tr("Output price"), m_priceOutSpin);
    detailColumn->addLayout(paramForm);

    // Behavior options shared by all models
    auto *globalForm = new QFormLayout();
    globalForm->setHorizontalSpacing(8);
    globalForm->setVerticalSpacing(4);
    m_timeoutSpin = new QSpinBox(this);
    m_timeoutSpin->setRange(1, 3600);
    m_timeoutSpin->setSuffix(tr(" s"));
    m_retriesSpin = new QSpinBox(this);
    m_retriesSpin->setRange(0, 10);
    m_retriesSpin->setToolTip(tr("Automatic retries on network failures, HTTP 429 or 5xx (0 = no retry)"));
    m_systemEdit = new QPlainTextEdit(this);
    m_systemEdit->setPlaceholderText(tr("Optional: role description attached to every conversation"));
    m_systemEdit->setFixedHeight(46);
    m_timeoutSpin->setToolTip(tr("Absolute cap for a single request; it is stopped unconditionally when reached"));
    globalForm->addRow(tr("Timeout"), m_timeoutSpin);
    globalForm->addRow(tr("Max retries"), m_retriesSpin);
    globalForm->addRow(tr("System prompt"), m_systemEdit);
    detailColumn->addLayout(globalForm);
    detailColumn->addSpacing(6);

    m_streamCheck = new QCheckBox(tr("Stream output (show as it is generated)"), this);
    m_editsCheck = new QCheckBox(tr("Allow AI to edit files (must provide an edit code block in the reply)"), this);
    m_patchVerifyCheck =
        new QCheckBox(tr("Automatic syntax check after edits (C/C++; diagnostics fed back in the same"
                         " round on failure)"), this);
    m_patchVerifyCheck->setToolTip(
        tr("After apply_patch / create_file stages a C/C++ file, run a compiler syntax"
           " check immediately; on failure, return file:line and diagnostics directly to"
           " the model instead of running a full build."));
    connect(m_editsCheck, &QCheckBox::toggled, m_patchVerifyCheck, &QWidget::setEnabled);
    // Tool calls require Function Calling support; once enabled, AgentLoop drives multi-round tool round trips
    m_toolsCheck = new QCheckBox(tr("Allow the AI to use project tools (files and code index)"), this);
    m_toolsCheck->setToolTip(tr("The model can look up symbols, definitions, references, and call relationships,"
                                " and can read files or list directories. Tools run locally and their results"
                                " are sent back to the model, so an answer may involve several round trips. The"
                                " model must support Function Calling."));
    // Command execution depends on tool calls; even when checked, the model can only run whitelisted
    // programs and every run asks the user first
    m_commandsCheck = new QCheckBox(tr("Allow the AI to run local commands (allow list, confirm in a dialog first)"), this);
    m_commandsCheck->setToolTip(tr("The model may request commands from the allow list such as adb, gradle or git."
                                   " Commands do not go through a shell, and before each run the full command and"
                                   " working directory are shown so you decide whether to run it. The project tools"
                                   " above must also be enabled."));
    connect(m_toolsCheck, &QCheckBox::toggled, m_commandsCheck, &QWidget::setEnabled);

    // Behavior switches go below the three columns so long labels cannot widen the right column
    auto *optionGrid = new QGridLayout();
    optionGrid->setColumnStretch(0, 1);
    optionGrid->setColumnStretch(1, 1);
    optionGrid->addWidget(m_streamCheck, 0, 0);
    optionGrid->addWidget(m_editsCheck, 0, 1);
    optionGrid->addWidget(m_patchVerifyCheck, 1, 0);
    optionGrid->addWidget(m_toolsCheck, 2, 0);
    optionGrid->addWidget(m_commandsCheck, 2, 1);
    detailColumn->addStretch(1);
    columns->addLayout(detailColumn, 1);

    contentLayout->addLayout(columns);

    // The pin info spans the full row: a long fingerprint would wrap into a dozen lines in a narrow
    // column and make the window too tall
    auto *pinSection = new QHBoxLayout();
    pinSection->setSpacing(8);
    auto *pinTitle = new QLabel(tr("TLS public key fingerprint"), this);
    pinTitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    pinSection->addWidget(pinTitle, 0, Qt::AlignTop);
    pinSection->addWidget(pinBox, 1);
    contentLayout->addLayout(pinSection);

    contentLayout->addLayout(optionGrid);

    m_note = new QLabel(tr("Note: each model stores its own endpoint, key and model name, and you can"
                           " switch between them from the \"Model\" drop-down in the AI assistant panel. Keys"
                           " are stored in plain text in the local configuration file, so do not enter them"
                           " on a shared machine. On the first connection a dialog shows the certificate"
                           " issuer and the full public key fingerprint; the request is sent and the"
                           " fingerprint recorded only after you confirm. The fingerprint is used to detect"
                           " later changes, so ordinary users do not need to judge whether the string"
                           " itself is \"safe\". When the fingerprint changes the request is aborted; you can"
                           " review the old and new values on this page and update it only after accepting"
                           " the risk. Tencent Cloud keys starting with sk-tp- belong to Token Plan: the"
                           " endpoint must end with /plan/v3, and only models in the plan (such as hy3) are"
                           " accessible."),
                        this);
    m_note->setWordWrap(true);
    contentLayout->addWidget(m_note);

    auto *testRow = new QHBoxLayout();
    m_testButton = new QPushButton(tr("Test"), this);
    testRow->addWidget(m_testButton);
    testRow->addStretch(1);
    contentLayout->addLayout(testRow);

    m_testOutput = new QPlainTextEdit(this);
    m_testOutput->setReadOnly(true);
    m_testOutput->setPlaceholderText(tr("Clicking \"Test\" sends a ping request with the current model and shows the raw"
                                        " output here"));
    m_testOutput->setFixedHeight(56);
    contentLayout->addWidget(m_testOutput);
    contentLayout->addStretch(1);

    layout->addWidget(content, 1);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    m_buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    layout->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &AiHttpSettingsDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_testButton, &QPushButton::clicked, this, &AiHttpSettingsDialog::runTest);
    connect(m_addButton, &QPushButton::clicked, this, &AiHttpSettingsDialog::addProfile);
    connect(m_removeButton, &QPushButton::clicked, this, &AiHttpSettingsDialog::removeProfile);
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_loading || row < 0 || row == m_current)
            return;
        commitCurrent();
        m_current = row;
        loadCurrentIntoForm();
    });
    connect(m_availableBox, QOverload<int>::of(&QComboBox::activated), this, [this](int row) {
        if (row < 0)
            return;
        m_modelEdit->setText(m_availableBox->itemText(row));
        syncModelCapsWithEdit();
    });
    // After the model name is edited manually, Enter or leaving the field switches window/price to that model's values
    connect(m_modelEdit, &QLineEdit::returnPressed, this,
            &AiHttpSettingsDialog::syncModelCapsWithEdit);
    connect(m_modelEdit, &QLineEdit::editingFinished, this,
            &AiHttpSettingsDialog::syncModelCapsWithEdit);
    // Changing the URL or key invalidates earlier probe results and refreshes the plain-HTTP hint
    connect(m_urlEdit, &QLineEdit::textChanged, this, [this]() {
        m_verifiedFor.clear();
        // After a URL change the recorded certificate change no longer matches this configuration
        if (!m_loading)
            clearPendingPinChange();
        updateInsecureHttpHint();
    });
    connect(m_keyEdit, &QLineEdit::textChanged, this, [this]() { m_verifiedFor.clear(); });

    fillPresets();
    connect(m_presetBox, QOverload<int>::of(&QComboBox::activated), this,
            &AiHttpSettingsDialog::applyPreset);

    m_timeoutSpin->setValue(baseConfig.timeoutSec > 0 ? baseConfig.timeoutSec : 120);
    m_retriesSpin->setValue(baseConfig.maxRetries >= 0 ? baseConfig.maxRetries : 2);
    m_systemEdit->setPlainText(baseConfig.systemPrompt);
    m_streamCheck->setChecked(baseConfig.stream);
    m_editsCheck->setChecked(baseConfig.allowEdits);
    m_patchVerifyCheck->setChecked(baseConfig.patchVerify);
    m_patchVerifyCheck->setEnabled(baseConfig.allowEdits);
    m_toolsCheck->setChecked(baseConfig.enableTools);
    m_commandsCheck->setChecked(baseConfig.allowCommands);
    m_commandsCheck->setEnabled(m_toolsCheck->isChecked());

    m_current = currentIndex;
    refreshList(m_current);
    loadCurrentIntoForm();

    // Take the actual widget values as the baseline (spin ranges may have adjusted fields such as the
    // timeout) so OK can later tell whether the user really changed anything
    m_originalProfiles = m_profiles;
    m_originalCurrent = m_current;
    m_originalConfig = baseConfig;
    m_originalConfig.timeoutSec = m_timeoutSpin->value();
    m_originalConfig.maxRetries = m_retriesSpin->value();
    m_originalConfig.systemPrompt = m_systemEdit->toPlainText().trimmed();
    m_originalConfig.stream = m_streamCheck->isChecked();
    m_originalConfig.allowEdits = m_editsCheck->isChecked();
    m_originalConfig.patchVerify = m_patchVerifyCheck->isChecked();
    m_originalConfig.enableTools = m_toolsCheck->isChecked();
    m_originalConfig.allowCommands = m_commandsCheck->isChecked();

    scheduleFitToContent();
}

void AiHttpSettingsDialog::fitToContent()
{
    if (!m_content || !m_buttons || !layout())
        return;
    QLayout *contentLayout = m_content->layout();
    if (!contentLayout)
        return;

    contentLayout->activate();
    const int minContentWidth = qMax(m_content->minimumSizeHint().width(),
                                     contentLayout->minimumSize().width());
    // The comfortable width depends only on the content and does not grow when the user widens the
    // window, so it can always be shrunk back
    const int baseContentWidth = qBound(minContentWidth,
                                        contentLayout->sizeHint().width(), 920);
    const int baseWidth = baseContentWidth + 2 * kDialogHMargin;

    // The current width (the user may have widened it) only affects the height actually needed
    int contentWidth = qMin(qMax(width() - 2 * kDialogHMargin, minContentWidth), 920);
    if (contentWidth < minContentWidth)
        contentWidth = minContentWidth;

    const auto requiredHeight = [&](int w) {
        int h = contentLayout->heightForWidth(w);
        if (h <= 0)
            h = contentLayout->sizeHint().height();
        // Wrapped height is sometimes underestimated (e.g. with a long pin); fall back to the minimum
        // height so nothing is clipped
        return qMax(h, m_content->minimumSizeHint().height());
    };
    const int chrome = layout()->spacing() + m_buttons->sizeHint().height()
                     + 2 * kDialogVMargin;
    const int baseHeight = requiredHeight(baseContentWidth) + chrome;
    const int wantWidth = qMax(baseWidth, contentWidth + 2 * kDialogHMargin);
    const int wantHeight = qMax(baseHeight, requiredHeight(contentWidth) + chrome);

    // The minimum size is the content-derived baseline: the user may enlarge the window but not shrink
    // it back to a clipping size; when a selected entry's pin text gets longer the window grows with it,
    // so content is never cut off
    setMinimumSize(baseWidth, baseHeight);
    if (width() < wantWidth || height() < wantHeight)
        resize(qMax(width(), wantWidth), qMax(height(), wantHeight));
}

void AiHttpSettingsDialog::scheduleFitToContent()
{
    fitToContent();
    QTimer::singleShot(0, this, [this]() { fitToContent(); });
}

void AiHttpSettingsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Widgets only have real widths once the window is shown, so wrapped heights are exact then; queue
    // another pass to correct after the first layout, so a configuration with a long pin is not clipped on open
    scheduleFitToContent();
}

void AiHttpSettingsDialog::fillPresets()
{
    m_presetBox->addItem(tr("Choose a preset…"));
    m_presetBox->addItem(tr("Tencent Cloud TokenHub"));
    m_presetBox->addItem(tr("Tencent Cloud Token Plan (Hunyuan)"));
    m_presetBox->addItem(tr("Tencent Cloud LKEAP"));
    m_presetBox->addItem(tr("DeepSeek (official)"));
    m_presetBox->addItem(tr("OpenAI (official)"));
    m_presetBox->addItem(tr("Local Ollama"));
}

void AiHttpSettingsDialog::applyPreset(int index)
{
    QString name;
    QString baseUrl;
    QString model;
    switch (index) {
    case 1: // Tencent Cloud TokenHub
        name = QStringLiteral("腾讯云 TokenHub");
        baseUrl = QStringLiteral("https://tokenhub.tencentmaas.com/v1");
        model = QStringLiteral("deepseek-v3");
        break;
    case 2: // Tencent Cloud Token Plan (keys look like sk-tp-..., must use /plan/v3)
        name = QStringLiteral("腾讯云 Token Plan");
        baseUrl = QStringLiteral("https://tokenhub.tencentmaas.com/plan/v3");
        model = QStringLiteral("hy3");
        break;
    case 3: // Tencent Cloud Knowledge Engine LKEAP
        name = QStringLiteral("腾讯云 LKEAP");
        baseUrl = QStringLiteral("https://api.lkeap.cloud.tencent.com/v1");
        model = QStringLiteral("deepseek-v3-0324");
        break;
    case 4: // DeepSeek official
        name = QStringLiteral("DeepSeek");
        baseUrl = QStringLiteral("https://api.deepseek.com/v1");
        model = QStringLiteral("deepseek-chat");
        break;
    case 5: // OpenAI official
        name = QStringLiteral("OpenAI");
        baseUrl = QStringLiteral("https://api.openai.com/v1");
        model = QStringLiteral("gpt-4o-mini");
        break;
    case 6: // Local Ollama
        name = QStringLiteral("Ollama");
        baseUrl = QStringLiteral("http://localhost:11434/v1");
        model = QStringLiteral("qwen2.5-coder:7b");
        break;
    default:
        return;
    }

    m_nameEdit->setText(name);
    m_urlEdit->setText(baseUrl);
    m_modelEdit->setText(model);
    syncModelCapsWithEdit();

    // Restore the placeholder entry so another preset can be chosen again
    const QSignalBlocker blocker(m_presetBox);
    m_presetBox->setCurrentIndex(0);
}

void AiHttpSettingsDialog::addProfile()
{
    commitCurrent();

    AiModelProfile profile;
    profile.name = tr("New model");
    m_profiles.append(profile);
    m_current = m_profiles.size() - 1;
    refreshList(m_current);
    loadCurrentIntoForm();
    m_nameEdit->setFocus();
    m_nameEdit->selectAll();
}

void AiHttpSettingsDialog::removeProfile()
{
    if (m_profiles.size() <= 1) {
        QMessageBox::information(this, tr("Cannot delete"), tr("Keep at least one model."));
        return;
    }

    m_profiles.removeAt(m_current);
    m_current = qMin(m_current, m_profiles.size() - 1);
    refreshList(m_current);
    loadCurrentIntoForm();
}

void AiHttpSettingsDialog::refreshList(int selectRow)
{
    const QSignalBlocker blocker(m_list);
    m_list->clear();
    for (const AiModelProfile &profile : m_profiles)
        m_list->addItem(profile.displayName().isEmpty() ? tr("Unnamed model") : profile.displayName());
    if (selectRow >= 0 && selectRow < m_list->count())
        m_list->setCurrentRow(selectRow);
}

void AiHttpSettingsDialog::loadCurrentIntoForm()
{
    if (m_current < 0 || m_current >= m_profiles.size())
        return;

    m_loading = true;
    const AiModelProfile &profile = m_profiles.at(m_current);
    m_nameEdit->setText(profile.name);
    m_urlEdit->setText(profile.baseUrl);
    m_keyEdit->setText(profile.apiKey);
    m_modelEdit->setText(profile.model);
    m_capsModel = profile.model.trimmed();
    loadModelCapsIntoForm(profile, m_capsModel);
    m_roundsSpin->setValue(profile.maxToolRounds > 0 ? profile.maxToolRounds : 128);
    m_maxPromptSpin->setValue(profile.maxPromptTokens);
    m_loading = false;

    updateAvailableModels(profile.models);
    clearPendingPinChange();
    updatePinLabel();
    m_verifiedFor.clear();

    // The display name in the list may follow a name change, so sync it once here
    if (m_current < m_list->count()) {
        const QSignalBlocker blocker(m_list);
        m_list->item(m_current)->setText(profile.displayName().isEmpty()
                                             ? tr("Unnamed model")
                                             : profile.displayName());
    }
}

bool AiHttpSettingsDialog::commitCurrent()
{
    if (m_current < 0 || m_current >= m_profiles.size())
        return false;

    AiModelProfile &profile = m_profiles[m_current];
    const QString previousModel = m_capsModel;
    profile.name = m_nameEdit->text().trimmed();
    profile.baseUrl = m_urlEdit->text().trimmed();
    profile.apiKey = m_keyEdit->text().trimmed();
    profile.model = m_modelEdit->text().trimmed();
    // The window/price in the form belong to m_capsModel; do not write them to a newly typed model name
    if (!previousModel.isEmpty())
        storeFormCaps(profile, previousModel);
    if (profile.model != previousModel) {
        if (previousModel.isEmpty())
            storeFormCaps(profile, profile.model);
        m_capsModel = profile.model;
    }
    profile.maxToolRounds = m_roundsSpin->value();
    profile.maxPromptTokens = m_maxPromptSpin->value();

    // A pin is only valid for the host it was pinned on; a URL change drops it and it is learned again
    // on the next connection. Compare tlsPinHost rather than the old baseUrl so that "test the new
    // address, then press OK" does not wrongly clear the pin just learned.
    if (!profile.tlsPins.isEmpty()
        && profile.tlsPinHost.compare(QUrl(profile.baseUrl).host(), Qt::CaseInsensitive) != 0) {
        profile.tlsPinHost.clear();
        profile.tlsPins.clear();
        profile.tlsPinIssuer.clear();
        profile.tlsPinSubject.clear();
        profile.tlsPinValidity.clear();
        updatePinLabel();
    }

    // The name may just have changed, so sync the display text in the left list
    if (m_current < m_list->count()) {
        const QSignalBlocker blocker(m_list);
        m_list->item(m_current)->setText(profile.displayName().isEmpty()
                                             ? tr("Unnamed model")
                                             : profile.displayName());
    }
    return true;
}

void AiHttpSettingsDialog::loadModelCapsIntoForm(const AiModelProfile &profile,
                                                 const QString &modelId)
{
    m_contextSpin->setValue(qMax(4096, profile.contextTokensFor(modelId)));
    m_priceInSpin->setValue(profile.priceInPerMTokFor(modelId));
    m_priceOutSpin->setValue(profile.priceOutPerMTokFor(modelId));
    if (!m_contextLabel)
        return;
    const QString id = modelId.trimmed();
    m_contextLabel->setText(id.isEmpty() ? tr("Context window")
                                         : tr("Context window (%1)").arg(id));
}

void AiHttpSettingsDialog::storeFormCaps(AiModelProfile &profile, const QString &modelId)
{
    const QString id = modelId.trimmed();
    if (id.isEmpty())
        return;

    AiModelCaps caps;
    caps.contextTokens = m_contextSpin->value();
    caps.priceInPerMTok = m_priceInSpin->value();
    caps.priceOutPerMTok = m_priceOutSpin->value();
    // Keep a tokenizer explicitly configured for this model; the form does not edit it
    caps.tokenizer = profile.capsFor(id).tokenizer;

    // Identical to the profile defaults means no entry is stored, so merely viewing one does not create config
    const bool usesDefaults =
        caps.contextTokens == profile.contextTokens
        && qFuzzyCompare(caps.priceInPerMTok + 1.0, profile.priceInPerMTok + 1.0)
        && qFuzzyCompare(caps.priceOutPerMTok + 1.0, profile.priceOutPerMTok + 1.0)
        && caps.tokenizer.trimmed().isEmpty();
    if (usesDefaults)
        profile.modelCaps.remove(id);
    else
        profile.modelCaps.insert(id, caps);
}

// The user changed the id in the "model" field: save the form under the old id first, then load the new one's caps
void AiHttpSettingsDialog::syncModelCapsWithEdit()
{
    if (m_loading || m_current < 0 || m_current >= m_profiles.size())
        return;
    const QString id = m_modelEdit->text().trimmed();
    if (id == m_capsModel)
        return;
    AiModelProfile &profile = m_profiles[m_current];
    if (!m_capsModel.isEmpty())
        storeFormCaps(profile, m_capsModel);
    m_capsModel = id;
    loadModelCapsIntoForm(profile, id);
}

void AiHttpSettingsDialog::accept()
{
    commitCurrent();
    const bool confirmSwitchChanged =
        m_confirmSwitchCheck && m_confirmSwitchCheck->isChecked() != m_originalConfirmSwitch;
    if (confirmSwitchChanged) {
        QSettings().setValue(QStringLiteral("ai/confirmSourceSwitch"),
                             m_confirmSwitchCheck->isChecked());
    }
    // Nothing changed: treat it as cancel, neither saving nor probing (so merely opening and confirming
    // sends no network request); if only the "切换前确认" option changed, save and close without probing
    if (!isModified()) {
        if (confirmSwitchChanged)
            QDialog::accept();
        else
            reject();
        return;
    }
    if (!m_profiles.at(m_current).isValid()) {
        QMessageBox::warning(this, tr("Incomplete model configuration"), tr("Fill in at least the endpoint and the model name."));
        return;
    }
    if (!confirmInsecureHttp())
        return;

    // This address and key were already probed, so just close
    if (currentCredentialsVerified()) {
        QDialog::accept();
        return;
    }

    runProbe(true);
}

void AiHttpSettingsDialog::updateInsecureHttpHint()
{
    if (!m_httpWarning)
        return;
    const QString text = m_urlEdit->text().trimmed();
    // Do not flash red while the user is still typing a host name: validate only once a scheme appears
    const QString error =
        text.contains(QLatin1String("://")) ? TlsPolicy::endpointError(QUrl(text)) : QString();
    m_httpWarning->setVisible(!error.isEmpty());
    m_httpWarning->setText(error);
    scheduleFitToContent();
}

bool AiHttpSettingsDialog::confirmInsecureHttp()
{
    const QString text = m_urlEdit->text().trimmed();
    const QString error = TlsPolicy::endpointError(QUrl(text));
    if (error.isEmpty())
        return true;

    QMessageBox::warning(this, tr("Insecure endpoint"), error);
    return false;
}

void AiHttpSettingsDialog::updatePinLabel()
{
    if (!m_pinLabel)
        return;
    const bool hasProfile = m_current >= 0 && m_current < m_profiles.size();
    if (m_pinChangeButton)
        m_pinChangeButton->setEnabled(hasProfile && m_hasPendingPinChange);
    if (!hasProfile) {
        m_pinLabel->clear();
        m_pinResetButton->setEnabled(false);
        if (m_pinCopyButton)
            m_pinCopyButton->setEnabled(false);
        scheduleFitToContent();
        return;
    }

    if (m_pinCopyButton)
        m_pinCopyButton->setText(tr("Copy fingerprint"));

    const AiModelProfile &profile = m_profiles.at(m_current);
    if (profile.tlsPins.isEmpty()) {
        m_pinLabel->setText(tr("Not pinned: on the first connection a dialog shows the certificate issuer and"
                               " the full fingerprint; the request is recorded and sent only after you confirm."));
        m_pinResetButton->setEnabled(false);
        if (m_pinCopyButton)
            m_pinCopyButton->setEnabled(false);
        scheduleFitToContent();
        return;
    }

    QString text = tr("Pinned %1\n%2 (SHA-256, full fingerprint)")
                       .arg(profile.tlsPinHost, profile.tlsPins.value(0));
    if (profile.tlsPins.size() > 1)
        text += tr("\nPlus %1 backup fingerprints (the connection still works when the server renews"
                   " its certificate or a CDN node switches)")
                    .arg(profile.tlsPins.size() - 1);
    if (!profile.tlsPinIssuer.isEmpty())
        text += tr("\nIssuer: %1").arg(profile.tlsPinIssuer);
    if (!profile.tlsPinValidity.isEmpty())
        text += tr("\nValid: %1").arg(profile.tlsPinValidity);
    if (m_hasPendingPinChange)
        text += tr("\nA certificate change was detected on this connection; click \"Handle"
                   " certificate change…\" to review the differences.");
    m_pinLabel->setText(text);
    m_pinResetButton->setEnabled(true);
    if (m_pinCopyButton)
        m_pinCopyButton->setEnabled(true);
    scheduleFitToContent();
}

void AiHttpSettingsDialog::rememberPin(const QString &host, const QString &pinSha256,
                                       const QSslCertificate &certificate)
{
    if (m_current < 0 || m_current >= m_profiles.size())
        return;
    // Accept only the host of the currently entered URL, so a redirect during a probe cannot be applied to another entry
    if (QUrl(m_urlEdit->text().trimmed()).host().compare(host, Qt::CaseInsensitive) != 0)
        return;
    applyPinToCurrent(host, pinSha256, certificate);
}

void AiHttpSettingsDialog::applyPinToCurrent(const QString &host, const QString &pinSha256,
                                             const QSslCertificate &certificate)
{
    if (m_current < 0 || m_current >= m_profiles.size())
        return;
    AiModelProfile &profile = m_profiles[m_current];
    profile.tlsPinHost = host;
    profile.tlsPins = TlsPolicy::appendPin(profile.tlsPins, pinSha256);
    profile.tlsPinIssuer = TlsPolicy::certificateIssuer(certificate);
    profile.tlsPinSubject = TlsPolicy::certificateSubject(certificate);
    profile.tlsPinValidity = TlsPolicy::certificateValidity(certificate);
    updatePinLabel();
}

void AiHttpSettingsDialog::rememberPendingPinChange(const QString &host,
                                                    const QStringList &expectedPins,
                                                    const QString &actualPin,
                                                    const QSslCertificate &certificate)
{
    m_hasPendingPinChange = true;
    m_pendingPinHost = host;
    m_pendingPinExpected = expectedPins;
    m_pendingPinActual = actualPin;
    m_pendingPinCertificate = certificate;
    m_pendingPinStoredIssuer.clear();
    m_pendingPinStoredSubject.clear();
    m_pendingPinStoredValidity.clear();
    if (m_current >= 0 && m_current < m_profiles.size()) {
        const AiModelProfile &profile = m_profiles.at(m_current);
        m_pendingPinStoredIssuer = profile.tlsPinIssuer;
        m_pendingPinStoredSubject = profile.tlsPinSubject;
        m_pendingPinStoredValidity = profile.tlsPinValidity;
    }
    updatePinLabel();
    if (m_testOutput) {
        m_testOutput->appendPlainText(
            tr("A certificate fingerprint change was detected: click \"Handle certificate"
               " change…\" above to compare the old and new values."));
    }
}

void AiHttpSettingsDialog::clearPendingPinChange()
{
    const bool hadPending = m_hasPendingPinChange;
    m_hasPendingPinChange = false;
    m_pendingPinHost.clear();
    m_pendingPinExpected.clear();
    m_pendingPinActual.clear();
    m_pendingPinCertificate = QSslCertificate();
    m_pendingPinStoredIssuer.clear();
    m_pendingPinStoredSubject.clear();
    m_pendingPinStoredValidity.clear();
    if (hadPending)
        updatePinLabel();
    else if (m_pinChangeButton)
        m_pinChangeButton->setEnabled(false);
}

void AiHttpSettingsDialog::handlePinChange()
{
    if (!m_hasPendingPinChange || m_current < 0 || m_current >= m_profiles.size())
        return;

    TlsPinChangeDialog dialog(m_pendingPinHost, m_pendingPinExpected,
                              m_pendingPinStoredIssuer, m_pendingPinStoredSubject,
                              m_pendingPinStoredValidity, m_pendingPinCertificate, this);
    const QString host = m_pendingPinHost;
    const QStringList expectedPins = m_pendingPinExpected;
    const QString actualPin = m_pendingPinActual;
    const QSslCertificate certificate = m_pendingPinCertificate;

    if (dialog.exec() != QDialog::Accepted || !dialog.updateRequested()) {
        // On reject, end the pending probe/test so it does not stay suspended
        clearPendingPinChange();
        if (m_probe)
            m_probe->resolveTlsPinUpdate(false);
        if (m_testProvider)
            m_testProvider->resolveTlsPinUpdate(false);
        return;
    }

    applyPinToCurrent(host, actualPin, certificate);
    clearPendingPinChange();
    m_verifiedFor.clear();
    m_tlsRejected = false;
    m_trustRejected = false;
    qCWarning(lcTls) << "event=pin_update phase=settings host=" << host
                     << "old=" << expectedPins << "new=" << actualPin;
    // An aborted probe/test resumes automatically from where it stopped; no need to click "test" again
    if (m_probe)
        m_probe->resolveTlsPinUpdate(true);
    if (m_testProvider)
        m_testProvider->resolveTlsPinUpdate(true);
    if (m_testOutput) {
        m_testOutput->appendPlainText(
            tr("The certificate fingerprint was updated; retrying the aborted connection."));
    }
}

void AiHttpSettingsDialog::resetPin()
{
    if (m_current < 0 || m_current >= m_profiles.size())
        return;

    const QMessageBox::StandardButton answer = QMessageBox::warning(
        this, tr("Reset certificate fingerprint"),
        tr("Resetting forgets the saved fingerprint and the next connection asks for"
           " confirmation again.\n\nUntil then the application cannot detect a replaced"
           " certificate. Reset anyway?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    AiModelProfile &profile = m_profiles[m_current];
    profile.tlsPinHost.clear();
    profile.tlsPins.clear();
    profile.tlsPinIssuer.clear();
    profile.tlsPinSubject.clear();
    profile.tlsPinValidity.clear();
    clearPendingPinChange();
    m_verifiedFor.clear();
    updatePinLabel();
    if (m_testOutput) {
        m_testOutput->appendPlainText(
            tr("Certificate pinning cleared: the next connection asks for confirmation of the"
               " certificate fingerprint again."));
    }
}

bool AiHttpSettingsDialog::currentCredentialsVerified() const
{
    return !m_verifiedFor.isEmpty()
        && m_verifiedFor
               == m_urlEdit->text().trimmed() + QLatin1Char('|') + m_keyEdit->text().trimmed();
}

// Whether anything differs from the state when the dialog opened: any change to an entry, the selected row or a global option counts
bool AiHttpSettingsDialog::isModified() const
{
    if (m_current != m_originalCurrent || m_profiles.size() != m_originalProfiles.size())
        return true;
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (!sameProfile(m_profiles.at(i), m_originalProfiles.at(i)))
            return true;
    }

    return m_timeoutSpin->value() != m_originalConfig.timeoutSec
        || m_retriesSpin->value() != m_originalConfig.maxRetries
        || m_systemEdit->toPlainText().trimmed() != m_originalConfig.systemPrompt
        || m_streamCheck->isChecked() != m_originalConfig.stream
        || m_editsCheck->isChecked() != m_originalConfig.allowEdits
        || m_patchVerifyCheck->isChecked() != m_originalConfig.patchVerify
        || m_toolsCheck->isChecked() != m_originalConfig.enableTools
        || m_commandsCheck->isChecked() != m_originalConfig.allowCommands;
}

void AiHttpSettingsDialog::updateAvailableModels(const QStringList &models)
{
    const QSignalBlocker blocker(m_availableBox);
    m_availableBox->clear();
    if (models.isEmpty()) {
        m_availableBox->addItem(tr("(not probed yet)"));
        m_availableBox->setEnabled(false);
        return;
    }

    m_availableBox->addItems(models);
    m_availableBox->setEnabled(true);
    const int row = m_availableBox->findText(m_modelEdit->text().trimmed());
    if (row >= 0)
        m_availableBox->setCurrentIndex(row);
}

void AiHttpSettingsDialog::runProbe(bool acceptAfterProbe)
{
    if (m_probe && m_probe->isRunning())
        return;

    commitCurrent();
    const QString url = m_urlEdit->text().trimmed();
    const QString key = m_keyEdit->text().trimmed();
    const QString model = m_modelEdit->text().trimmed();
    if (url.isEmpty()) {
        QMessageBox::warning(this, tr("Incomplete model configuration"), tr("Fill in at least the endpoint and the model name."));
        return;
    }
    if (!confirmInsecureHttp())
        return;

    if (!m_probe) {
        m_probe = new AiModelProbe(this);
        connect(m_probe, &AiModelProbe::probed, this,
                &AiHttpSettingsDialog::applyProbeResult);
        connect(m_probe, &AiModelProbe::tlsPinLearned, this,
                &AiHttpSettingsDialog::rememberPin);
        connect(m_probe, &AiModelProbe::tlsPinMismatch, this,
                [this](const QString &host, const QStringList &expectedPins,
                       const QString &actualPin, const QSslCertificate &certificate) {
            m_tlsRejected = true;
            rememberPendingPinChange(host, expectedPins, actualPin, certificate);
        });
        connect(m_probe, &AiModelProbe::tlsTrustRequired, this,
                [this](const QString &host, const QSslCertificate &certificate) {
            TlsTrustDialog dialog(host, certificate, this);
            const bool accepted = dialog.exec() == QDialog::Accepted;
            if (!accepted)
                m_trustRejected = true;
            m_probe->resolveTlsTrust(accepted);
        }, Qt::QueuedConnection);
    }

    m_acceptPending = acceptAfterProbe;
    m_tlsRejected = false;
    m_trustRejected = false;
    // A leftover change record from a previous run no longer matches this probe
    clearPendingPinChange();
    m_testOutput->setPlainText(tr("Probing available models on %1…").arg(url));
    m_buttons->setEnabled(false);
    const AiModelProfile &profile = m_profiles.at(m_current);
    m_probe->probe(url, key, model, profile.tlsPinHost, profile.tlsPins);
}

void AiHttpSettingsDialog::applyProbeResult(bool ok, const QStringList &models, bool listed,
                                            const QString &message)
{
    const bool acceptAfter = m_acceptPending;
    m_acceptPending = false;
    m_buttons->setEnabled(true);

    // When /models carries window metadata, prefill it for the matching models: values the user set
    // explicitly win and are not overwritten by the probe
    if (m_current >= 0 && m_current < m_profiles.size() && m_probe) {
        AiModelProfile &profile = m_profiles[m_current];
        const QHash<QString, int> lengths = m_probe->contextLengths();
        for (auto it = lengths.constBegin(); it != lengths.constEnd(); ++it) {
            if (!models.contains(it.key()))
                continue;
            AiModelCaps caps = profile.modelCaps.value(it.key());
            if (caps.contextTokens <= 0) {
                caps.contextTokens = it.value();
                profile.modelCaps.insert(it.key(), caps);
            }
        }
        if (m_capsModel == m_modelEdit->text().trimmed()
            && profile.modelCaps.contains(m_capsModel))
            loadModelCapsIntoForm(profile, m_capsModel);
    }

    if (!ok) {
        m_verifiedFor.clear();
        // The listing is still useful: show it even when key verification failed, so the user can pick another model and retry
        if (!models.isEmpty()) {
            if (m_current >= 0 && m_current < m_profiles.size())
                m_profiles[m_current].models = models;
            updateAvailableModels(models);
        }
        m_testOutput->appendPlainText(tr("Probe failed: %1").arg(message));
        if (acceptAfter) {
            const bool tlsRejected = m_tlsRejected;
            const bool trustRejected = m_trustRejected;
            m_tlsRejected = false;
            m_trustRejected = false;
            if (tlsRejected) {
                QMessageBox::critical(
                    this, tr("TLS certificate fingerprint changed"),
                    tr("The server certificate does not match the saved public key fingerprint, so the"
                       " connection was aborted before the request body was sent.\n\nThis may be a normal"
                       " renewal, a certificate change or a CDN node switch, but it may also mean an"
                       " intermediate gateway is replacing the certificate. Once you trust the current"
                       " network, click \"Test\" again and choose \"Review differences and decide…\" in the"
                       " prompt to update the fingerprint."));
            } else if (trustRejected) {
                QMessageBox::warning(
                    this, tr("No certificate recorded"),
                    tr("The first certificate confirmation was canceled and the probe request was not"
                       " sent.\n\nIf you are not sure the current network is safe, switch to a trusted"
                       " network and retry."));
            } else {
                QMessageBox::warning(this, tr("API key unavailable"), message);
            }
        }
        return;
    }

    // Record them on the current entry so the AI assistant panel can switch between these models directly
    if (m_current >= 0 && m_current < m_profiles.size())
        m_profiles[m_current].models = models;
    updateAvailableModels(models);
    m_verifiedFor = m_urlEdit->text().trimmed() + QLatin1Char('|') + m_keyEdit->text().trimmed();

    const QString activeModel = m_modelEdit->text().trimmed();
    if (listed) {
        m_testOutput->appendPlainText(
            tr("Available models (%1): %2").arg(models.size()).arg(models.join(QStringLiteral(", "))));
    } else {
        m_testOutput->appendPlainText(
            tr("This endpoint does not expose a model list; verified that the current model"
               " \"%1\" works.").arg(activeModel));
    }

    if (acceptAfter) {
        QDialog::accept();
        return;
    }

    startChatPing();
}

OpenAiCompatProvider::Config AiHttpSettingsDialog::configFromWidgets() const
{
    OpenAiCompatProvider::Config config;
    config.baseUrl = m_urlEdit->text().trimmed();
    config.apiKey = m_keyEdit->text().trimmed();
    config.model = m_modelEdit->text().trimmed();
    config.timeoutSec = m_timeoutSpin->value();
    config.maxRetries = m_retriesSpin->value();
    config.systemPrompt = m_systemEdit->toPlainText().trimmed();
    config.stream = m_streamCheck->isChecked();
    config.allowEdits = m_editsCheck->isChecked();
    config.patchVerify = m_patchVerifyCheck->isChecked();
    config.enableTools = m_toolsCheck->isChecked();
    config.allowCommands = m_toolsCheck->isChecked() && m_commandsCheck->isChecked();
    if (m_current >= 0 && m_current < m_profiles.size()) {
        const AiModelProfile &profile = m_profiles.at(m_current);
        config.tlsPinHost = profile.tlsPinHost;
        config.tlsPins = profile.tlsPins;
        config.contextTokens = profile.contextTokensFor(config.model);
        config.tokenizer = profile.tokenizerFor(config.model);
        config.maxToolRounds = profile.maxToolRounds;
        config.maxPromptTokens = profile.maxPromptTokens;
    }
    return config;
}

OpenAiCompatProvider::Config AiHttpSettingsDialog::config() const
{
    OpenAiCompatProvider::Config config = configFromWidgets();
    if (m_current >= 0 && m_current < m_profiles.size()) {
        const AiModelProfile &profile = m_profiles.at(m_current);
        config.baseUrl = profile.baseUrl;
        config.apiKey = profile.apiKey;
        config.model = profile.model;
    }
    return config;
}

void AiHttpSettingsDialog::runTest()
{
    if (m_testProvider && m_testProvider->isRunning())
        return;
    if (!confirmInsecureHttp())
        return;

    // Probe the key and list the available models first; once that passes, run one real chat test
    if (currentCredentialsVerified())
        startChatPing();
    else
        runProbe(false);
}

void AiHttpSettingsDialog::startChatPing()
{
    if (m_testProvider && m_testProvider->isRunning())
        return;

    if (!m_testProvider) {
        m_testProvider = new OpenAiCompatProvider(this);
        connect(m_testProvider, &AiProvider::chunk, this, [this](const QString &text) {
            m_testOutput->moveCursor(QTextCursor::End);
            m_testOutput->insertPlainText(text);
        });
        connect(m_testProvider, &AiProvider::notice, this, [this](const QString &message) {
            m_testOutput->appendPlainText(message);
        });
        connect(m_testProvider, &AiProvider::finished, this, [this]() {
            m_testOutput->appendPlainText(tr("— Finished —"));
        });
        connect(m_testProvider, &AiProvider::failed, this, [this](const QString &message) {
            m_testOutput->appendPlainText(tr("Failed: ") + message);
        });
        connect(m_testProvider, &OpenAiCompatProvider::tlsPinLearned, this,
                &AiHttpSettingsDialog::rememberPin);
        connect(m_testProvider, &OpenAiCompatProvider::tlsPinMismatch, this,
                [this](const QString &host, const QStringList &expectedPins,
                       const QString &actualPin, const QSslCertificate &certificate) {
            rememberPendingPinChange(host, expectedPins, actualPin, certificate);
        }, Qt::QueuedConnection);
        connect(m_testProvider, &OpenAiCompatProvider::tlsTrustRequired, this,
                [this](const QString &host, const QSslCertificate &certificate) {
            TlsTrustDialog dialog(host, certificate, this);
            m_testProvider->resolveTlsTrust(dialog.exec() == QDialog::Accepted);
        }, Qt::QueuedConnection);
    }

    // The test does not enable file edits, so a self-check never triggers edit proposals
    OpenAiCompatProvider::Config probe = configFromWidgets();
    probe.allowEdits = false;
    m_testProvider->setConfig(probe);

    AiRequest request;
    request.prompt = QStringLiteral("ping");

    m_testOutput->appendPlainText(
        tr("Test request sent to %1…").arg(OpenAiCompatProvider::chatCompletionsUrl(probe.baseUrl)));
    m_testProvider->send(request);
}
