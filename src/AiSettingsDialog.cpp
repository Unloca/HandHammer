// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiSettingsDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTextCursor>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// traecli runs lsb_release -a at startup to detect the distribution. Killing it directly closes
// the output pipe handed to lsb_release first, so lsb_release throws BrokenPipeError on stderr and
// Ubuntu apport pops up an "lsb_release 已停止" dialog. Read-only probes are therefore
// disconnected, orphaned from the parent, and left to finish and delete themselves.
void detachProbeProcess(QProcess *process)
{
    if (!process)
        return;
    process->disconnect();
    process->setParent(nullptr);
    QObject::connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     process, &QObject::deleteLater);
    if (process->state() == QProcess::NotRunning)
        process->deleteLater();
}

} // namespace

QString AiSettingsDialog::traePresetCommand()
{
    // traecli supports `exec [PROMPT]`; when PROMPT is omitted or "-" the instruction is read from stdin.
    // --json makes traecli emit an event stream, which the UI can parse and display as it arrives
    return QStringLiteral("traecli exec --json --color never -");
}

QString AiSettingsDialog::traePresetRequestMode()
{
    return QStringLiteral("traecli");
}

QString AiSettingsDialog::echoPresetCommand()
{
    return QStringLiteral(
        "sh -c 'read -r l; printf \"{\\\"type\\\":\\\"chunk\\\",\\\"text\\\":\\\"协议自检通过\\\"}\\n{\\\"type\\\":\\\"done\\\"}\\n\"'");
}

