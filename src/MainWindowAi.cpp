// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "MainWindow.h"

#include "MainWindowSupport.h"

#include "ClangIndex.h"
#include "AiController.h"
#include "AiPanel.h"
#include "AiProvider.h"
#include "AiSettingsController.h"
#include "BuildProbe.h"
#include "AiCommandDialog.h"
#include "CommandAllowListDialog.h"
#include "AiEditDialog.h"
#include "AiHistoryDialog.h"
#include "AiHttpSettingsDialog.h"
#include "AiSettingsDialog.h"
#include "CodeEditor.h"
#include "ContextPolicy.h"
#include "EditProposal.h"
#include "HexEditor.h"
#include "ImageViewer.h"
#include "MemberCompletion.h"
#include "ProjectCommands.h"
#include "RunStore.h"
#include "SafeFileWriter.h"
#include "SessionStore.h"
#include "TextFileCodec.h"
#include "TlsPinChangeDialog.h"
#include "TlsPolicy.h"
#include "TlsTrustDialog.h"
#include "WorkspaceCheckpoint.h"

#include <QAbstractScrollArea>
#include <QAbstractItemView>
#include <QAbstractTableModel>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFont>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLibraryInfo>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSet>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QStatusBar>
#include <QStringListModel>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolBar>
#include <QTranslator>
#include <QTreeView>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

// ---- AI assistant (mode 1: external command) ----

ExternalCommandProvider::Config MainWindow::loadAiConfig() const
{
    return AiSettingsController().loadExternalConfig();
}

void MainWindow::saveAiConfig(const ExternalCommandProvider::Config &config) const
{
    AiSettingsController().saveExternalConfig(config);
}

void MainWindow::showAiPanel()
{
    if (m_sideDock)
        m_sideDock->show();
    if (m_aiPanel)
        m_sideTabs->setCurrentWidget(m_aiPanel);
}

void MainWindow::explainSelectionWithAi()
{
    CodeEditor *editor = currentEditor();
    if (!editor || !editor->textCursor().hasSelection()) {
        statusBar()->showMessage(tr("Select some code in the editor first"), 4000);
        return;
    }

    showAiPanel();
    m_aiPanel->setIncludeSelection(true);
    m_aiPanel->setPrompt(tr("Please explain what this code does."));
    m_aiPanel->focusInput();
}

// Open the traecli login UI in a terminal emulator so the user can log in interactively
static bool openLoginTerminal(const QString &cli)
{
    const QString command =
        QCoreApplication::translate(
            "MainWindow","\"%1\" login; echo; echo \"Press Enter to close this window once you are logged in\"; read")
            .arg(cli);

    const QStringList terminals = {
        QStringLiteral("x-terminal-emulator"), QStringLiteral("gnome-terminal"),
        QStringLiteral("konsole"), QStringLiteral("xfce4-terminal"), QStringLiteral("xterm")};
    for (const QString &terminal : terminals) {
        if (QStandardPaths::findExecutable(terminal).isEmpty())
            continue;

        QStringList args;
        if (terminal == QLatin1String("gnome-terminal"))
            args << QStringLiteral("--") << QStringLiteral("bash") << QStringLiteral("-lc") << command;
        else if (terminal == QLatin1String("xfce4-terminal"))
            args << QStringLiteral("-x") << QStringLiteral("bash") << QStringLiteral("-lc") << command;
        else
            args << QStringLiteral("-e") << QStringLiteral("bash") << QStringLiteral("-lc") << command;
        if (QProcess::startDetached(terminal, args))
            return true;
    }
    return false;
}

// If the external command backend uses traecli: check login state before sending and offer login
// guidance when not logged in. Verified paths are cached in-process; the first check runs
// asynchronously and the request resumes when it returns.
void MainWindow::ensureExternalAiReady(const std::function<void()> &onReady)
{
    if (m_aiController->backendId() != QLatin1String("external")) {
        onReady();
        return;
    }

    const QString command = m_externalProvider->config().command.trimmed();
    const QString program = command.section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty);
    if (program.isEmpty() || QFileInfo(program).fileName() != QLatin1String("traecli")) {
        onReady(); // Custom commands are not login-checked
        return;
    }

    QString cli = QStandardPaths::findExecutable(program);
    if (cli.isEmpty()) {
        const QString fallback =
            QDir(QDir::homePath()).filePath(QStringLiteral(".local/bin/") + program);
        if (QFileInfo::exists(fallback))
            cli = fallback;
    }
    if (cli.isEmpty()) {
        m_aiPreparing = false;
        m_aiPanel->setRunning(false);
        QMessageBox::warning(
            this, tr("AI Sign-in"),
            tr("Command %1 was not found. Check the command in AI Settings or switch to another"
               " backend.").arg(program));
        return;
    }

    if (cli == m_aiLoginVerifiedCli) {
        onReady();
        return;
    }

    if (m_loginCheckProcess)
        return; // A check is already running (the UI is locked, so this normally cannot happen)

    m_aiPanel->setBusyStatus(tr("Checking AI sign-in status…"));

    auto *process = new QProcess(this);
    m_loginCheckProcess = process;
    process->setProgram(cli);
    process->setArguments({QStringLiteral("login"), QStringLiteral("status")});
    process->setProcessChannelMode(QProcess::MergedChannels);

    // Start failure, crash and timeout all pass through as "state unknown", as the old synchronous
    // implementation did: a failed check never blocks the request.
    auto handled = std::make_shared<bool>(false);
    auto finish = [this, onReady, cli, program, handled](bool loggedIn, bool unknown) {
        if (*handled)
            return;
        *handled = true;
        if (m_loginCheckProcess) {
            m_loginCheckProcess->deleteLater();
            m_loginCheckProcess = nullptr;
        }
        if (unknown || loggedIn) {
            if (loggedIn)
                m_aiLoginVerifiedCli = cli;
            onReady();
            return;
        }

        m_aiPreparing = false;
        m_aiPanel->setRunning(false);
        QMessageBox box(this);
        box.setIcon(QMessageBox::Information);
        box.setWindowTitle(tr("AI Sign-in"));
        box.setText(tr("traecli is not signed in, so the AI request cannot be sent."));
        box.setInformativeText(
            tr("Click \"Sign in\" to open a terminal running traecli login; resend your question"
               " after signing in."));
        QPushButton *loginButton = box.addButton(tr("Sign in"), QMessageBox::AcceptRole);
        box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != loginButton)
            return;

        if (!openLoginTerminal(cli)) {
            QMessageBox::warning(this, tr("AI Sign-in"),
                                 tr("Could not open a terminal automatically. Run manually: %1 login").arg(program));
            return;
        }

        m_aiPanel->appendNotice(tr("Sign-in terminal opened. Complete the sign-in, then resend your question."));
    };

    connect(process, &QProcess::finished, this,
            [process, finish](int exitCode, QProcess::ExitStatus status) {
                const QString output = QString::fromLocal8Bit(process->readAll());
                if (status != QProcess::NormalExit) {
                    finish(false, true);
                    return;
                }
                const bool loggedIn = exitCode == 0
                    && !output.contains(QStringLiteral("not logged in"), Qt::CaseInsensitive);
                finish(loggedIn, false);
            });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        finish(false, true);
    });
    QTimer::singleShot(8000, process, [this, process, finish]() {
        if (process->state() == QProcess::NotRunning)
            return;
        // No kill on timeout: traecli runs lsb_release -a internally at startup, and killing the parent
        // closes its output pipe early and triggers a crash dialog. Detaching lets it finish on its own.
        detachProbeProcess(process);
        if (m_loginCheckProcess == process)
            m_loginCheckProcess = nullptr;
        finish(false, true); // Unknown state is allowed through
    });
    process->start();
}

void MainWindow::refreshAiCommandMenu()
{
    if (!m_aiCommandMenu)
        return;
    m_aiCommandMenu->clear();
    const QStringList names = ProjectCommands::names(m_projectRoot);
    if (names.isEmpty()) {
        QAction *empty =
            m_aiCommandMenu->addAction(tr("(Put .md files in .handhammer/commands/)"));
        empty->setEnabled(false);
        return;
    }
    for (const QString &name : names) {
        QAction *action = m_aiCommandMenu->addAction(QLatin1Char('/') + name);
        connect(action, &QAction::triggered, this, [this, name]() {
            if (!m_aiPanel)
                return;
            m_aiPanel->setPrompt(QLatin1Char('/') + name + QLatin1Char(' '));
            showAiPanel();
            m_aiPanel->focusInput();
        });
    }
}