AiSettingsDialog::AiSettingsDialog(const ExternalCommandProvider::Config &config, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("TRAE CLI Settings"));

    auto *layout = new QVBoxLayout(this);

    // The common area keeps only the preset and status: picking a preset is enough for most users,
    // the rest of the details live under "高级设置"
    auto *basicForm = new QFormLayout();
    m_presetBox = new QComboBox(this);
    m_presetBox->addItems({tr("TRAE CLI"), tr("Custom external command"), tr("Loopback self-test (offline)")});
    m_modelBox = new QComboBox(this);
    m_modelBox->setEditable(true);
    m_modelBox->setInsertPolicy(QComboBox::NoInsert);
    m_modelBox->lineEdit()->setPlaceholderText(tr("Leave empty to use the TRAE CLI default model"));
    m_modelBox->setToolTip(tr("Suggestions come from `traecli models`; you can also type a model name directly."));
    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    basicForm->addRow(tr("Preset"), m_presetBox);
    basicForm->addRow(tr("Model"), m_modelBox);
    m_modelLabel = basicForm->labelForField(m_modelBox);
    basicForm->addRow(tr("Status"), m_statusLabel);
    layout->addLayout(basicForm);

    m_advancedToggle = new QToolButton(this);
    m_advancedToggle->setText(tr("Advanced settings"));
    m_advancedToggle->setCheckable(true);
    m_advancedToggle->setAutoRaise(true);
    m_advancedToggle->setArrowType(Qt::RightArrow);
    m_advancedToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    layout->addWidget(m_advancedToggle, 0, Qt::AlignLeft);

    m_advancedPanel = new QWidget(this);
    auto *advancedForm = new QFormLayout(m_advancedPanel);
    advancedForm->setContentsMargins(0, 0, 0, 0);
    m_commandEdit = new QLineEdit(m_advancedPanel);
    m_commandEdit->setPlaceholderText(tr("e.g. traecli exec --color never -"));
    m_workDirEdit = new QLineEdit(m_advancedPanel);
    m_workDirEdit->setPlaceholderText(tr("Leave empty to use the current project root"));
    m_timeoutSpin = new QSpinBox(m_advancedPanel);
    m_timeoutSpin->setRange(60, 86400);
    m_timeoutSpin->setSuffix(tr(" s"));
    m_timeoutSpin->setToolTip(tr("Cumulative time limit excluding tool execution; the timer pauses while tools"
                                 " run, so long scripts can be followed to completion"));
    m_idleTimeoutSpin = new QSpinBox(m_advancedPanel);
    m_idleTimeoutSpin->setRange(10, 3600);
    m_idleTimeoutSpin->setSuffix(tr(" s"));
    m_idleTimeoutSpin->setToolTip(tr("If no output arrives within this period, the request is treated as stuck and"
                                     " stopped"));
    m_encodingBox = new QComboBox(m_advancedPanel);
    m_encodingBox->addItems({QStringLiteral("UTF-8"), tr("Local encoding")});
    m_requestModeBox = new QComboBox(m_advancedPanel);
    m_requestModeBox->addItems({tr("JSONL protocol"), tr("Plain-text prompt"), tr("traecli event stream")});
    m_envEdit = new QPlainTextEdit(m_advancedPanel);
    m_envEdit->setPlaceholderText(tr("One per line, e.g. KEY=VALUE"));
    m_envEdit->setFixedHeight(66);

    auto *commandRow = new QWidget(m_advancedPanel);
    auto *commandLayout = new QHBoxLayout(commandRow);
    commandLayout->setContentsMargins(0, 0, 0, 0);
    commandLayout->addWidget(m_commandEdit, 1);
    m_browseButton = new QPushButton(tr("Browse…"), commandRow);
    commandLayout->addWidget(m_browseButton);

    advancedForm->addRow(tr("Command"), commandRow);
    advancedForm->addRow(tr("Working directory"), m_workDirEdit);
    advancedForm->addRow(tr("Request mode"), m_requestModeBox);
    advancedForm->addRow(tr("Timeout"), m_timeoutSpin);
    advancedForm->addRow(tr("Idle timeout"), m_idleTimeoutSpin);
    advancedForm->addRow(tr("Output encoding"), m_encodingBox);
    advancedForm->addRow(tr("Environment variables"), m_envEdit);
    m_advancedPanel->setVisible(false);
    layout->addWidget(m_advancedPanel);

    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    layout->addWidget(m_note);

    auto *testRow = new QHBoxLayout();
    m_testButton = new QPushButton(tr("Test"), this);
    m_loginButton = new QPushButton(tr("Sign in"), this);
    m_logoutButton = new QPushButton(tr("Sign out"), this);
    testRow->addWidget(m_testButton);
    testRow->addWidget(m_loginButton);
    testRow->addWidget(m_logoutButton);
    testRow->addStretch(1);
    layout->addLayout(testRow);

    m_testOutput = new QPlainTextEdit(this);
    m_testOutput->setReadOnly(true);
    m_testOutput->setPlaceholderText(tr("Click Test to send a ping request; the raw output is shown here"));
    m_testOutput->setFixedHeight(100);
    layout->addWidget(m_testOutput);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    m_buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    layout->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_presetBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &AiSettingsDialog::applyPreset);
    // The request mode decides whether the model parameter takes effect: entering or leaving the
    // traecli event-stream mode toggles the row and the model candidate loading
    connect(m_requestModeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this]() {
                updateModelRow();
                loadAvailableModels();
            });
    connect(m_testButton, &QPushButton::clicked, this, &AiSettingsDialog::runTest);
    connect(m_advancedToggle, &QToolButton::toggled, this, [this](bool on) {
        // The minimum height pinned by syncWrappedHeights() still describes the expanded layout,
        // and adjustSize() cannot shrink below the minimum: clear it first so collapsing really shrinks.
        setMinimumSize(0, 0);
        m_advancedPanel->setVisible(on);
        m_advancedToggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        adjustSize();
        syncWrappedHeights();
    });
    // Re-probe after the command changes (Enter/focus out), so the probe command is not run per keystroke
    connect(m_commandEdit, &QLineEdit::editingFinished, this, &AiSettingsDialog::updateDetection);
    connect(m_browseButton, &QPushButton::clicked, this, &AiSettingsDialog::browseCommand);
    connect(m_loginButton, &QPushButton::clicked, this, [this]() {
        const QString cli = detectedCli();
        if (cli.isEmpty())
            return;
        emit loginRequested(cli);
        m_loginText = tr("A sign-in terminal has been opened; this window re-checks automatically when"
                         " you come back.");
        updateStatusLabel();
    });
    connect(m_logoutButton, &QPushButton::clicked, this, &AiSettingsDialog::logoutCli);
    installEventFilter(this);

    setConfig(config);

    // Size the initial width from the content first, then correct the wrapped label heights for that width
    resize(qMax(600, sizeHint().width()), sizeHint().height());
    syncWrappedHeights();
}

// The height of a word-wrapped label depends on the actual width, while Qt estimates the minimum
// height from a single line. Without expanding it explicitly, extra lines in the login state,
// account and note texts push the layout into overlaps: the OK/Cancel buttons end up on top of
// the test output box.
void AiSettingsDialog::syncWrappedHeights()
{
    const int total = qMax(width(), 600);
    if (m_statusLabel)
        m_statusLabel->setMinimumHeight(
            qMax(0, m_statusLabel->heightForWidth(qMax(300, total - 140))));
    if (m_note)
        m_note->setMinimumHeight(qMax(0, m_note->heightForWidth(qMax(300, total - 24))));

    if (QLayout *l = layout()) {
        l->activate();
        const QSize min = l->minimumSize();
        setMinimumSize(qMax(600, min.width()), min.height());
        if (height() < min.height())
            resize(width(), min.height());
    }
}

// A login check may still be running when the dialog closes. QProcess's destructor calls kill(),
// which closes traecli's pipes first and makes the lsb_release -a it spawned at startup crash
// with BrokenPipe and raise a system dialog. So read-only probes are not killed: they are
// disconnected, orphaned and allowed to finish and delete themselves.
AiSettingsDialog::~AiSettingsDialog()
{
    for (QProcess *process : {m_statusProcess, m_modelsProcess}) {
        detachProbeProcess(process);
    }
    m_statusProcess = nullptr;
    m_modelsProcess = nullptr;
    // The "test" provider backs a request the user started, so it still shuts down synchronously with process-group semantics
    if (m_testProvider) {
        disconnect(m_testProvider, nullptr, this, nullptr);
        m_testProvider->shutdown();
    }
}

// Executable for the current command: look in PATH first, then fall back to ~/.local/bin (the usual traecli install location)
QString AiSettingsDialog::detectedCli() const
{
    const QString program =
        m_commandEdit->text().trimmed().section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty);
    if (program.isEmpty())
        return QString();

    const QString fileName = QFileInfo(program).fileName();
    QString cli = QStandardPaths::findExecutable(program);
    if (cli.isEmpty()) {
        const QString fallback =
            QDir(QDir::homePath()).filePath(QStringLiteral(".local/bin/") + fileName);
        if (QFileInfo(fallback).isExecutable())
            cli = fallback;
    }
    return cli;
}

void AiSettingsDialog::updateDetection()
{
    const QString program =
        m_commandEdit->text().trimmed().section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty);
    // Allow a renamed traecli (e.g. traecli-0.9) by checking whether the file name contains the string
    const bool traecli =
        QFileInfo(program).fileName().contains(QStringLiteral("traecli"), Qt::CaseInsensitive);
    const QString cli = detectedCli();

    updateModelRow();
    m_loginButton->setEnabled(traecli && !cli.isEmpty());
    m_logoutButton->setEnabled(traecli && !cli.isEmpty());
    if (!traecli) {
        m_detectionText = tr("The current command is not traecli; sign-in status is not checked.");
        m_loginText.clear();
        m_accountText.clear();
        updateStatusLabel();
        return;
    }
    if (cli.isEmpty()) {
        m_detectionText =
            tr("traecli was not found. Install it first, or expand \"Advanced settings\" to"
               " specify the executable path.");
        m_loginText.clear();
        m_accountText.clear();
        updateStatusLabel();
        return;
    }

    m_detectionText = tr("traecli detected: %1").arg(cli);
    updateStatusLabel();
    loadAvailableModels();
    checkLoginStatus();
}

// The status area always has three lines: detection result / login state / current account
void AiSettingsDialog::updateStatusLabel()
{
    QStringList lines;
    if (!m_detectionText.isEmpty())
        lines << m_detectionText;
    if (!m_loginText.isEmpty())
        lines << m_loginText;
    if (!m_accountText.isEmpty())
        lines << m_accountText;
    m_statusLabel->setText(lines.join(QLatin1Char('\n')));
    syncWrappedHeights();
}