void MainWindow::sendAiRequest()
{
    if (!m_aiPanel)
        return;
    if (m_aiBusy || m_aiController->isRunning()) {
        statusBar()->showMessage(tr("The previous request is still running"), 4000);
        return;
    }

    QString prompt = m_aiPanel->prompt().trimmed();
    if (prompt.isEmpty()) {
        statusBar()->showMessage(tr("Please enter a question"), 4000);
        return;
    }
    // A prompt starting with /<name> expands a project-level command template; otherwise it is sent as plain text.
    QString commandName;
    prompt = ProjectCommands::expand(m_projectRoot, prompt, &commandName);
    if (!commandName.isEmpty())
        statusBar()->showMessage(tr("Expanded custom command /%1").arg(commandName), 3000);

    // Enter the running state first: the click gives instant feedback, while the login check and
    // checkpoint happen in the background so the UI thread is never blocked.
    m_aiPreparing = true;
    m_aiPanel->setRunning(true);
    m_aiPanel->setBusyStatus(tr("Preparing the request…"));
    ensureExternalAiReady([this, prompt]() {
        // "Stop" was clicked during preparation: do not send
        if (!m_aiPreparing)
            return;
        startAiRequest(prompt);
    });
}

void MainWindow::startAiRequest(const QString &prompt)
{
    m_aiPreparing = false;
    m_usageProgressPrompt = 0;
    m_usageProgressCompletion = 0;
    m_usageProgressCached = 0;

    AiRequestInput input;
    input.prompt = prompt;
    // Session-level task budget: when the previous turn was force-finished by the budget, this turn
    // carries it on instead of falling back to the model default
    input.promptTokenBudget = m_aiPanel->takeTaskPromptBudget();
    // Follow-ups in the same session keep the current task id so the task's daily accumulation spans answers.
    input.taskId = m_aiPanel->currentTaskId();
    input.sessionId = m_aiPanel->currentSessionId();
    // traecli session id: if present the next round uses exec resume to keep the tool trace; otherwise a new session starts.
    input.externalSessionId = m_aiPanel->currentExternalSessionId();
    // Include the existing conversation of this session: the external command backend is a new process
    // each round, so without history it cannot understand "implement it this way"
    input.history = m_aiPanel->historyForRequest();
    input.includeSelection = m_aiPanel->includeSelection();
    input.includeCurrentFile = m_aiPanel->includeCurrentFile();

    CodeEditor *editor = currentEditor();
    if (editor && !editor->filePath().isEmpty()) {
        // Editing-state pointers: tell the model what the user is talking about; tools fetch the actual text
        input.activeFile = m_projectRoot.isEmpty()
            ? editor->filePath()
            : QDir(m_projectRoot).relativeFilePath(editor->filePath());

        const QTextCursor cursor = editor->textCursor();
        input.hasSelection = cursor.hasSelection();
        if (cursor.hasSelection()) {
            input.selectionStartLine =
                editor->document()->findBlock(cursor.selectionStart()).blockNumber() + 1;
            input.selectionEndLine =
                editor->document()->findBlock(cursor.selectionEnd()).blockNumber() + 1;
            QString selected = cursor.selectedText();
            selected.replace(QChar(0x2029), QLatin1Char('\n')); // Turn the paragraph separator back into a newline
            input.selectionText = selected;
            input.selectionChars = cursor.selectionEnd() - cursor.selectionStart();
        }

        QPointer<CodeEditor> editorGuard(editor);
        input.activeFileText = [editorGuard]() -> QString {
            return editorGuard ? editorGuard->toPlainText() : QString();
        };
    }

    // Attach the in-memory index of the current project to the AI backend so the model can query
    // symbols and call relations directly.
    // QVector/QHash are implicitly shared, so building the snapshot only bumps the refcount and does
    // not copy hundreds of thousands of keyword records.
    if (m_httpProvider) {
        if (!m_projectRoot.isEmpty() && (!m_keywords.isEmpty() || !m_projectFiles.isEmpty())) {
            QSharedPointer<CodeIndexSnapshot> snapshot(new CodeIndexSnapshot);
            snapshot->root = m_projectRoot;
            snapshot->records = m_keywords;
            snapshot->files = m_projectFiles;
            snapshot->rowsByName = m_keywordRowsByName;
            snapshot->rowsByFile = m_keywordRowsByFile;
            m_httpProvider->setIndexSnapshot(snapshot);
        } else {
            m_httpProvider->setIndexSnapshot(CodeIndexSnapshotPtr());
        }
    }

    // The source divider is written only here: switching back and forth in a session leaves a single
    // entry for the net change, and switches with no question in between produce none. It must run
    // before beginExchange, because the user message written there makes sessionHasUserMessage true.
    recordAiSourceForRequest();

    m_aiPanel->beginExchange(prompt);
    m_aiPanel->setPrompt(QString()); // Clear the input box after sending, waiting for the reply
    if (m_httpProvider) {
        m_httpProvider->setSessionContext(m_aiPanel->currentSessionId(),
                                          m_aiPanel->currentToolState());
    }
    m_aiController->sendInput(input);
}

void MainWindow::cancelAiRequest()
{
    // During the login check the request has not reached AiController yet, so isRunning() is false;
    // stop must still work here
    if (!m_aiPreparing && !m_aiController->isRunning())
        return;

    m_aiPreparing = false;
    if (m_loginCheckProcess) {
        // Disconnect the callbacks first and let the process end naturally: kill closes traecli's pipes
        // early, and the lsb_release it spawned at startup then crashes with BrokenPipe.
        detachProbeProcess(m_loginCheckProcess);
        m_loginCheckProcess = nullptr;
    }
    m_aiController->cancel();
    m_aiPanel->appendNotice(tr("Canceled"));
    m_aiPanel->setRunning(false);
}

// After opening a project, show only a status-bar hint: no interruption, but the user learns that
// resumable runs exist on disk.
void MainWindow::notifyResumableRuns()
{
    if (m_projectRoot.isEmpty())
        return;
    RunStore store(m_projectRoot);
    QVector<RunRecord> records;
    if (!store.list(&records, true))
        return;
    if (records.isEmpty())
        return;
    statusBar()->showMessage(
        tr("%1 unfinished AI run(s) can be resumed from \"AI → Resume unfinished run\"")
            .arg(records.size()),
        8000);
}

void MainWindow::showResumeRuns()
{
    if (m_projectRoot.isEmpty()) {
        statusBar()->showMessage(tr("Open a project directory first"), 4000);
        return;
    }
    RunStore store(m_projectRoot);
    QVector<RunRecord> records;
    QString error;
    if (!store.list(&records, true, &error)) {
        QMessageBox::warning(this, tr("Resume unfinished run"),
                             tr("Failed to read the run record: %1").arg(error));
        return;
    }
    if (records.isEmpty()) {
        QMessageBox::information(this, tr("Resume unfinished run"),
                                 tr("There is no resumable AI run in this project."));
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Resume unfinished run"));
    dialog.resize(720, 360);
    auto *layout = new QVBoxLayout(&dialog);
    auto *tree = new QTreeWidget(&dialog);
    tree->setColumnCount(5);
    tree->setHeaderLabels(
        {tr("Updated"), tr("Status"), tr("Rounds"), tr("Suspend reason"), tr("Run")});
    tree->setRootIsDecorated(false);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    for (const RunRecord &record : records) {
        auto *item = new QTreeWidgetItem(tree);
        item->setData(0, Qt::UserRole, record.runId);
        item->setText(0, record.updatedAt.toLocalTime().toString(
                            QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        item->setText(1, record.status == QLatin1String("running") ? tr("Interrupted")
                                                                   : tr("Suspended"));
        item->setText(2, QString::number(record.round));
        QString reason = record.reason.simplified();
        if (reason.size() > 120)
            reason = reason.left(120) + QStringLiteral("…");
        item->setText(3, reason);
        item->setText(4, record.runId);
    }
    tree->setCurrentItem(tree->topLevelItem(0));
    layout->addWidget(tree);

    auto *buttons = new QDialogButtonBox(&dialog);
    QPushButton *resumeButton =
        buttons->addButton(tr("Continue"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(tree, &QTreeWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    resumeButton->setDefault(true);

    if (dialog.exec() != QDialog::Accepted)
        return;
    QTreeWidgetItem *selected = tree->currentItem();
    if (!selected)
        return;
    resumeAiRun(selected->data(0, Qt::UserRole).toString());
}

void MainWindow::resumeAiRun(const QString &runId)
{
    if (runId.isEmpty() || !m_aiPanel || !m_httpProvider)
        return;
    if (m_aiBusy || m_aiController->isRunning()) {
        statusBar()->showMessage(tr("The previous request is still running"), 4000);
        return;
    }
    if (m_projectRoot.isEmpty()) {
        statusBar()->showMessage(tr("Open a project directory first"), 4000);
        return;
    }

    RunStore store(m_projectRoot);
    RunRecord record;
    QString error;
    if (!store.load(runId, &record, &error)) {
        QMessageBox::warning(this, tr("Resume run"), tr("Failed to read the run record: %1").arg(error));
        return;
    }
    if (!RunStore::isResumableStatus(record.status)) {
        QMessageBox::information(this, tr("Resume run"), tr("This run has already finished; there is nothing to resume."));
        return;
    }

    // Backend that produced the snapshot: old snapshots (schema < 3) have no provider_id and are
    // treated as openai-compatible.
    const QString originProvider =
        record.providerId.isEmpty() ? QStringLiteral("openai") : record.providerId;
    if (originProvider != QLatin1String("openai")) {
        QMessageBox::warning(
            this, tr("Resume run"),
            tr("This run was produced by the \"%1\" backend and cannot be resumed from the"
               " snapshot. Switch back to that backend and run it again.")
                .arg(originProvider));
        return;
    }
    // With the external command backend active, resuming would switch the whole session to an API
    // model: ask for explicit consent instead of silently changing the backend just because an
    // unfinished run exists.
    if (m_aiBackend != QLatin1String("openai")) {
        const auto choice = QMessageBox::question(
            this, tr("Resume run"),
            tr("This run was produced by an API model. Continuing will switch the AI backend to"
               " \"OpenAI-compatible API\" and resume with the saved model"
               " configuration.\n\nContinue?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (choice != QMessageBox::Yes)
            return;
    }

    // Resuming relies on the tool set registered by the OpenAI-compatible backend; the external command
    // backend has no AgentLoop that can be resumed.
    // Switch session first: that silently restores the source last used by the session and may switch
    // back to the external command, so the API backend must be forced again afterwards to honour the
    // user's confirmed choice.
    showAiPanel();
    if (!record.sessionId.isEmpty())
        m_aiPanel->switchSessionById(record.sessionId);
    switchAiBackend(QStringLiteral("openai"));
    m_httpProvider->setSessionContext(m_aiPanel->currentSessionId(),
                                      m_aiPanel->currentToolState());

    // Same as a normal send: attach the in-memory index so symbols and references remain queryable after resuming.
    if (!m_projectRoot.isEmpty() && (!m_keywords.isEmpty() || !m_projectFiles.isEmpty())) {
        QSharedPointer<CodeIndexSnapshot> snapshot(new CodeIndexSnapshot);
        snapshot->root = m_projectRoot;
        snapshot->records = m_keywords;
        snapshot->files = m_projectFiles;
        snapshot->rowsByName = m_keywordRowsByName;
        snapshot->rowsByFile = m_keywordRowsByFile;
        m_httpProvider->setIndexSnapshot(snapshot);
    } else {
        m_httpProvider->setIndexSnapshot(CodeIndexSnapshotPtr());
    }

    AiRequest request;
    request.projectRoot = m_projectRoot;
    request.promptTokenBudget = m_aiPanel->takeTaskPromptBudget();
    // The provider prefers the task_id from the snapshot; old snapshots fall back to the session's current task.
    request.taskId = m_aiPanel->currentTaskId();
    m_aiPanel->appendNotice(
        tr("Resume run %1 (%2)").arg(runId.left(8), record.reason.simplified()));
    m_aiPanel->setRunning(true);
    if (!m_httpProvider->resumeRun(request, runId, &error)) {
        m_aiPanel->appendNotice(tr("Resume failed: %1").arg(error));
        m_aiPanel->setRunning(false);
    }
}

void MainWindow::setAiBusy(bool busy)
{
    if (m_aiBusy == busy)
        return;
    m_aiBusy = busy;

    // Frozen scope: menus and top navigation. The edit area stays browsable (open files, switch tabs,
    // scroll, copy, close), but every editor turns read-only; closing a tab with unsaved changes still
    // goes through the normal save prompt.
    // m_sideTabs must not be disabled as a whole: the AI panel is one of its tabs, and disabling the
    // parent would also disable the "stop" button.
    const QVector<QWidget *> widgets = {menuBar(), m_navBar};
    for (QWidget *widget : widgets) {
        if (widget)
            widget->setEnabled(!busy);
    }
    if (m_sideTabs) {
        // Tab bar and other pages stay usable: the keyword/file/search panels are browsing entry points too
        m_sideTabs->tabBar()->setEnabled(true);
        for (int i = 0; i < m_sideTabs->count(); ++i) {
            QWidget *page = m_sideTabs->widget(i);
            if (page)
                page->setEnabled(true);
        }
    }

    // Switch the whole edit area to read-only: tabs opened during the run are handled via m_aiBusy in registerEditorTab
    for (IEditor *editor : m_openEditors) {
        if (editor)
            editor->setReadOnly(busy);
    }
    updateTabCloseButtons(); // The current tab keeps its close button while read-only

    // Disabled widgets do not stop QAction/QShortcut: install an application-level filter that only
    // handles shortcuts of this window (modal dialogs are separate windows and are unaffected).
    if (busy && !m_shortcutGuard) {
        qApp->installEventFilter(this);
        m_shortcutGuard = true;
    } else if (!busy && m_shortcutGuard) {
        qApp->removeEventFilter(this);
        m_shortcutGuard = false;
    }

    if (!busy) {
        // Index freshness checks are skipped while AI runs; catch up once it ends (the check may be
        // throttled, so reset the timestamp to let it through)
        m_lastFreshnessCheckMs = 0;
        QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_aiBusy || event->type() != QEvent::ShortcutOverride)
        return QMainWindow::eventFilter(watched, event);

    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget || widget->window() != this)
        return QMainWindow::eventFilter(watched, event);

    auto *keyEvent = static_cast<QKeyEvent *>(event);
    const bool copyOrSelectAll = keyEvent->matches(QKeySequence::Copy)
                                 || keyEvent->matches(QKeySequence::SelectAll);
    // Browsing whitelist: copy, select-all and close-current-file are allowed in the AI output area,
    // the project tree and the edit area; the editors are already read-only, so these keys cannot modify files.
    const bool browseArea = (m_aiPanel && m_aiPanel->isAncestorOf(widget))
                            || (m_projectDock && m_projectDock->isAncestorOf(widget))
                            || (m_tabs && m_tabs->isAncestorOf(widget));
    if ((copyOrSelectAll || keyEvent->matches(QKeySequence::Close)) && browseArea)
        return QMainWindow::eventFilter(watched, event);

    // All other shortcuts are treated as plain keys and no longer trigger their QAction
    event->accept();
    return true;
}

void MainWindow::showAiSettings()
{
    if (!m_externalProvider)
        return;

    AiSettingsDialog dialog(m_externalProvider->config(), this);
    // The "login" button in the dialog reuses the same terminal login flow
    connect(&dialog, &AiSettingsDialog::loginRequested, this, [this](const QString &cli) {
        if (!openLoginTerminal(cli))
            QMessageBox::warning(
                this, tr("AI Sign-in"),
                tr("Could not open a terminal automatically. Run manually: %1 login").arg(QFileInfo(cli).fileName()));
    });
    if (dialog.exec() != QDialog::Accepted)
        return;

    applyAiExternalConfig(dialog.config());
}

// Apply path for the external command config: used after the "AI settings" dialog saves (the probe
// uses it too to simulate a rename).
// A changed command, path or model counts as a source change; the sandbox switch does not, it has its own writer.
void MainWindow::applyAiExternalConfig(const ExternalCommandProvider::Config &config)
{
    if (!m_externalProvider)
        return;

    ExternalCommandProvider::Config next = config;
    // The sandbox level moved to the bottom of the AI panel and is no longer edited in the settings dialog;
    // keep the panel's current value here
    next.sandboxMode = m_externalProvider->config().sandboxMode;
    m_externalProvider->setConfig(next);
    saveAiConfig(next);
    // The command may have changed, so the cached login verdict no longer applies
    m_aiLoginVerifiedCli.clear();
    updateAiSandboxOption();  // Transport/command may have changed, so update switch visibility
    updateAiCliModelOption(); // The model can change here too; keep the panel in sync on return
    statusBar()->showMessage(tr("AI settings saved"), 4000);
}

OpenAiCompatProvider::Config MainWindow::loadHttpAiConfig() const
{
    return AiSettingsController().loadHttpConfig();
}

void MainWindow::saveHttpAiConfig(const OpenAiCompatProvider::Config &config) const
{
    AiSettingsController().saveHttpConfig(config);
}

void MainWindow::showAiHttpSettings()
{
    if (!m_httpProvider)
        return;

    AiHttpSettingsDialog dialog(m_aiModels.profiles(), m_aiModels.currentIndex(),
                                loadHttpAiConfig(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_aiModels.setProfiles(dialog.profiles(), dialog.currentIndex());
    m_aiModels.save();

    const OpenAiCompatProvider::Config config = dialog.config();
    m_httpProvider->setConfig(config);
    saveHttpAiConfig(config);
    refreshAiModelCombo();
    switchAiBackend(QStringLiteral("openai"));
    statusBar()->showMessage(tr("AI model settings saved"), 4000);
}

void MainWindow::applyAiModel(int index, const QString &modelOverride)
{
    if (!m_httpProvider)
        return;
    const QVector<AiModelProfile> &profiles = m_aiModels.profiles();
    if (index < 0 || index >= profiles.size())
        return;

    // Behavior options such as timeout, retries and system prompt are shared by all models; connection
    // details come from the selected model
    OpenAiCompatProvider::Config config = loadHttpAiConfig();
    const AiModelProfile &profile = profiles.at(index);
    // Session restore may activate a model other than this profile's default; profile.model is not rewritten
    QString model = modelOverride.trimmed();
    if (model.isEmpty())
        model = profile.model;
    config.baseUrl = profile.baseUrl;
    config.apiKey = profile.apiKey;
    config.model = model;
    config.tlsPinHost = profile.tlsPinHost;
    config.tlsPins = profile.tlsPins;
    config.contextTokens = profile.contextTokensFor(model);
    config.tokenizer = profile.tokenizerFor(model);
    config.maxToolRounds = profile.maxToolRounds;
    config.maxPromptTokens = profile.maxPromptTokens;
    m_httpProvider->setConfig(config);
}

void MainWindow::handleAiContextOverflow(int estimatedTokens, int configuredTokens)
{
    const int profileIndex = m_aiModels.currentIndex();
    QVector<AiModelProfile> profiles = m_aiModels.profiles();
    if (profileIndex < 0 || profileIndex >= profiles.size())
        return;
    // Session restore may activate a model other than the profile default: overflow detection and window
    // adjustment must target the model actually in use
    QString model = profiles.at(profileIndex).model.trimmed();
    if (m_httpProvider && profileIndex == m_aiModels.currentIndex()) {
        const QString active = m_httpProvider->config().model.trimmed();
        if (!active.isEmpty())
            model = active;
    }
    if (model.isEmpty() || estimatedTokens <= 0)
        return;

    // The estimate only serves as an order of magnitude: keep a 20% margin and round down to 4K so the
    // request does not sit right at the window edge again
    const int suggested = qMax(4096, (estimatedTokens * 8 / 10) / 4096 * 4096);
    if (suggested >= configuredTokens
        || profiles.at(profileIndex).contextTokensFor(model) <= suggested)
        return;

    const QString key = profiles.at(profileIndex).baseUrl + QLatin1Char('|') + model
        + QLatin1Char('|') + QString::number(configuredTokens);
    if (m_contextOverflowPrompted.contains(key))
        return; // Ask only once per combination: no repeated interruption after the user declines
    m_contextOverflowPrompted.insert(key);

    QMessageBox box(QMessageBox::Question, tr("The context window may be set too large"),
                    tr("The server reported that the context exceeds the window, but the configured"
                       " window is %1 tokens and this request is locally estimated at about %2"
                       " tokens.\n\nChange the context window of \"%3\" to %4 tokens?\n\nThis only affects"
                       " that model; you can still adjust it later in \"AI Model Settings\".")
                        .arg(configuredTokens)
                        .arg(estimatedTokens)
                        .arg(model)
                        .arg(suggested),
                    QMessageBox::Yes | QMessageBox::No, this);
    box.setDefaultButton(QMessageBox::No);
    box.button(QMessageBox::Yes)->setText(tr("Adjust window"));
    box.button(QMessageBox::No)->setText(tr("Keep as is"));
    if (box.exec() != QMessageBox::Yes)
        return;

    AiModelCaps caps = profiles.at(profileIndex).modelCaps.value(model);
    caps.contextTokens = suggested;
    profiles[profileIndex].modelCaps.insert(model, caps);
    m_aiModels.setProfiles(profiles, profileIndex);
    m_aiModels.save();
    applyAiModel(profileIndex, model);
    statusBar()->showMessage(
        tr("Set the context window of \"%1\" to %2 tokens").arg(model).arg(suggested), 6000);
}

void MainWindow::refreshAiModelCombo()
{
    if (!m_aiPanel)
        return;

    // Two-level selection: the first level is the "AI backend" (TRAE CLI plus each API profile), the
    // second is the models probed under the current profile, so a long model list is not flattened.
    QStringList backendNames;
    const QVector<AiModelProfile> &profiles = m_aiModels.profiles();
    for (const AiModelProfile &profile : profiles)
        backendNames.append(profile.displayName().isEmpty() ? tr("Unnamed model")
                                                            : profile.displayName());

    const int currentIndex = m_aiModels.currentIndex();
    const int currentRow =
        (currentIndex >= 0 && currentIndex < profiles.size()) ? currentIndex + 1 : 0;
    m_aiPanel->setModels(backendNames,
                         m_aiBackend == QLatin1String("openai") ? currentRow : 0);

    const AiModelProfile profile =
        (currentIndex >= 0 && currentIndex < profiles.size()) ? profiles.at(currentIndex)
                                                             : AiModelProfile();
    QStringList models = profile.models;
    // Session restore may use a model other than the profile default: trust the backend's actual config
    QString active = profile.model.trimmed();
    if (m_httpProvider && m_aiBackend == QLatin1String("openai")) {
        const QString configured = m_httpProvider->config().model.trimmed();
        if (!configured.isEmpty())
            active = configured;
    }
    if (active.isEmpty())
        active = models.value(0);
    if (!active.isEmpty() && !models.contains(active))
        models.prepend(active);
    m_aiPanel->setHttpModels(models, active);
}

namespace {
MainWindow::AiSourceSwitchPrompt g_aiSourceSwitchPromptForTest;
}

bool aiSourceSwitchNeedsConfirm(bool sessionHasUserMessage, bool confirmEnabled)
{
    // Do not interrupt a fresh session that has not sent a request yet; once the user turns the
    // reminder off, stop prompting
    return sessionHasUserMessage && confirmEnabled;
}

void MainWindow::setAiSourceSwitchPromptForTest(AiSourceSwitchPrompt prompt)
{
    g_aiSourceSwitchPromptForTest = std::move(prompt);
}

// Compute the source label for a given profile and model: only "profile display name + model id",
// deliberately without baseUrl or apiKey -- session files live in the project directory and may get committed.
QString MainWindow::aiSourceLabelForProfile(int profileIndex, const QString &modelOverride) const
{
    const QVector<AiModelProfile> &profiles = m_aiModels.profiles();
    AiModelProfile profile;
    if (profileIndex >= 0 && profileIndex < profiles.size())
        profile = profiles.at(profileIndex);

    const QString name = profile.displayName().trimmed();
    QString model = modelOverride.trimmed();
    // When not given explicitly, use the model the backend actually has in effect (session restore may override the default)
    if (model.isEmpty() && profileIndex == m_aiModels.currentIndex() && m_httpProvider)
        model = m_httpProvider->config().model.trimmed();
    if (model.isEmpty())
        model = profile.model.trimmed();
    if (name.isEmpty())
        return model.isEmpty() ? tr("API model") : tr("API model · %1").arg(model);
    if (model.isEmpty() || model == name)
        return tr("API model · %1").arg(name);
    return tr("API model · %1 · %2").arg(name, model);
}

QString MainWindow::aiSourceLabelForExternal(const QString &modelOverride) const
{
    const ExternalCommandProvider::Config config =
        m_externalProvider ? m_externalProvider->config() : ExternalCommandProvider::Config();
    // The program name is part of the label: renaming the external command also counts as a source
    // change, otherwise an answer cannot be traced back to the program that produced it.
    // Only the executable's base name is used, without the directory -- session files live in the
    // project directory and the path would leak the local layout.
    const QString program = config.command.trimmed().section(QLatin1Char(' '), 0, 0,
                                                             QString::SectionSkipEmpty);
    QString executable = QFileInfo(program).completeBaseName();
    if (executable.isEmpty())
        executable = QFileInfo(program).fileName();

    QString label;
    if (executable.isEmpty())
        label = tr("External command (not configured)");
    else if (executable.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0)
        label = tr("TRAE CLI");
    else
        label = tr("External command · %1").arg(executable);

    QString cliModel = modelOverride.trimmed();
    if (cliModel.isEmpty())
        cliModel = config.model.trimmed();
    if (!cliModel.isEmpty())
        label += QStringLiteral(" · ") + cliModel;
    return label;
}

// Source label currently in effect
QString MainWindow::aiSourceLabel() const
{
    if (m_aiBackend == QLatin1String("openai"))
        return aiSourceLabelForProfile(m_aiModels.currentIndex(), QString());
    return aiSourceLabelForExternal(QString());
}

// Confirm before switching sources once this session has sent a request; if the user cancels, the
// caller must roll the combo box back.
// "New session and switch" leaves the context in the old session, which starts clean with the new source.
bool MainWindow::confirmAiSourceSwitch(const QString &targetLabel)
{
    if (!m_aiPanel)
        return true;

    const bool confirmEnabled =
        QSettings().value(QStringLiteral("ai/confirmSourceSwitch"), true).toBool();
    if (!aiSourceSwitchNeedsConfirm(m_aiPanel->sessionHasUserMessage(), confirmEnabled))
        return true;

    const QString from = aiSourceLabel();
    if (targetLabel == from)
        return true; // Selected the current source again: nothing changed, no need to interrupt

    AiSourceSwitchChoice choice = AiSourceSwitchChoice::Switch;
    if (g_aiSourceSwitchPromptForTest) {
        choice = g_aiSourceSwitchPromptForTest(from, targetLabel);
    } else {
        QMessageBox box(this);
        box.setWindowTitle(tr("Switch AI backend"));
        box.setIcon(QMessageBox::Question);
        box.setText(tr("This session has already sent requests. After switching, subsequent requests in"
                       " this session will use the new AI backend or model; accumulated tool state and"
                       " cost statistics may no longer match."));
        box.setInformativeText(tr("From: %1; to: %2").arg(from, targetLabel));
        QPushButton *switchButton = box.addButton(tr("Switch"), QMessageBox::AcceptRole);
        QPushButton *newSessionButton = box.addButton(tr("New session and switch"), QMessageBox::ActionRole);
        box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        auto *dontAsk = new QCheckBox(tr("Don't ask again"), &box);
        box.setCheckBox(dontAsk);
        box.exec();

        if (box.clickedButton() == switchButton)
            choice = AiSourceSwitchChoice::Switch;
        else if (box.clickedButton() == newSessionButton)
            choice = AiSourceSwitchChoice::NewSession;
        else
            choice = AiSourceSwitchChoice::Cancel;
        // Keep the reminder on cancel; only a real switch remembers "do not ask again"
        if (choice != AiSourceSwitchChoice::Cancel && dontAsk->isChecked())
            QSettings().setValue(QStringLiteral("ai/confirmSourceSwitch"), false);
    }

    if (choice == AiSourceSwitchChoice::Cancel)
        return false;
    if (choice == AiSourceSwitchChoice::NewSession)
        m_aiPanel->newSession();
    return true;
}

// Leave a source divider in the session, answering "which model wrote this code".
// Decided only when a request is sent: compare the source actually used by the last request with the
// source of this one, so switching back and forth and ending on the original source yields no entry.
void MainWindow::recordAiSourceForRequest()
{
    if (!m_aiPanel)
        return;
    // Record the model actually used this turn so switching back to this session can restore it
    captureSessionAiSource();
    // This turn does not go through traecli: the session's old external session is missing this turn's
    // context, and switching back to external later cannot rescue it, so clear it and rebuild next time.
    if (m_aiBackend != QLatin1String("external"))
        m_aiPanel->setCurrentExternalSessionId(QString());
    const QString now = aiSourceLabel();
    if (now.isEmpty())
        return;
    if (!m_aiPanel->sessionHasUserMessage()) {
        // First question of this session: without a divider there is no way to trace which model wrote the whole answer
        m_aiPanel->appendNotice(tr("AI backend: %1").arg(now));
    } else if (!m_lastAiSourceLabel.isEmpty() && m_lastAiSourceLabel != now) {
        m_aiPanel->appendNotice(tr("AI backend switched: %1 → %2").arg(m_lastAiSourceLabel, now),
                                QStringLiteral("source-switch"));
    }
    m_lastAiSourceLabel = now;
}

// Record the model actually used by the current session (called before sending a request).
void MainWindow::captureSessionAiSource()
{
    if (!m_aiPanel)
        return;
    if (m_aiBackend == QLatin1String("openai")) {
        const AiModelProfile profile = m_aiModels.current();
        const QString model =
            m_httpProvider ? m_httpProvider->config().model.trimmed() : profile.model.trimmed();
        m_aiPanel->setCurrentAiSource(QStringLiteral("openai"), profile.id, model);
        return;
    }
    const QString model =
        m_externalProvider ? m_externalProvider->config().model.trimmed() : QString();
    m_aiPanel->setCurrentAiSource(QStringLiteral("external"), QString(), model);
}

// Switching back to a session silently restores the model it last used: no confirmation, no source
// divider, no change to the global default.
// If the old session has no record, or the recorded API profile was deleted, the current choice stays.
void MainWindow::restoreSessionAiSource(const QString &sessionId)
{
    if (!m_aiPanel || m_aiPreparing || m_aiController->isRunning())
        return;
    // An async switch may sit between the signal and the current session: restore only the session the signal refers to
    if (!sessionId.isEmpty() && sessionId != m_aiPanel->currentSessionId())
        return;

    const QString backend = m_aiPanel->currentAiBackend();
    if (backend != QLatin1String("openai") && backend != QLatin1String("external"))
        return; // Old session has no model record: keep the current choice

    if (backend == QLatin1String("openai")) {
        const QString profileId = m_aiPanel->currentAiProfileId();
        const QString model = m_aiPanel->currentAiModel();
        const QVector<AiModelProfile> &profiles = m_aiModels.profiles();
        int index = -1;
        for (int i = 0; i < profiles.size(); ++i) {
            if (!profileId.isEmpty() && profiles.at(i).id == profileId) {
                index = i;
                break;
            }
        }
        if (index < 0)
            return; // Profile was deleted: keep the current model instead of silently switching to a wrong one
        // Change only this run's current config; do not write ai/currentModel or alter profile.model
        m_aiModels.setCurrentIndex(index);
        applyAiModel(index, model);
        m_aiBackend = QStringLiteral("openai");
    } else {
        applyAiTraecliModelQuiet(m_aiPanel->currentAiModel());
        m_aiBackend = QStringLiteral("external");
    }
    applyAiBackend();
    // This session's last request already used this source: the next question must not add another 「已切换 AI 后端」 line
    m_lastAiSourceLabel = aiSourceLabel();
}

void MainWindow::switchAiModel(int row)
{
    // The first combo item (0) is the TRAE CLI external command backend
    if (row <= 0) {
        switchAiBackend(QStringLiteral("external"));
        return;
    }
    const int profileIndex = row - 1;
    if (profileIndex < 0 || profileIndex >= m_aiModels.profiles().size())
        return;

    m_aiModels.setCurrentIndex(profileIndex);
    m_aiModels.save();

    applyAiModel(m_aiModels.currentIndex());
    switchAiBackend(QStringLiteral("openai"));
    // switchAiBackend returns immediately when the backend is already active: sync the second combo manually
    refreshAiModelCombo();

    const AiModelProfile profile = m_aiModels.current();
    statusBar()->showMessage(tr("Switched AI backend: %1").arg(profile.displayName()), 4000);
}

// Second combo: switch the concrete model within the same profile, writing it back to that profile's model field
void MainWindow::switchAiHttpModel(const QString &model)
{
    const int profileIndex = m_aiModels.currentIndex();
    const QVector<AiModelProfile> &profiles = m_aiModels.profiles();
    if (profileIndex < 0 || profileIndex >= profiles.size())
        return;
    if (model.isEmpty() || model == profiles.at(profileIndex).model.trimmed())
        return;

    QVector<AiModelProfile> updated = profiles;
    updated[profileIndex].model = model;
    m_aiModels.setProfiles(updated, profileIndex);
    m_aiModels.save();

    applyAiModel(profileIndex);
    switchAiBackend(QStringLiteral("openai"));
    refreshAiModelCombo();

    const AiModelProfile profile = m_aiModels.current();
    statusBar()->showMessage(
        tr("Switched model: %1").arg(QStringLiteral("%1 · %2").arg(profile.displayName(), model)),
        4000);
}

void MainWindow::switchAiBackend(const QString &id)
{
    if (m_aiBackend == id)
        return;
    m_aiBackend = id;
    QSettings settings;
    settings.setValue(QStringLiteral("ai/backend"), id);
    applyAiBackend();
    statusBar()->showMessage(id == QLatin1String("openai")
                                 ? tr("AI backend switched to: API model")
                                 : tr("AI backend switched to: TRAE CLI"),
                             4000);
}

void MainWindow::applyAiBackend()
{
    QSettings settings;
    QString id = m_aiBackend.isEmpty()
                     ? settings.value(QStringLiteral("ai/backend"), QStringLiteral("external")).toString()
                     : m_aiBackend;
    if (id != QLatin1String("openai"))
        id = QStringLiteral("external");
    m_aiBackend = id;

    m_aiController->setBackend(id);
    if (m_aiBackendHttpAction)
        m_aiBackendHttpAction->setChecked(id == QLatin1String("openai"));
    if (m_aiBackendExternalAction)
        m_aiBackendExternalAction->setChecked(id != QLatin1String("openai"));
    refreshAiModelCombo();
    // The settings button in the panel dispatches by backend: TRAE CLI settings / API model management
    m_aiPanel->setBackendSettingsTarget(m_aiBackend == QLatin1String("openai"));
    updateAiSandboxOption();
    updateAiCliModelOption();
}

// The sandbox switch only makes sense for "external command + traecli event stream"; hidden otherwise
void MainWindow::updateAiSandboxOption()
{
    if (!m_aiPanel || !m_externalProvider)
        return;

    const ExternalCommandProvider::Config config = m_externalProvider->config();
    const bool traecli =
        config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0;
    const bool visible = m_aiBackend != QLatin1String("openai") && traecli;
    m_aiPanel->setSandboxOption(
        ExternalCommandProvider::Config::sandboxModeName(config.sandboxMode), visible);
}

// A read-only probe process (login status / models) must not be killed: during startup traecli probes
// the distribution with lsb_release -a, and killing the parent closes the child's output pipe first;
// when lsb_release writes to stderr it raises BrokenPipeError and Ubuntu apport pops up a
// "lsb_release has stopped" dialog.
// Disconnect the callbacks and detach the child so the probe finishes and deletes itself.
void MainWindow::detachProbeProcess(QProcess *process)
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

// Built-in TRAE CLI models: shown only for "external command + traecli event stream".
// Candidates come from `traecli models` and are cached per executable path; when reading fails, manual
// input is still allowed.
void MainWindow::updateAiCliModelOption()
{
    if (!m_aiPanel || !m_externalProvider)
        return;

    const ExternalCommandProvider::Config config = m_externalProvider->config();
    const bool traecli =
        config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0;
    const QString program = config.command.trimmed().section(QLatin1Char(' '), 0, 0,
                                                            QString::SectionSkipEmpty);
    const bool traecliProgram =
        QFileInfo(program).fileName().contains(QStringLiteral("traecli"), Qt::CaseInsensitive);
    const bool visible = m_aiBackend != QLatin1String("openai") && traecli && traecliProgram;
    m_aiPanel->setTraecliModelVisible(visible);
    if (!visible)
        return;

    QString cli = QStandardPaths::findExecutable(program);
    if (cli.isEmpty()) {
        const QString fallback =
            QDir(QDir::homePath()).filePath(QStringLiteral(".local/bin/") + program);
        if (QFileInfo::exists(fallback))
            cli = fallback;
    }
    if (cli.isEmpty()) {
        m_aiPanel->setTraecliModels({}, config.model);
        return;
    }

    if (m_traecliModelsFor != cli && !m_traecliModelsProcess) {
        // Read asynchronously: this used to be a stack QProcess with waitForFinished(3000), and on
        // timeout the destructor killed traecli, which is exactly the BrokenPipe source mentioned above.
        auto *process = new QProcess(this);
        m_traecliModelsProcess = process;
        connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, process, cli](int exitCode, QProcess::ExitStatus status) {
                    if (m_traecliModelsProcess != process)
                        return;
                    m_traecliModelsProcess = nullptr;
                    process->deleteLater();
                    if (status != QProcess::NormalExit || exitCode != 0)
                        return;
                    m_traecliModels.clear();
                    const QStringList lines =
                        QString::fromUtf8(process->readAllStandardOutput())
                            .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                    for (const QString &line : lines) {
                        const QString name = line.trimmed();
                        if (!name.isEmpty())
                            m_traecliModels.append(name);
                    }
                    m_traecliModelsFor = cli;
                    if (m_aiPanel && m_externalProvider)
                        m_aiPanel->setTraecliModels(m_traecliModels,
                                                    m_externalProvider->config().model);
                });
        connect(process, &QProcess::errorOccurred, this,
                [this, process](QProcess::ProcessError) {
                    if (m_traecliModelsProcess != process)
                        return;
                    m_traecliModelsProcess = nullptr;
                    process->deleteLater();
                });
        process->start(cli, {QStringLiteral("models")});
    }
    m_aiPanel->setTraecliModels(m_traecliModels, config.model);
}

void MainWindow::applyAiTraecliModel(const QString &model)
{
    if (!m_externalProvider)
        return;

    ExternalCommandProvider::Config config = m_externalProvider->config();
    if (config.model == model)
        return;

    config.model = model;
    m_externalProvider->setConfig(config);
    saveAiConfig(config);
    statusBar()->showMessage(model.isEmpty() ? tr("TRAE CLI model: default")
                                             : tr("TRAE CLI model: %1").arg(model),
                             4000);
}

void MainWindow::applyAiTraecliModelQuiet(const QString &model)
{
    if (!m_externalProvider)
        return;
    ExternalCommandProvider::Config config = m_externalProvider->config();
    if (config.model == model)
        return;
    // Change the in-memory config only and skip saveAiConfig: session restore must not overwrite the global default model
    config.model = model;
    m_externalProvider->setConfig(config);
}

void MainWindow::applyAiSandboxMode(const QString &mode)
{
    if (!m_externalProvider)
        return;

    ExternalCommandProvider::Config config = m_externalProvider->config();
    const auto next = ExternalCommandProvider::Config::sandboxModeFromName(mode);
    if (config.sandboxMode == next)
        return;

    config.sandboxMode = next;
    m_externalProvider->setConfig(config);
    saveAiConfig(config);
    switch (next) {
    case ExternalCommandProvider::Config::SandboxMode::ReadOnly:
        statusBar()->showMessage(tr("traecli permission: read-only"), 4000);
        break;
    case ExternalCommandProvider::Config::SandboxMode::DangerFullAccess:
        statusBar()->showMessage(tr("traecli permission: full access (can read and modify files outside the project)"), 4000);
        break;
    default:
        statusBar()->showMessage(tr("traecli permission: workspace writable"), 4000);
        break;
    }
}

CodeEditor *MainWindow::openEditorFor(const QString &absolute) const
{
    if (!m_tabs)
        return nullptr;
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto *candidate = qobject_cast<CodeEditor *>(m_tabs->widget(i));
        if (candidate && candidate->filePath() == absolute)
            return candidate;
    }
    return nullptr;
}

QString MainWindow::readFileContent(const QString &absolute) const
{
    // Prefer the editor content for open files so unsaved edits are not missed
    if (CodeEditor *editor = openEditorFor(absolute))
        return editor->toPlainText();

    QFile file(absolute);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

bool MainWindow::applyContentToFile(const QString &absolute, const QString &content, QString *error,
                                    bool saveImmediately)
{
    // Indexing must distinguish "new" from "rewritten": a new file was not in the index or file list
    // before, so reindexFile's "refresh indexed files only" gate skips it and a file the AI just
    // created stays invisible to search_text / index tools (with index_stale still false).
    const bool existedBefore = QFileInfo::exists(absolute);

    CodeEditor *editor = openEditorFor(absolute);
    // An already open tab does not steal focus from the file the user is viewing; only a tab opened by
    // this write is switched to
    const bool alreadyOpen = editor != nullptr;
    // When the write must hit disk right away, open the tab first so the undo stack keeps the whole
    // replacement as one step
    if (!editor && saveImmediately)
        editor = qobject_cast<CodeEditor *>(editorFor(absolute));

    if (editor) {
        // A failed save must restore the buffer: otherwise the whole replacement stays in the document
        // marked modified, dirtyChecker keeps believing there are unsaved edits, and every later
        // apply_patch / commit_edits / run_build is blocked for good.
        const QString previousText = editor->toPlainText();
        const bool wasModified = editor->document()->isModified();

        // Consistent with "code cleanup": the whole replacement is one undoable edit block, restorable with Ctrl+Z
        QTextCursor edit(editor->document());
        edit.beginEditBlock();
        edit.select(QTextCursor::Document);
        edit.insertText(content);
        edit.endEditBlock();
        if (!alreadyOpen)
            m_tabs->setCurrentWidget(editor);

        if (saveImmediately) {
            if (!editor->saveFile(error)) {
                QTextCursor rollback(editor->document());
                rollback.beginEditBlock();
                rollback.select(QTextCursor::Document);
                rollback.insertText(previousText);
                rollback.endEditBlock();
                editor->document()->setModified(wasModified);
                return false;
            }
        } else {
            editor->document()->setModified(true);
        }
    } else {
        // QFile does not create missing parent directories: create them first when writing a nested new file
        const QString parentDir = QFileInfo(absolute).absolutePath();
        if (!QDir().mkpath(parentDir)) {
            if (error)
                *error = tr("Cannot create directory: %1").arg(parentDir);
            return false;
        }
        // Read encoding/line-ending metadata only when the target already exists; a new file (including
        // one restored after a deletion) has no format to inherit and is written as UTF-8 with LF. A
        // forced open(ReadOnly) here would fail outright when the file is absent, which would break both
        // AI file creation and rollback of a deletion.
        DecodedTextFile meta;
        if (existedBefore) {
            QFile file(absolute);
            if (!file.open(QIODevice::ReadOnly)) {
                if (error)
                    *error = tr("Cannot read file: %1 (%2)").arg(absolute, file.errorString());
                return false;
            }
            meta = decodeTextFile(file.readAll());
        }
        if (!safeWriteFile(absolute, encodeTextFile(content, meta), error))
            return false;
    }

    if (!m_projectRoot.isEmpty())
        reindexFile(absolute, /*persist=*/true, /*force=*/!existedBefore);
    return true;
}

// Command allow list: shows this project's approved entries (session + permanent) and lets the user
// remove or clear them one by one.
// Management only, it never approves anything; auto-approval is still decided by the checkbox in the
// confirmation dialog.
void MainWindow::showCommandAllowList()
{
    if (m_projectRoot.isEmpty()) {
        QMessageBox::information(this, tr("Command allow list"),
                                 tr("Open a project directory first: the allow list is stored per project, and no"
                                    " command is allowed automatically while no project is open."));
        return;
    }
    CommandAllowListDialog dialog(m_commandAllowList, this);
    dialog.exec();
}

// One-click verification: detect the build directory, then run `cmake --build` and
// `ctest --output-on-failure` in turn, streaming output into the dialog. Tests are skipped after a
// compile failure to avoid wasting time on broken code.
void MainWindow::runVerification()
{
    if (m_projectRoot.isEmpty()) {
        QMessageBox::information(this, tr("Verify changes"),
                                 tr("Open a project directory first."));
        return;
    }
    const BuildProbeResult probe = probeBuildDirectory(m_projectRoot);
    if (probe.buildDir.isEmpty()) {
        QMessageBox::information(
            this, tr("Verify changes"),
            probe.hasCMakeLists
                ? tr("No CMake build directory was found. Configure it once first, for example:\ncmake"
                     " -B build")
                : tr("The current project is not a CMake project, so it cannot be built or tested yet."));
        return;
    }

    m_verifyCommands.clear();
    m_verifyCommands.append(buildArguments(probe, QString()));
    m_verifyCommands.append(testArguments(QString()));
    m_verifyWorkDirs = QStringList{m_projectRoot, probe.buildDir};
    m_verifyIndex = 0;
    m_verifyFailed = false;

    if (!m_verifyDialog) {
        m_verifyDialog = new QDialog(this);
        m_verifyDialog->setWindowTitle(tr("Verify changes"));
        m_verifyDialog->resize(820, 520);
        auto *layout = new QVBoxLayout(m_verifyDialog);
        m_verifyLog = new QPlainTextEdit(m_verifyDialog);
        m_verifyLog->setReadOnly(true);
        m_verifyLog->setLineWrapMode(QPlainTextEdit::NoWrap);
        QFont mono = m_verifyLog->font();
        mono.setFamily(QStringLiteral("monospace"));
        mono.setStyleHint(QFont::TypeWriter);
        m_verifyLog->setFont(mono);
        layout->addWidget(m_verifyLog);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, m_verifyDialog);
        // Close means stop: a build may run for a long time, so the button must be able to interrupt it
        connect(buttons, &QDialogButtonBox::rejected, this, [this]() {
            if (m_verifyProcess) {
                m_verifyProcess->kill();
                m_verifyProcess = nullptr;
            }
            m_verifyCommands.clear();
            m_verifyDialog->hide();
        });
        layout->addWidget(buttons);
    }
    m_verifyLog->clear();
    m_verifyDialog->show();
    m_verifyDialog->raise();
    m_verifyDialog->activateWindow();
    startNextVerificationStep();
}

void MainWindow::startNextVerificationStep()
{
    if (m_verifyIndex >= m_verifyCommands.size()) {
        m_verifyLog->appendPlainText(m_verifyFailed ? tr("\n== Verification failed ==")
                                                    : tr("\n== Verification passed =="));
        statusBar()->showMessage(m_verifyFailed ? tr("Verification failed") : tr("Verification passed"), 8000);
        m_verifyProcess = nullptr;
        return;
    }

    const QStringList argv = m_verifyCommands.at(m_verifyIndex);
    const QString workDir = m_verifyWorkDirs.at(m_verifyIndex);
    m_verifyLog->appendPlainText(
        tr("\n$ %1    (working directory: %2)").arg(joinCommandLine(argv), workDir));

    auto *process = new QProcess(this);
    m_verifyProcess = process;
    process->setWorkingDirectory(workDir);
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::readyRead, this, [this, process]() {
        const QString text = QString::fromLocal8Bit(process->readAll());
        m_verifyLog->moveCursor(QTextCursor::End);
        m_verifyLog->insertPlainText(text);
        m_verifyLog->moveCursor(QTextCursor::End);
        m_verifyLog->ensureCursorVisible();
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process](int exitCode, QProcess::ExitStatus status) {
        process->deleteLater();
        if (m_verifyProcess == process)
            m_verifyProcess = nullptr;
        const bool ok = status == QProcess::NormalExit && exitCode == 0;
        m_verifyLog->appendPlainText(
            ok ? tr("== Exit code 0 ==") : tr("== Failed (exit code %1) ==").arg(exitCode));
        if (!ok)
            m_verifyFailed = true;
        ++m_verifyIndex;
        // Skip the tests once the build fails
        if (!ok && m_verifyIndex == 1)
            m_verifyIndex = m_verifyCommands.size();
        startNextVerificationStep();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        m_verifyLog->appendPlainText(tr("== Cannot start: %1 ==").arg(process->errorString()));
        m_verifyFailed = true;
        process->deleteLater();
        if (m_verifyProcess == process)
            m_verifyProcess = nullptr;
        m_verifyIndex = m_verifyCommands.size();
        startNextVerificationStep();
    });
    process->start(argv.first(), argv.mid(1));
}

void MainWindow::showAiHistory()
{
    AiHistoryDialog dialog(&m_editHistory, m_projectRoot, this);
    const int result = dialog.exec();
    updateAiActionsState(); // The dialog may have cleared the whole history
    if (result != QDialog::Accepted)
        return;

    // The user chose to delete a file created by the AI
    if (!dialog.deleteRequestedPath().isEmpty()) {
        deleteAiCreatedFile(dialog.deleteRequestedPath());
        updateAiActionsState();
        return;
    }

    // Rollback logic (including multi-file group rollback and history recording) is handled by AiController
    m_aiController->rollbackRecords(dialog.selectedRecordIds());
}

// Workspace-level checkpoints: created automatically before each AI request; list them newest first
// here and allow one-click rollback.
// A safety snapshot of the current state is taken first, so a mistaken rollback can be undone.
void MainWindow::showWorkspaceCheckpoints()
{
    WorkspaceCheckpoint store(m_projectRoot);
    if (!store.isAvailable()) {
        QMessageBox::information(this, tr("Roll back to checkpoint"),
                                 tr("The current project directory is unavailable; workspace checkpoints cannot be"
                                    " used."));
        return;
    }

    QString error;
    const QVector<WorkspaceCheckpoint::Entry> entries = store.list(&error);
    if (entries.isEmpty()) {
        QMessageBox::information(
            this, tr("Roll back to checkpoint"),
            error.isEmpty() ? tr("No workspace checkpoints yet.\nOne is created automatically before each AI"
                                 " request.")
                            : tr("Failed to read checkpoints:\n%1").arg(error));
        return;
    }

    // Entries are stored ascending by creation time; display them in reverse, newest first
    QStringList labels;
    QVector<WorkspaceCheckpoint::Entry> ordered;
    for (auto it = entries.crbegin(); it != entries.crend(); ++it) {
        ordered.append(*it);
        labels << tr("%1  %2  %3")
                      .arg(it->created.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), it->id,
                           it->label);
    }

    // There may be many checkpoints: use a scrollable multi-line list instead of a combo box that shows one row
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Roll back to checkpoint"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *hint = new QLabel(
        tr("Choose a checkpoint to roll back to:\nA safety snapshot of the current workspace"
           " is created first."), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *list = new QListWidget(&dialog);
    list->setAlternatingRowColors(true);
    list->setUniformItemSizes(true);
    list->setWordWrap(true);
    list->addItems(labels);
    list->setCurrentRow(0);
    list->setMinimumSize(620, 340);
    layout->addWidget(list, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return;
    const int index = list->currentRow();
    if (index < 0 || index >= ordered.size())
        return;
    restoreWorkspaceCheckpoint(ordered.at(index).id, false);
}

// Shared by the chat-area and menu entry points: when truncateConversation is true the conversation is
// cut back to that request, keeping only the question and dropping the following answer/notice/trace,
// so the chat does not keep claiming changes after the files were rolled back.
void MainWindow::restoreWorkspaceCheckpoint(const QString &id, bool truncateConversation)
{
    if (id.isEmpty())
        return;
    WorkspaceCheckpoint store(m_projectRoot);
    if (!store.isAvailable()) {
        QMessageBox::information(this, tr("Roll back to checkpoint"),
                                 tr("The current project directory is unavailable; workspace checkpoints cannot be"
                                    " used."));
        return;
    }

    QString error;
    const QVector<WorkspaceCheckpoint::Entry> entries = store.list(&error);
    QString label;
    bool found = false;
    for (const WorkspaceCheckpoint::Entry &entry : entries) {
        if (entry.id == id) {
            label = entry.label;
            found = true;
            break;
        }
    }
    if (!found) {
        // The checkpoint may have been cleaned up (e.g. the hidden ref was deleted manually): warn clearly and do not restore
        QMessageBox::warning(this, tr("Roll back to checkpoint"),
                             tr("Checkpoint %1 no longer exists; cannot roll back.").arg(id));
        return;
    }

    QString question =
        truncateConversation
            ? tr("Restore the workspace to checkpoint %1 (%2) and truncate the chat history to"
                 " this request (keep the question and remove the answers after it).\n\nUnsaved"
                 " editor changes are not saved automatically; clean tabs will be reloaded after"
                 " the rollback.\nContinue?")
                  .arg(id, label)
            : tr("The workspace will be restored to checkpoint %1 (%2).\n\nUnsaved editor changes"
                 " are not saved automatically; clean tabs that are open will be reloaded after"
                 " the rollback.\nContinue?")
                  .arg(id, label);
    if (!WorkspaceCheckpoint::isGitRepository(m_projectRoot)) {
        question += tr("\n\nFor non-git projects, rolling back deletes files created after the snapshot"
                       " (excluded directories such as .handhammer, build directories and node_modules"
                       " are unaffected).");
    }
    const auto answer = QMessageBox::warning(this, tr("Confirm rollback"), question,
                                             QMessageBox::Yes | QMessageBox::No,
                                             QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const QString safetyId = store.create(tr("Pre-rollback safety snapshot"), &error);
    if (safetyId.isEmpty()) {
        QMessageBox::warning(this, tr("Roll back to checkpoint"),
                             tr("Failed to create the pre-rollback safety snapshot; rollback canceled:\n%1").arg(error));
        return;
    }

    if (!store.restore(id, &error)) {
        QMessageBox::warning(
            this, tr("Roll back to checkpoint"),
            tr("Rollback failed (pre-rollback safety snapshot %1 was kept):\n%2").arg(safetyId, error));
        return;
    }

    // Disk content changed: reload clean tabs so a later save does not overwrite the rollback result.
    // Tabs with unsaved changes are left alone; the user decides whether to save.
    int reloaded = 0;
    for (auto it = m_openEditors.constBegin(); it != m_openEditors.constEnd(); ++it) {
        IEditor *editor = it.value();
        if (editor && !editor->isDirty() && QFileInfo::exists(it.key())
            && editor->loadFile(it.key())) {
            ++reloaded;
        }
    }

    const bool truncated = truncateConversation
        && m_aiPanel && m_aiPanel->truncateConversationToCheckpoint(id);

    updateAiActionsState();
    QString message =
        tr("Rolled back to checkpoint %1 (pre-rollback safety snapshot: %2; reloaded %3 files)")
            .arg(id, safetyId)
            .arg(reloaded);
    if (truncated)
        message += tr(", and the chat history was truncated to this request");
    statusBar()->showMessage(message, 10000);
}