// traecli's login status only reports whether the user is logged in; account details live in the credentials file
void AiSettingsDialog::updateAccountInfo()
{
    m_accountText.clear();

    QFile file(QDir(QDir::homePath()).filePath(QStringLiteral(".trae/cli/auth.json")));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject trae = QJsonDocument::fromJson(file.readAll())
                                     .object()
                                     .value(QStringLiteral("trae"))
                                     .toObject();
        const QString name = trae.value(QStringLiteral("user_name")).toString();
        const QString email = trae.value(QStringLiteral("user_email")).toString();
        if (!name.isEmpty() && !email.isEmpty())
            m_accountText = tr("Current account: %1 (%2)").arg(name, email);
        else if (!email.isEmpty())
            m_accountText = tr("Current account: %1").arg(email);
        else if (!name.isEmpty())
            m_accountText = tr("Current account: %1").arg(name);
    }
    if (m_accountText.isEmpty())
        m_accountText = tr("Current account: not signed in");

    updateStatusLabel();
}

void AiSettingsDialog::logoutCli()
{
    const QString cli = detectedCli();
    if (cli.isEmpty())
        return;

    QMessageBox box(QMessageBox::Question, tr("Sign out"), tr("Sign out of the current TRAE CLI account?"),
                    QMessageBox::NoButton, this);
    QPushButton *confirm = box.addButton(tr("Confirm"), QMessageBox::AcceptRole);
    QPushButton *cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.exec();
    if (box.clickedButton() != confirm)
        return;

    m_loginText = tr("Sign-in status: signing out…");
    updateStatusLabel();

    auto *process = new QProcess(this);
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process]() {
                process->deleteLater();
                updateDetection(); // Probe again and refresh the account
            });
    process->start(cli, {QStringLiteral("logout")});
}

// Run traecli login status asynchronously and append the result after the detection text
void AiSettingsDialog::checkLoginStatus()
{
    const QString cli = detectedCli();
    if (cli.isEmpty())
        return;

    // Do not restart while a check is already running: it used to kill the old one and start a new
    // process, but traecli spawns lsb_release -a at startup and killing the parent makes it crash
    // with BrokenPipe. Just wait for the old check to call back.
    if (m_statusProcess)
        return;
    m_loginCheckTimedOut = false;
    m_loginText = tr("Sign-in status: checking…");
    updateStatusLabel();

    auto *process = new QProcess(this);
    m_statusProcess = process;
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process](int exitCode, QProcess::ExitStatus status) {
                if (m_statusProcess != process)
                    return; // Superseded by a newer check
                const QString output = QString::fromLocal8Bit(process->readAllStandardOutput())
                                       + QString::fromLocal8Bit(process->readAllStandardError());
                const bool loggedIn = !m_loginCheckTimedOut && status == QProcess::NormalExit
                                      && exitCode == 0
                                      && !output.contains(QStringLiteral("not logged in"),
                                                          Qt::CaseInsensitive);
                const QString state =
                    m_loginCheckTimedOut
                        ? tr("Sign-in status: unknown (the command did not respond)")
                        : (loggedIn ? tr("Sign-in status: signed in") : tr("Sign-in status: not signed in; click \"Sign in\""));
                m_loginText = state;
                updateAccountInfo(); // Refreshes the whole status block, including the current account
                if (m_statusProcess == process)
                    m_statusProcess = nullptr;
                process->deleteLater();
            });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (m_statusProcess != process)
            return;
        if (error == QProcess::Crashed && m_loginCheckTimedOut)
            return; // Killed on timeout; finished() will wrap up
        m_loginText = tr("Sign-in status: unknown");
        updateAccountInfo();
        m_statusProcess = nullptr;
        process->deleteLater();
    });
    process->start(cli, {QStringLiteral("login"), QStringLiteral("status")});
    QTimer::singleShot(8000, this, [this, process]() {
        if (m_statusProcess != process)
            return;
        m_loginCheckTimedOut = true;
        m_statusProcess = nullptr;
        // No kill: let traecli and the lsb_release it started wrap up on their own
        detachProbeProcess(process);
        m_loginText = tr("Sign-in status: unknown (the command did not respond)");
        updateAccountInfo();
    });
}

void AiSettingsDialog::browseCommand()
{
    const QString file = QFileDialog::getOpenFileName(this, tr("Select the traecli executable"));
    if (file.isEmpty())
        return;

    m_commandEdit->setText(file + QStringLiteral(" exec --json --color never -"));
    m_requestModeBox->setCurrentIndex(2); // traecli event stream
    updateDetection();
}

// The model parameter is only appended to the command line in traecli event-stream mode; in other
// modes the row is hidden to avoid misleading the user
void AiSettingsDialog::updateModelRow()
{
    const QString program =
        m_commandEdit->text().trimmed().section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty);
    const bool traecli =
        QFileInfo(program).fileName().contains(QStringLiteral("traecli"), Qt::CaseInsensitive);
    const bool show = m_requestModeBox->currentIndex() == 2 && traecli;
    m_modelBox->setVisible(show);
    if (m_modelLabel)
        m_modelLabel->setVisible(show);
}

// Read TRAE CLI's built-in models: run `traecli models` and fill the editable combo box, one per line.
// Stay silent on failure; the user can still type a model name manually.
void AiSettingsDialog::loadAvailableModels()
{
    if (m_requestModeBox->currentIndex() != 2)
        return;
    const QString program =
        m_commandEdit->text().trimmed().section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty);
    if (!QFileInfo(program).fileName().contains(QStringLiteral("traecli"), Qt::CaseInsensitive))
        return;
    const QString cli = detectedCli();
    if (cli.isEmpty() || cli == m_modelsLoadedFor || m_modelsProcess)
        return;

    auto *process = new QProcess(this);
    m_modelsProcess = process;
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process](int exitCode, QProcess::ExitStatus status) {
                if (m_modelsProcess != process)
                    return;
                m_modelsProcess = nullptr;
                process->deleteLater();
                if (status != QProcess::NormalExit || exitCode != 0)
                    return;
                QStringList models;
                const QStringList lines =
                    QString::fromUtf8(process->readAllStandardOutput())
                        .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                for (const QString &line : lines) {
                    const QString name = line.trimmed();
                    if (!name.isEmpty())
                        models.append(name);
                }
                if (models.isEmpty())
                    return;
                const QString current = m_modelBox->currentText();
                m_modelBox->clear();
                m_modelBox->addItems(models);
                m_modelBox->setEditText(current);
            });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError) {
        if (m_modelsProcess != process)
            return;
        m_modelsProcess = nullptr;
        process->deleteLater();
    });
    process->start(cli, {QStringLiteral("models")});
}

bool AiSettingsDialog::eventFilter(QObject *obj, QEvent *event)
{
    // Re-check the login status when the window regains focus from the login terminal
    if (obj == this && event->type() == QEvent::WindowActivate)
        updateDetection();
    return QDialog::eventFilter(obj, event);
}

void AiSettingsDialog::setConfig(const ExternalCommandProvider::Config &config)
{
    m_commandEdit->setText(config.command);
    m_workDirEdit->setText(config.workingDir);
    m_timeoutSpin->setValue(config.timeoutSec > 0 ? config.timeoutSec : 1800);
    m_idleTimeoutSpin->setValue(config.idleTimeoutSec > 0 ? config.idleTimeoutSec : 600);
    m_encodingBox->setCurrentIndex(
        config.encoding.compare(QLatin1String("local8bit"), Qt::CaseInsensitive) == 0 ? 1 : 0);
    int modeIndex = 0;
    if (config.requestMode.compare(QLatin1String("plain"), Qt::CaseInsensitive) == 0)
        modeIndex = 1;
    else if (config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0)
        modeIndex = 2;
    m_requestModeBox->setCurrentIndex(modeIndex);
    m_modelBox->setEditText(config.model);
    m_sandboxMode = config.sandboxMode;
    m_envEdit->setPlainText(config.env.join(QLatin1Char('\n')));

    int preset = 1; // Custom
    if (config.command == traePresetCommand())
        preset = 0;
    else if (config.command == echoPresetCommand())
        preset = 2;

    {
        // Avoid applyPreset overwriting the already filled-in command while setting the combo index
        const QSignalBlocker blocker(m_presetBox);
        m_presetBox->setCurrentIndex(preset);
    }
    updateNote(preset);
    updateDetection();
}

ExternalCommandProvider::Config AiSettingsDialog::config() const
{
    return configFromWidgets();
}

ExternalCommandProvider::Config AiSettingsDialog::configFromWidgets() const
{
    ExternalCommandProvider::Config config;
    config.command = m_commandEdit->text().trimmed();
    config.workingDir = m_workDirEdit->text().trimmed();
    config.timeoutSec = m_timeoutSpin->value();
    config.idleTimeoutSec = m_idleTimeoutSpin->value();
    config.encoding = m_encodingBox->currentIndex() == 1 ? QStringLiteral("local8bit")
                                                        : QStringLiteral("utf-8");
    switch (m_requestModeBox->currentIndex()) {
    case 1:
        config.requestMode = QStringLiteral("plain");
        break;
    case 2:
        config.requestMode = QStringLiteral("traecli");
        break;
    default:
        config.requestMode = QStringLiteral("jsonl");
        break;
    }
    config.sandboxMode = m_sandboxMode; // Maintained by the mode selector at the bottom of the AI panel; passed through unchanged
    // Only effective in traecli event-stream mode; empty means --model is not appended
    config.model = m_modelBox->currentText().trimmed();

    QStringList env;
    const QStringList lines = m_envEdit->toPlainText().split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            env.append(trimmed);
    }
    config.env = env;
    return config;
}

void AiSettingsDialog::applyPreset(int index)
{
    if (index == 0) {
        m_commandEdit->setText(traePresetCommand());
        m_requestModeBox->setCurrentIndex(2); // traecli event stream
    } else if (index == 2) {
        m_commandEdit->setText(echoPresetCommand());
        m_requestModeBox->setCurrentIndex(0); // JSONL protocol (the loopback self-test exercises the protocol itself)
    }
    // index == 1 (custom): keep whatever the user has already entered
    updateNote(index);
    updateDetection();
}

void AiSettingsDialog::updateNote(int index)
{
    if (index == 0) {
        m_note->setText(tr("Note: run traecli login first. The command uses --json to emit an event stream,"
                           " and only the final answer is shown; reasoning and tool calls are hidden. At"
                           " the bottom of the AI panel you can switch traecli permissions: read-only /"
                           " workspace writable (default; the AI can read and modify the current project) /"
                           " full access (it can also reach paths outside the project). If you only want"
                           " the AI to see the current file, tick \"Include current file\" to put the content"
                           " into the prompt."));
    } else if (index == 2) {
        m_note->setText(tr("Note: the loopback self-test is offline and only echoes one protocol message,"
                           " just to confirm the channel works."));
    } else {
        m_note->setText(tr("Note: the JSONL protocol writes the request to the command's stdin as one line"
                           " of JSON (then closes it) and reads stdout line by line, showing non-JSON lines"
                           " as plain text; plain-text mode writes only the question itself."));
    }
    syncWrappedHeights();
}

void AiSettingsDialog::runTest()
{
    if (m_testProvider && m_testProvider->isRunning())
        return;

    if (!m_testProvider) {
        m_testProvider = new ExternalCommandProvider(this);
        connect(m_testProvider, &AiProvider::chunk, this, [this](const QString &text) {
            m_testOutput->moveCursor(QTextCursor::End);
            m_testOutput->insertPlainText(text);
        });
        connect(m_testProvider, &AiProvider::finished, this, [this]() {
            m_testOutput->appendPlainText(tr("— Finished —"));
        });
        connect(m_testProvider, &AiProvider::failed, this, [this](const QString &message) {
            m_testOutput->appendPlainText(tr("Failed: ") + message);
        });
    }

    m_testProvider->setConfig(configFromWidgets());

    AiRequest request;
    request.prompt = QStringLiteral("ping");

    m_testOutput->setPlainText(tr("Test request sent…"));
    m_testOutput->moveCursor(QTextCursor::End);
    m_testOutput->insertPlainText(QStringLiteral("\n"));
    m_testProvider->send(request);
}
