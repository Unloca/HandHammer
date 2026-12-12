// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "MainWindow.h"

#include "MainWindowSupport.h"

#include "ClangIndex.h"
#include "AiController.h"
#include "AiPanel.h"
#include "AiSettingsController.h"
#include "BuildProbe.h"
#include "AiCommandDialog.h"
#include "CommandAllowListDialog.h"
#include "AiEditDialog.h"
#include "AiHistoryDialog.h"
#include "AiHttpSettingsDialog.h"
#include "AiSettingsDialog.h"
#include "CodeEditor.h"
#include "LspManager.h"
#include "ContextPolicy.h"
#include "EditProposal.h"
#include "HexEditor.h"
#include "ImageViewer.h"
#include "MemberCompletion.h"
#include "SafeFileWriter.h"
#include "SessionStore.h"
#include "TextFileCodec.h"
#include "TlsPinChangeDialog.h"
#include "TlsPolicy.h"
#include "TlsTrustDialog.h"

#include <QAbstractScrollArea>
#include <QAbstractTableModel>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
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
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLibraryInfo>
#include <QLineEdit>
#include <QListView>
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
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

void MainWindow::openDirectory()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Directory"),
        m_projectRoot.isEmpty() ? QDir::homePath() : m_projectRoot);
    if (dir.isEmpty())
        return;

    openProjectDirectory(dir);
}

void MainWindow::openProjectDirectory(const QString &dir)
{
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        return;

    // The same physical directory may be opened through different paths (symlinks etc.), so normalize before comparing
    // to avoid mistaking it for a directory switch
    const QString currentRoot = QFileInfo(m_projectRoot).canonicalFilePath();
    const QString targetRoot = QFileInfo(dir).canonicalFilePath();
    const bool sameDirectory = !currentRoot.isEmpty() && !targetRoot.isEmpty()
            ? currentRoot == targetRoot
            : QDir(m_projectRoot).absolutePath() == QDir(dir).absolutePath();

    // Reopening the same directory has no close flow, so save the session here; an actual switch is saved by closeDirectory
    if (!m_projectRoot.isEmpty() && sameDirectory)
        saveSession();

    // On a directory switch, close the current directory completely first (all tabs, index and tree),
    // then open the new one
    if (!m_projectRoot.isEmpty() && !sameDirectory) {
        closeDirectory();
        if (!m_projectRoot.isEmpty())
            return; // The user canceled the unsaved-changes prompt; keep the current directory
    }

    // AI sessions are stored per project directory: the old directory's session was already saved inside
    // setSessionFile, so switch to the new directory here
    if (m_aiPanel)
        m_aiPanel->setSessionFile(AiSessionStore::projectFilePath(dir));

    m_projectRoot = dir;
    // clangd restarts against the project root, and already open C/C++ tabs are re-synced to it
    if (m_lsp) {
        m_lsp->setProjectRoot(dir);
        for (auto it = m_openEditors.constBegin(); it != m_openEditors.constEnd(); ++it) {
            if (auto *editor = dynamic_cast<CodeEditor *>(it.value())) {
                if (LspManager::supportsPath(it.key())) {
                    m_lsp->openDocument(it.key(), editor->toPlainText());
                    applyLspDiagnostics(it.key());
                }
            }
        }
    }
    // Restore the panel widths saved for this directory (left project tree / the dock holding the AI panel)
    restoreDockLayout(dir);
    // Edit history is stored per project directory: reload this directory's own records when switching
    m_editHistory.setProjectRoot(dir);
    m_aiController->setProjectRoot(dir);
    // The command allowlist is isolated per project too: session entries are dropped at once, permanent ones reload per directory
    m_commandAllowList.setProjectRoot(dir);
    updateAiActionsState(); // After opening a directory, "修改历史" becomes available again
    refreshAiCommandMenu(); // Custom commands are rebuilt per project directory
    notifyResumableRuns();  // If suspended runs exist on disk, hint that they can be resumed from the AI menu
    setWindowTitle(tr("HandHammer — %1").arg(dir));
    rememberRecentDir(dir);
    // Always remember the most recently opened directory; auto-open on next start depends on the "自动保存工作区" checkbox
    QSettings().setValue(QStringLiteral("workspace/lastDir"), QDir(dir).absolutePath());

    // Clear the previous project's index state before switching; the on-disk index then restores it
    m_keywords.clear();
    m_indexedDirs.clear();
    m_includeDirs.clear();
    m_includeDirsReady = false;
    m_projectFullyIndexed = false;
    m_indexFileStats.clear();
    m_lastFreshnessCheckMs = 0;
    m_lastNewFileScanMs = 0;
    m_indexGeneration = 0;
    // The previous freshness check may still be stat'ing the old project in the background: cancel it, its result no longer applies
    if (m_freshnessDetectCancel)
        m_freshnessDetectCancel->cancel();
    m_freshnessDetectPending = false;
    m_freshnessPromptOpen = false;
    m_declinedRefreshSignature.clear();
    m_declinedScanOnly = false;
    m_declinedAdded.clear();
    m_keywordRowsByFile.clear();
    m_keywordRowsByName.clear();
    if (m_httpProvider) // The old index is void after a directory switch, so AI tools cannot query the previous project
        m_httpProvider->setIndexSnapshot(CodeIndexSnapshotPtr());
    m_navHistory.clear();
    m_navIndex = -1;
    updateNavActions();
    setProjectFiles(QStringList());

    // The directory tree is built synchronously on the UI thread; a huge directory (e.g. a full AOSP source
    // tree) can take tens of seconds, so show a prompt first to keep the app from looking hung (no cancel
    // button; it closes automatically when the build finishes)
    QProgressDialog progress(tr("Opening directory, please wait..."), QString(), 0, 0, this);
    progress.setWindowTitle(tr("Opening"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.setMinimumWidth(420);
    progress.setMinimumHeight(130);
    progress.show();
    QApplication::processEvents();
    progress.repaint();

    buildTree(dir);

    progress.close();

    statusBar()->showMessage(tr("Opened directory: ") + dir, 5000);
    if (m_closeDirAction)
        m_closeDirAction->setEnabled(true);

    // Opening a directory only loads an existing index, it never builds one; indexing is triggered by the
    // user via "添加索引" in the directory tree context menu
    loadDiskIndex();
    updateIndexActionState();

    // Periodically check for external changes and new files: directory watching only covers expanded
    // directories, but changes from git pull or an external editor in unexpanded directories must be found too
    if (!m_freshnessTimer) {
        m_freshnessTimer = new QTimer(this);
        m_freshnessTimer->setInterval(60000);
        connect(m_freshnessTimer, &QTimer::timeout, this, &MainWindow::checkIndexFreshness);
    }
    m_freshnessTimer->start();

    // Scanning the file list and include directories walks the whole tree, so run it on a background thread to keep big directories responsive
    prepareProjectScans(dir);

    // Restore this directory's previous session: opened tabs, current tab, per-file cursor and editor mode
    restoreSession(dir);
}

bool MainWindow::confirmIndexRefresh(const IndexChanges &changes) const
{
    const QString title = tr("The index may be out of date");
    QString detail;
    if (!changes.modified.isEmpty())
        detail += tr("%1 files modified").arg(changes.modified.size());
    if (!changes.deleted.isEmpty()) {
        if (!detail.isEmpty())
            detail += QStringLiteral("；");
        detail += tr("%1 files deleted").arg(changes.deleted.size());
    }
    if (!changes.added.isEmpty()) {
        if (!detail.isEmpty())
            detail += QStringLiteral("；");
        detail += tr("%1 files added").arg(changes.added.size());
        // List only the first few paths: enough to show what will be indexed without blowing up the dialog
        const int shown = qMin(5, changes.added.size());
        const QStringList names = changes.added.mid(0, shown);
        detail += QStringLiteral("：") + names.join(QStringLiteral("、"));
        if (changes.added.size() > shown)
            detail += tr(" etc.");
    }
    if (detail.isEmpty())
        detail = tr("The disk contents do not match the index");

    const QString question = tr("The index is out of sync with the disk (%1).\nUpdate the index?").arg(detail);
    QMessageBox box(QMessageBox::Question, title, question,
                    QMessageBox::Yes | QMessageBox::No, const_cast<MainWindow *>(this));
    box.button(QMessageBox::Yes)->setText(tr("Yes"));
    box.button(QMessageBox::No)->setText(tr("No"));
    return box.exec() == QMessageBox::Yes;
}

// Scan the project file list and include directories in the background: both walk the whole tree, and
// running them on the UI thread would freeze the UI for a long time on big directories
void MainWindow::prepareProjectScans(const QString &root)
{
    if (root.isEmpty())
        return;

    // Show a hint in the status bar corner: the scan runs in the background and the UI stays usable (indexing
    // takes priority and does not overwrite the index progress text)
    ++m_scanTasks;
    // The scan is submitted to the global thread pool and the process waits for it on exit; this flag lets it
    // stop early when the window closes
    const QSharedPointer<IndexBuilder::CancelFlag> cancel(new IndexBuilder::CancelFlag);
    m_scanCancels.append(cancel);
    const QSharedPointer<IndexBuilder::ProgressCounter> state(new IndexBuilder::ProgressCounter);
    state->total.storeRelease(-1); // A negative value means directories are still being pre-counted, show "正在扫描目录" first
    m_scanProgressState = state;

    // The background thread only writes atomic counters; the UI side polls a timer to refresh "已扫描 / 总数"
    if (!m_scanProgressTimer) {
        m_scanProgressTimer = new QTimer(this);
        m_scanProgressTimer->setInterval(50);
        connect(m_scanProgressTimer, &QTimer::timeout, this, &MainWindow::updateStatusLabel);
    }
    m_scanProgressTimer->start();
    updateStatusLabel();

    // With an index already on disk the file list comes from it, so the scan only probes include directories:
    // this skips a full-tree file collection on big directories (about 2.18 million paths allocated and sorted)
    const bool collectFiles = m_projectFiles.isEmpty();

    auto *watcher = new QFutureWatcher<IndexBuilder::ProjectScan>(this);
    connect(watcher, &QFutureWatcher<IndexBuilder::ProjectScan>::finished, this,
            [this, watcher, root, state, cancel]() {
                const IndexBuilder::ProjectScan result = watcher->result();
                watcher->deleteLater();

                m_scanCancels.removeOne(cancel);
                if (m_scanTasks > 0)
                    --m_scanTasks;
                // A newer scan may be running after a directory switch; hide the progress only when the last one finishes
                if (m_scanTasks == 0) {
                    if (m_scanProgressTimer)
                        m_scanProgressTimer->stop();
                    if (m_scanProgressState == state)
                        m_scanProgressState.reset();
                }
                updateStatusLabel();

                // Canceled when the window closed: drop the result and really close once the last task finishes
                if (cancel->isCanceled()) {
                    if (m_closeAfterScan && m_scanTasks == 0) {
                        m_closeAfterScan = false;
                        close();
                    }
                    return;
                }

                // The user may have switched or closed the directory during the scan; drop the result
                if (root != m_projectRoot)
                    return;

                // Without an index on disk, fill the file list from the scan result
                if (m_projectFiles.isEmpty() && !result.files.isEmpty())
                    setProjectFiles(result.files);
                m_includeDirs = result.includeDirs;
                m_includeDirsReady = true;
                // Automatic updates can only parse C/C++ files safely once the include directories are ready
                QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
            });
    watcher->setFuture(QtConcurrent::run([root, state, cancel, collectFiles]() {
        // Single pass: file list and include directories in one go, without reading file contents (no 8 KB binary sniffing)
        return IndexBuilder::scanProject(root, collectFiles, state.data(), cancel.data());
    }));
}

// Load only the on-disk index (keywords/file list/indexed directories); no source parsing, no index writing
void MainWindow::loadDiskIndex()
{
    if (m_projectRoot.isEmpty())
        return;

    const QString root = m_projectRoot;
    const ProjectIndex cached = IndexBuilder::readProjectIndex(root);
    if (!cached.exists) {
        // No main index, but an unfinished "添加索引" task from last time may still be there
        resolvePendingIndex();
        return;
    }

    // The last indexing run did not finish (the app was killed or indexing was canceled mid-way): ask whether to continue
    if (!cached.complete) {
        QMessageBox box(QMessageBox::Question, tr("Index incomplete"),
                        tr("Creating the index was not finished last time. Continue?"),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.button(QMessageBox::Yes)->setText(tr("Yes"));
        box.button(QMessageBox::No)->setText(tr("No"));
        const bool resume = box.exec() == QMessageBox::Yes;

        if (!resume) {
            // Give up the unfinished index: delete it so the question does not repeat on the next open
            QFile::remove(IndexBuilder::indexPathFor(root));
            statusBar()->showMessage(tr("Discarded the incomplete index. You can rebuild it later."), 8000);
            // Then check whether an unfinished "添加索引" task is still around
            resolvePendingIndex();
            return;
        }

        // Show the completed part first, then continue from the breakpoint in the background
        if (!cached.files.isEmpty())
            setProjectFiles(cached.files);
        if (!cached.records.isEmpty())
            useKeywords(cached.records);
        m_projectFullyIndexed = cached.full;
        if (!cached.indexedDirs.isEmpty())
            m_indexedDirs = cached.indexedDirs;
        refreshIndexedDirMarks();
        statusBar()->showMessage(
            tr("Continuing indexing: %1 files already done").arg(cached.completedFiles.size()), 6000);
        startIndexingInternal(true);
        return;
    }

    // Only restore at the "file read" level: prepareProjectScans fills in the file list and include directories in the background
    if (!cached.files.isEmpty())
        setProjectFiles(cached.files);

    if (!cached.records.isEmpty())
        useKeywords(cached.records);

    m_projectFullyIndexed = cached.full;
    if (!cached.indexedDirs.isEmpty())
        m_indexedDirs = cached.indexedDirs;
    m_indexFileStats = cached.fileStats;
    refreshIndexedDirMarks();

    if (!cached.records.isEmpty() || !cached.files.isEmpty()) {
        statusBar()->showMessage(
            tr("Loaded index: %1 files / %2 keywords")
                .arg(cached.files.size())
                .arg(cached.records.size()),
            6000);
    }

    // The main index is complete: check whether the last "添加索引" left an unfinished task
    resolvePendingIndex();

    // Run a freshness check after loading: write the baseline first for older indexes without one, then ask the user if changes appeared
    QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
}

// Close the current directory: close all tabs (prompting for unsaved changes) and clear the project and index state
void MainWindow::closeDirectory()
{
    if (m_projectRoot.isEmpty()) {
        statusBar()->showMessage(tr("No directory is currently open"), 4000);
        return;
    }
    saveSession();
    saveDockLayout(m_projectRoot);

    QVector<QWidget *> pages;
    for (int i = 0; i < m_tabs->count(); ++i)
        pages.append(m_tabs->widget(i));
    if (!closeTabs(pages))
        return;

    m_projectRoot.clear();
    while (m_indexing && m_activeIndexWatcher && m_activeIndexWatcher->isRunning()) {
        if (m_indexCancel)
            m_indexCancel->cancel();
        QEventLoop loop;
        connect(m_activeIndexWatcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
        loop.exec();
    }
    while (m_autoRefreshRunning && m_autoRefreshWatcher && m_autoRefreshWatcher->isRunning()) {
        if (m_autoRefreshCancel)
            m_autoRefreshCancel->cancel();
        QEventLoop loop;
        connect(m_autoRefreshWatcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
        loop.exec();
    }
    // The new-file scan also runs in the thread pool: cancel it and wait for it to wind down so no traversal survives the close
    while (m_freshnessScanRunning && m_freshnessScanWatcher
           && m_freshnessScanWatcher->isRunning()) {
        if (m_freshnessScanCancel)
            m_freshnessScanCancel->cancel();
        QEventLoop loop;
        connect(m_freshnessScanWatcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
        loop.exec();
    }
    // The freshness check also stats every file in the background: likewise cancel and wait for it to finish
    while (m_freshnessDetectRunning && m_freshnessDetectWatcher
           && m_freshnessDetectWatcher->isRunning()) {
        if (m_freshnessDetectCancel)
            m_freshnessDetectCancel->cancel();
        QEventLoop loop;
        connect(m_freshnessDetectWatcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
        loop.exec();
    }
    m_freshnessDetectPending = false;
    if (m_freshnessTimer)
        m_freshnessTimer->stop();
    if (m_aiController->isRunning())
        cancelAiRequest();
    stopProjectWatcher();
    for (const auto &cancel : std::as_const(m_searchCancels))
        cancel->cancel();
    for (const auto &cancel : std::as_const(m_scanCancels))
        cancel->cancel();
    if (m_scanProgressState && m_scanTasks == 0) {
        m_scanProgressState.reset();
        if (m_scanProgressTimer)
            m_scanProgressTimer->stop();
    }
    m_editHistory.setProjectRoot(QString());
    m_aiController->setProjectRoot(QString());
    m_commandAllowList.setProjectRoot(QString());
    updateAiActionsState();
    refreshAiCommandMenu();
    QSettings().remove(QStringLiteral("workspace/lastDir"));
    if (m_aiPanel)
        m_aiPanel->setSessionFile(QString());
    m_keywords.clear();
    m_indexedDirs.clear();
    m_includeDirs.clear();
    m_includeDirsReady = false;
    m_projectFullyIndexed = false;
    m_projectFiles.clear();
    m_indexFileStats.clear();
    m_lastFreshnessCheckMs = 0;
    m_lastNewFileScanMs = 0;
    m_autoRefreshRunning = false;
    m_freshnessPromptOpen = false;
    m_declinedRefreshSignature.clear();
    m_declinedScanOnly = false;
    m_declinedAdded.clear();
    m_autoRefreshCancel.reset();
    m_autoRefreshWatcher = nullptr;
    m_freshnessScanRunning = false;
    m_freshnessScanCancel.reset();
    m_freshnessScanWatcher = nullptr;
    m_freshnessDetectRunning = false;
    m_freshnessDetectCancel.reset();
    m_freshnessDetectWatcher = nullptr;
    m_freshnessDetectPending = false;
    if (m_indexFreshLabel) {
        m_indexFreshLabel->clear();
        m_indexFreshLabel->setVisible(false);
    }
    m_keywordRowsByFile.clear();
    m_keywordRowsByName.clear();
    if (m_httpProvider)
        m_httpProvider->setIndexSnapshot(CodeIndexSnapshotPtr());
    m_dirItems.clear();
    m_treeLoadedDirs.clear();
    m_markedDirs.clear();
    m_partialMarkedDirs.clear();
    m_navHistory.clear();
    m_navIndex = -1;

    m_projectTree->clear();
    m_symbolTree->clear();
    if (m_symbolFilter)
        m_symbolFilter->clear();
    m_searchTree->clear();
    setProjectFiles(QStringList());
    m_keywordModel->reload();
    updateNavActions();
    updateFormatActionState();
    updateIndexActionState();

    setWindowTitle(QStringLiteral("HandHammer"));
    if (m_closeDirAction)
        m_closeDirAction->setEnabled(false);
    statusBar()->showMessage(tr("Directory closed"), 4000);
}

void MainWindow::setIndexing(bool on)
{
    m_indexing = on;
    if (on) {
        m_indexProgress->show();
    } else {
        m_indexProgress->hide();
        clearIndexingTarget();
    }

    // Disable "关闭目录" while indexing, so an index task cannot land on an already closed project
    if (m_closeDirAction)
        m_closeDirAction->setEnabled(!on && !m_projectRoot.isEmpty());

    // Disable other indexing entry points while indexing, so index files are not written concurrently
    updateIndexActionState();

    // Indexing just ended: the baseline was refreshed, so check once more to clear any stale hint
    if (!on) {
        m_lastFreshnessCheckMs = 0;
        QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
    }
}

// Indexing runs on a background thread and reports progress through atomic counters, polled by a UI timer --
// touching QProgressBar directly from the background thread is not thread-safe.
void MainWindow::startIndexProgress()
{
    m_indexProgressState.reset(new IndexBuilder::ProgressCounter);
    // Switch to indeterminate first: no percentage can be computed before the total is known
    m_indexProgress->setRange(0, 0);
    m_indexProgress->setValue(0);

    if (!m_indexProgressTimer) {
        m_indexProgressTimer = new QTimer(this);
        m_indexProgressTimer->setInterval(100);
        connect(m_indexProgressTimer, &QTimer::timeout, this, [this]() {
            if (!m_indexProgressState)
                return;
            const int total = m_indexProgressState->total.loadAcquire();
            const int done = m_indexProgressState->done.loadAcquire();
            if (total <= 0) {
                if (m_indexProgress->maximum() != 0)
                    m_indexProgress->setRange(0, 0);
                return;
            }
            if (m_indexProgress->maximum() != total)
                m_indexProgress->setRange(0, total);
            m_indexProgress->setValue(qMin(done, total));
        });
    }
    m_indexProgressTimer->start();
}

void MainWindow::stopIndexProgress()
{
    if (m_indexProgressTimer)
        m_indexProgressTimer->stop();
    m_indexProgressState.reset();
}

// The returned callback captures only shared counters, never this: safe even if the background task outlives the window
IndexBuilder::ProgressFn MainWindow::progressReporter() const
{
    QSharedPointer<IndexBuilder::ProgressCounter> state = m_indexProgressState;
    return [state](int done, int total) {
        if (!state)
            return;
        state->total.storeRelease(total);
        state->done.storeRelease(done);
    };
}

void MainWindow::startIndexing()
{
    startIndexingInternal(false);
}

void MainWindow::startIndexingInternal(bool resume)
{
    if (m_projectRoot.isEmpty() || m_indexing)
        return;

    const QString root = m_projectRoot;
    ++m_indexGeneration;
    setIndexing(true);
    startIndexProgress();
    setIndexingTarget(root);
    updateStatusLabel();

    const IndexBuilder::ProgressFn progress = progressReporter();
    const QSharedPointer<IndexBuilder::CancelFlag> cancel =
        QSharedPointer<IndexBuilder::CancelFlag>::create();
    m_indexCancel = cancel;

    // Build the index on a background thread so big directories do not block the UI
    auto *watcher = new QFutureWatcher<DirectoryIndexResult>(this);
    m_activeIndexWatcher = watcher;
    connect(watcher, &QFutureWatcher<DirectoryIndexResult>::finished, this,
            [this, watcher, root]() {
        const DirectoryIndexResult result = watcher->result();
        watcher->deleteLater();
        if (m_activeIndexWatcher == watcher)
            m_activeIndexWatcher = nullptr;

        // Reset the index state first (regardless of whether the result is discarded) so it never stays stuck at "正在建立索引"
        stopIndexProgress();
        setIndexing(false);
        m_indexCancel.reset();
        // If the project scan has not finished, go back to "正在扫描工程文件..." in the corner; otherwise show the libclang version
        updateStatusLabel();

        // Indexing was canceled at window close: the task has wrapped up, so the window can really close now
        if (m_closeAfterIndex) {
            m_closeAfterIndex = false;
            close();
            return;
        }

        // The user may have switched or closed the directory during indexing; the result is discarded then
        if (root != m_projectRoot)
            return;

        if (result.canceled) {
            statusBar()->showMessage(
                tr("Indexing canceled. Finished work has been saved; you can continue next time."), 10000);
            return;
        }

        if (!result.error.isEmpty()) {
            statusBar()->showMessage(result.error, 10000);
            return;
        }

        useKeywords(result.records);
        setProjectFiles(result.files);
        m_indexFileStats = result.fileStats;
        // The whole-directory index just scanned every file, so the new-file scan need not repeat it right away
        m_lastNewFileScanMs = QDateTime::currentMSecsSinceEpoch();
        m_lastFreshnessCheckMs = 0;
        if (m_indexFreshLabel) {
            m_indexFreshLabel->clear();
            m_indexFreshLabel->setVisible(false);
        }
        m_includeDirs = result.includeDirs;
        m_includeDirsReady = true;
        m_indexedDirs = result.indexedDirs;
        m_projectFullyIndexed = true;
        refreshIndexedDirMarks();
        // The full-tree rebuild covered every file, so the old "添加索引" continuation task is no longer needed
        IndexBuilder::removePendingIndex(root);
        statusBar()->showMessage(
            tr("Index complete: %1 files / %2 keywords in %3 s → %4")
                .arg(result.fileCount)
                .arg(result.symbolCount)
                .arg(result.elapsedMs / 1000.0, 0, 'f', 1)
                .arg(QDir(m_projectRoot).relativeFilePath(result.indexPath)),
            15000);
    });
    watcher->setFuture(QtConcurrent::run([root, progress, cancel, resume]() {
        return IndexBuilder::build(root, progress, cancel.data(), resume);
    }));
}

void MainWindow::useKeywords(const QVector<KeywordRecord> &records)
{
    m_keywords = records;

    m_keywordRowsByFile.clear();
    m_keywordRowsByName.clear();
    m_memberValueCache.clear();
    m_keywordRowsByFile.reserve(m_keywords.size());
    for (int i = 0; i < m_keywords.size(); ++i) {
        const KeywordRecord &record = m_keywords.at(i);
        m_keywordRowsByFile[record.file].append(i);
        m_keywordRowsByName[record.name].append(i);
    }

    // Loading from the cached index yields no file list, so derive it by de-duplicating the records to keep the list non-empty
    if (m_projectFiles.isEmpty()) {
        QStringList derived;
        QSet<QString> seen;
        for (const KeywordRecord &record : m_keywords) {
            if (seen.contains(record.file))
                continue;
            seen.insert(record.file);
            derived.append(record.file);
        }
        derived.sort();
        setProjectFiles(derived);
    }

    m_keywordModel->reload();
    refreshCurrentFileSymbols();
}

QStringList MainWindow::completionCandidates(const QString &prefix, const QString &filePath,
                                             int limit) const
{
    QStringList result;
    if (prefix.isEmpty() || limit <= 0 || m_keywords.isEmpty())
        return result;

    // IndexBuilder sorts m_keywords by name case-insensitively, so a binary search finds the prefix start directly
    auto first = std::lower_bound(
        m_keywords.cbegin(), m_keywords.cend(), prefix,
        [](const KeywordRecord &record, const QString &value) {
            return QString::compare(record.name, value, Qt::CaseInsensitive) < 0;
        });

    const QString currentFile = m_projectRoot.isEmpty()
                                    ? filePath
                                    : QDir(m_projectRoot).relativeFilePath(filePath);

    struct Candidate
    {
        QString name;
        bool sameFile = false;
        bool exactCase = false;
        int length = 0;
    };

    // Keep one entry per symbol name; cap the scan so a single-letter prefix does not walk tens of thousands of rows in a huge index
    const int scanLimit = qMax(limit * 20, 2000);
    QHash<QString, Candidate> unique;
    int scanned = 0;
    for (auto it = first; it != m_keywords.cend() && scanned < scanLimit; ++it, ++scanned) {
        const KeywordRecord &record = *it;
        if (!record.name.startsWith(prefix, Qt::CaseInsensitive))
            break;

        const bool sameFile = !currentFile.isEmpty() && record.file == currentFile;
        const bool exactCase = record.name.startsWith(prefix, Qt::CaseSensitive);
        const QString key = record.name.toLower();

        auto found = unique.find(key);
        if (found == unique.end()) {
            Candidate candidate;
            candidate.name = record.name;
            candidate.sameFile = sameFile;
            candidate.exactCase = exactCase;
            candidate.length = record.name.size();
            unique.insert(key, candidate);
        } else if ((sameFile && !found->sameFile)
                   || (sameFile == found->sameFile && exactCase && !found->exactCase)) {
            found->name = record.name;
            found->sameFile = sameFile;
            found->exactCase = exactCase;
            found->length = record.name.size();
        }
    }

    QVector<Candidate> ranked;
    ranked.reserve(unique.size());
    for (auto it = unique.cbegin(); it != unique.cend(); ++it)
        ranked.append(*it);

    std::sort(ranked.begin(), ranked.end(), [](const Candidate &a, const Candidate &b) {
        if (a.sameFile != b.sameFile)
            return a.sameFile;
        if (a.exactCase != b.exactCase)
            return a.exactCase;
        if (a.length != b.length)
            return a.length < b.length;
        return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
    });

    const int count = qMin(limit, ranked.size());
    result.reserve(count);
    for (int i = 0; i < count; ++i)
        result.append(ranked.at(i).name);

    // Ask clangd again for manual completion (Ctrl+Space): members/overloads missing from the index show up too.
    // The automatic popup does not query the LSP, so no keystroke blocks on the server.
    if (m_lsp && m_lsp->isReady() && result.size() < limit
        && LspManager::supportsPath(filePath)) {
        CodeEditor *editor = currentEditor();
        if (editor && editor->manualCompletionActive()
            && QFileInfo(editor->filePath()).absoluteFilePath()
                   == QFileInfo(filePath).absoluteFilePath()) {
            const QStringList lspItems = m_lsp->completion(
                filePath, editor->currentLine() - 1, editor->currentColumn(), limit);
            for (const QString &item : lspItems) {
                if (result.contains(item, Qt::CaseInsensitive))
                    continue;
                result.append(item);
                if (result.size() >= limit)
                    break;
            }
        }
    }
    return result;
}

QStringList MainWindow::memberCandidates(const QString &object, const QString &prefix,
                                         const QString &filePath, int limit) const
{
    Q_UNUSED(filePath);
    if (object.isEmpty() || limit <= 0 || m_projectRoot.isEmpty() || m_keywords.isEmpty())
        return QStringList();
    return MemberCompletion::candidates(m_keywords, m_projectRoot, object, prefix, limit);
}

QStringList MainWindow::memberValueCandidates(const QString &object, const QString &member,
                                              const QString &prefix, const QString &filePath,
                                              int limit)
{
    if (member.isEmpty() || limit <= 0 || m_projectRoot.isEmpty() || m_projectFiles.isEmpty())
        return QStringList();

    const QString key = object + QLatin1Char('|') + member;
    auto cached = m_memberValueCache.constFind(key);
    if (cached == m_memberValueCache.constEnd()) {
        // A whole-project scan is slow, so run it in the background; once results are ready the popup reopens at the current cursor
        requestMemberValueScan(key, object, member, filePath);
        return QStringList();
    }

    QStringList result;
    for (const QString &name : cached.value()) {
        if (!prefix.isEmpty() && !name.startsWith(prefix, Qt::CaseInsensitive))
            continue;
        result.append(name);
        if (result.size() >= limit)
            break;
    }
    return result;
}

void MainWindow::requestMemberValueScan(const QString &key, const QString &object,
                                        const QString &member, const QString &filePath)
{
    if (m_valueScansInFlight.contains(key))
        return;
    m_valueScansInFlight.insert(key);

    const QString root = m_projectRoot;
    const QString currentRelative =
        filePath.isEmpty() ? QString() : QDir(root).relativeFilePath(filePath);
    const QString currentDir =
        currentRelative.isEmpty() ? QString() : QFileInfo(currentRelative).path();
    // In multi-variant projects (e.g. MH1903/MH1913) scan only the top-level directory holding the current file
    const QString variant = currentRelative.contains(QLatin1Char('/'))
                                ? currentRelative.section(QLatin1Char('/'), 0, 0)
                                : QString();

    QStringList sameDir;
    QStringList rest;
    for (const QString &file : m_projectFiles) {
        if (!IndexBuilder::isClangParseableFile(file))
            continue;
        if (!variant.isEmpty() && !file.startsWith(variant + QLatin1Char('/')))
            continue;
        if (file == currentRelative)
            continue;
        if (!currentDir.isEmpty() && QFileInfo(file).path() == currentDir)
            sameDir.append(file);
        else
            rest.append(file);
    }

    // Current file and files in the same directory come first, truncating on a hit to bound the first scan
    QStringList sources;
    if (!currentRelative.isEmpty())
        sources.append(currentRelative);
    sources.append(sameDir);
    sources.append(rest);
    const int kMaxScanFiles = 6000;
    if (sources.size() > kMaxScanFiles)
        sources = sources.mid(0, kMaxScanFiles);

    const QVector<KeywordRecord> keywords = m_keywords;
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, key, root]() {
        if (root == m_projectRoot)
            m_memberValueCache.insert(key, watcher->result());
        m_valueScansInFlight.remove(key);
        watcher->deleteLater();
        if (root != m_projectRoot)
            return;
        // If the user is still at the assignment, reopen the popup; updateCompletionPopup ignores it when the context has changed
        if (auto *editor = dynamic_cast<CodeEditor *>(m_tabs->currentWidget()))
            editor->refreshCompletionPopup();
    });
    watcher->setFuture(QtConcurrent::run([keywords, root, sources, object, member]() {
        return MemberCompletion::valueCandidates(keywords, root, sources, object, member,
                                                 QString(), 20);
    }));
}

void MainWindow::setProjectFiles(const QStringList &files)
{
    m_projectFiles = files;
    m_memberValueCache.clear();
    m_fileModel->setStringList(m_projectFiles);
    // Whether the project file list is ready decides if search/replace is available
    updateToolbarState();
}

void MainWindow::buildTree(const QString &root)
{
    stopProjectWatcher();
    m_projectTree->clear();
    m_dirItems.clear();
    m_treeLoadedDirs.clear();
    m_markedDirs.clear();
    m_partialMarkedDirs.clear();

    const QFileInfo rootInfo(root);
    auto *rootItem = new QTreeWidgetItem(
        m_projectTree, {rootInfo.fileName().isEmpty() ? root : rootInfo.fileName()});
    rootItem->setData(0, Qt::UserRole, QDir(root).absolutePath());
    rootItem->setData(0, Qt::UserRole + 1, rootItem->text(0));

    // The root is always watched: when the AI creates a file at the project root, the tree must show it at once.
    // Create the watcher first, so empty directories (which have no expander) can be registered when nodes are built
    startProjectWatcher(root);
    // Lazy loading: build only the root's first level, the rest is loaded level by level when expanded
    addTreeChildren(rootItem, root);
    rootItem->setExpanded(true);
    refreshIndexedDirMarks();
}

// Expand behavior of new directory nodes:
// - non-empty directories get an expander (ShowIndicator); children are enumerated when expanded
// - empty directories have none, so expansion cannot trigger syncing; they are watched individually instead
// - a freshly created node gets its "indexed / partially indexed" mark from the current index set
void MainWindow::prepareTreeDirItem(QTreeWidgetItem *dirItem, const QString &dirPath)
{
    if (!dirItem)
        return;

    if (QDir(dirPath).isEmpty()) {
        dirItem->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicator);
        watchTreeDir(dirPath);
    } else {
        dirItem->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    }
    applyDirMarkFor(dirPath);
}

// Enumerate only the direct children of dirPath (one lazy-loaded level)
void MainWindow::addTreeChildren(QTreeWidgetItem *parent, const QString &dirPath)
{
    if (!parent)
        return;

    const QString abs = QDir(dirPath).absolutePath();
    if (m_treeLoadedDirs.contains(abs))
        return;

    QDir dir(dirPath);
    // Do not apply the file-name filter to directories (QDir's name filter would filter directories out as well)
    dir.setFilter(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    dir.setSorting(QDir::DirsFirst | QDir::Name);

    const QFileInfoList entries = dir.entryInfoList();
    int sincePump = 0;
    for (const QFileInfo &entry : entries) {
        // Yield to the event loop periodically on big directories: the "打开中" prompt can then paint,
        // and the window is not judged unresponsive (user input is not processed, to avoid reentrancy)
        if (++sincePump >= 200) {
            sincePump = 0;
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        }
        if (entry.isDir()) {
            const QString name = entry.fileName();
            // Same directory skip rules as the index: hidden directories and the whole build*/out* family stay out of the tree,
            // so a pile of build output directories does not multiply the node count
            if (IndexBuilder::isSkippedDir(name))
                continue;

            const QString childPath = entry.absoluteFilePath();
            auto *dirItem = new QTreeWidgetItem(parent, {name});
            dirItem->setData(0, Qt::UserRole, childPath);
            dirItem->setData(0, Qt::UserRole + 1, name);
            m_dirItems.insert(childPath, dirItem);
            prepareTreeDirItem(dirItem, childPath);
        } else {
            // The tree shows every file, with no extension filter (binaries open in the hex editor automatically)
            auto *fileItem = new QTreeWidgetItem(parent, {entry.fileName()});
            fileItem->setData(0, Qt::UserRole, entry.absoluteFilePath());
        }
    }
    m_treeLoadedDirs.insert(abs);
}

void MainWindow::startProjectWatcher(const QString &root)
{
    if (!m_fsWatcher) {
        m_fsWatcher = new QFileSystemWatcher(this);
        connect(m_fsWatcher, &QFileSystemWatcher::directoryChanged, this,
                &MainWindow::onProjectDirChanged);
    }
    stopProjectWatcher();
    watchTreeDir(root);
}

void MainWindow::stopProjectWatcher()
{
    m_watchedDirs.clear();
    if (m_fsWatcher) {
        const QStringList dirs = m_fsWatcher->directories();
        if (!dirs.isEmpty())
            m_fsWatcher->removePaths(dirs);
    }
    m_dirtyTreeDirs.clear();
    if (m_treeRefreshTimer)
        m_treeRefreshTimer->stop();
}

// Watch limit: inotify's max_user_watches is typically around 8k, and addPath fails with a flood of
// warnings beyond that, so stop registering silently once the margin is used up
static const int kMaxWatchedTreeDirs = 2048;

void MainWindow::watchTreeDir(const QString &dirPath)
{
    if (!m_fsWatcher || dirPath.isEmpty() || m_watchedDirs.contains(dirPath))
        return;
    if (m_watchedDirs.size() >= kMaxWatchedTreeDirs)
        return;
    if (!QFileInfo(dirPath).isDir())
        return;
    // Track registered directories in a QSet: m_fsWatcher->directories() rebuilds the whole list every call,
    // which is quadratic in "child count x watched count"
    m_fsWatcher->addPath(dirPath);
    m_watchedDirs.insert(dirPath);
}

void MainWindow::unwatchTreeDir(const QString &dirPath)
{
    if (!m_fsWatcher || !m_watchedDirs.remove(dirPath))
        return;
    m_fsWatcher->removePath(dirPath);
}

void MainWindow::onTreeItemExpanded(QTreeWidgetItem *item)
{
    if (!item || m_restoringTreeExpansion)
        return;
    const QString path = item->data(0, Qt::UserRole).toString();
    if (path.isEmpty() || (path != m_projectRoot && !m_dirItems.contains(path)))
        return; // File node
    // Compare with the disk on expansion, so files added since the directory was opened are not missed
    refreshTreeDir(path);
    watchTreeDir(path);
}

void MainWindow::onTreeItemCollapsed(QTreeWidgetItem *item)
{
    if (!item || m_restoringTreeExpansion)
        return;
    const QString path = item->data(0, Qt::UserRole).toString();
    if (path == m_projectRoot)
        return; // The root is always watched
    if (m_dirItems.contains(path))
        unwatchTreeDir(path);
}

void MainWindow::onProjectDirChanged(const QString &path)
{
    if (m_projectRoot.isEmpty() || path.isEmpty())
        return;
    m_dirtyTreeDirs.insert(path);
    // One save often emits several directory changes in a row; coalesce them into a single refresh
    if (!m_treeRefreshTimer) {
        m_treeRefreshTimer = new QTimer(this);
        m_treeRefreshTimer->setSingleShot(true);
        m_treeRefreshTimer->setInterval(120);
        connect(m_treeRefreshTimer, &QTimer::timeout, this, &MainWindow::flushTreeRefresh);
    }
    m_treeRefreshTimer->start();
}

void MainWindow::flushTreeRefresh()
{
    const QSet<QString> dirs = m_dirtyTreeDirs;
    m_dirtyTreeDirs.clear();
    for (const QString &dir : dirs) {
        if (dir != m_projectRoot && !m_dirItems.contains(dir))
            continue; // The node was removed together with its parent directory
        if (!QFileInfo(dir).isDir())
            continue;
        refreshTreeDir(dir);
    }

    // Tree changes can also come from outside the app (git checkout / external editor): check whether the index lags behind
    if (!m_indexing && !m_projectRoot.isEmpty())
        QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
}

// Check index freshness: when external modifications/deletions/additions are found, ask the user first and
// only then update incrementally. Older indexes without a #!stat section get a baseline written first, so
// not every file is reported as modified.
bool MainWindow::checkIndexFreshnessPromptNeeded(const IndexChanges &changes,
                                                 const QString &signature)
{
    if (signature == m_declinedRefreshSignature) {
        if (m_indexFreshLabel) {
            m_indexFreshLabel->clear();
            m_indexFreshLabel->setVisible(false);
        }
        return false;
    }

    const QString rootAtPrompt = m_projectRoot;
    const quint64 generationAtPrompt = m_indexGeneration;
    m_freshnessPromptOpen = true;
    bool accepted = false;
    try {
        accepted = confirmIndexRefresh(changes);
    } catch (...) {
        m_freshnessPromptOpen = false;
        m_declinedRefreshSignature.clear();
        m_declinedScanOnly = false;
        m_declinedAdded.clear();
        throw;
    }
    m_freshnessPromptOpen = false;

    // The directory may be switched/closed while the modal dialog is up, or the index changed by in-app actions; then the result is discarded
    if (rootAtPrompt != m_projectRoot || generationAtPrompt != m_indexGeneration)
        return false;

    if (!accepted) {
        m_declinedRefreshSignature = signature;
        // When only new files are involved the suppression must last longer: there is no modification or deletion
        // that a "make consistent" action could clear it, only the next scan finding a changed file set or an empty result.
        m_declinedScanOnly = changes.modified.isEmpty() && changes.deleted.isEmpty();
        m_declinedAdded = m_declinedScanOnly ? changes.added : QStringList();
        if (m_indexFreshLabel) {
            m_indexFreshLabel->clear();
            m_indexFreshLabel->setVisible(false);
        }
        return false;
    }

    m_declinedRefreshSignature.clear();
    m_declinedScanOnly = false;
    m_declinedAdded.clear();
    return true;
}

// Priority of the bottom-right status label: index progress > project scan progress > libclang version.
void MainWindow::updateStatusLabel()
{
    if (m_indexFreshLabel && m_indexFreshLabel->isVisible())
        return;

    if (m_scanProgressState && m_scanTasks > 0) {
        const int total = m_scanProgressState->total.loadAcquire();
        if (total < 0)
            m_statusLabel->setText(tr("Scanning directories..."));
        else
            m_statusLabel->setText(tr("Scanning files %1 / %2")
                                       .arg(m_scanProgressState->done.loadAcquire())
                                       .arg(total));
        return;
    }

    m_statusLabel->setText(QStringLiteral("libclang: ") + ClangIndex::clangVersion());
}

void MainWindow::checkIndexFreshness()
{
    if (!m_indexFreshLabel || m_projectRoot.isEmpty() || m_indexing
        || m_activeIndexWatcher || m_autoRefreshRunning || m_freshnessPromptOpen
        || m_freshnessScanRunning || !m_includeDirsReady) {
        return;
    }
    // No modal "是否更新索引" prompt during an AI session: it would interrupt streaming, and the model already
    // learns the index state from index_stale in tool results. setAiBusy(false) re-checks once the session ends.
    if (m_aiBusy)
        return;
    // The previous check is still counting in the background: remember it and re-run once it finishes, so two stat passes never overlap
    if (m_freshnessDetectRunning) {
        m_freshnessDetectPending = true;
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_lastFreshnessCheckMs > 0 && now - m_lastFreshnessCheckMs < 3000)
        return;
    m_lastFreshnessCheckMs = now;
    if (m_projectFiles.isEmpty() || !projectHasIndex()) {
        m_indexFreshLabel->clear();
        m_indexFreshLabel->setVisible(false);
        return;
    }

    // detectChanges stats every file and takes seconds on a large index: run it on a background thread,
    // then decide and ask on the UI thread only, so the UI does not freeze every 60 seconds.
    // QStringList / QHash are implicitly shared (COW), so this only bumps a reference count
    // instead of copying millions of paths.
    m_freshnessDetectRunning = true;
    m_freshnessDetectPending = false;
    const QString root = m_projectRoot;
    const quint64 generation = m_indexGeneration;
    const QStringList files = m_projectFiles;
    const QHash<QString, FileStat> stats = m_indexFileStats;

    const QSharedPointer<IndexBuilder::CancelFlag> cancel =
        QSharedPointer<IndexBuilder::CancelFlag>::create();
    m_freshnessDetectCancel = cancel;

    auto *watcher = new QFutureWatcher<FreshnessProbe>(this);
    m_freshnessDetectWatcher = watcher;
    connect(watcher, &QFutureWatcher<FreshnessProbe>::finished, this,
            [this, watcher, root, generation]() {
                const FreshnessProbe probe = watcher->result();
                watcher->deleteLater();
                if (m_freshnessDetectWatcher == watcher)
                    m_freshnessDetectWatcher = nullptr;
                m_freshnessDetectRunning = false;
                m_freshnessDetectCancel.reset();

                // The check was canceled at window close: the task has wrapped up, continue closing
                if (m_closeAfterIndex && !m_indexing && !m_autoRefreshRunning
                    && !m_freshnessScanRunning) {
                    m_closeAfterIndex = false;
                    close();
                    return;
                }

                // The directory was switched/closed, the index rebuilt, or the task canceled: discard the result
                const bool stale = probe.canceled || root != m_projectRoot
                                   || generation != m_indexGeneration;
                const bool pending = m_freshnessDetectPending;
                m_freshnessDetectPending = false;

                if (!stale)
                    handleFreshnessProbe(probe);

                if (pending) {
                    // Triggered again during the check (directory watch / index wrap-up): skip the 3-second throttle next round
                    m_lastFreshnessCheckMs = 0;
                    QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
                }
            });

    watcher->setFuture(QtConcurrent::run([root, files, stats, cancel]() {
        FreshnessProbe probe;
        probe.changes = IndexBuilder::detectChanges(root, files, stats, QStringList(),
                                                   cancel.data());
        // An older index without a #!stat baseline needs one written: also a per-file stat, so do it in this
        // background task instead of throwing the I/O burst back at the UI thread
        if (!cancel->isCanceled() && probe.changes.baselineMissing
            && IndexBuilder::readProjectIndex(root).complete) {
            probe.stats = IndexBuilder::captureFileStats(root, files);
            probe.statsComputed = true;
        }
        probe.canceled = cancel->isCanceled();
        return probe;
    }));
}

// Handling of the background check result once back on the UI thread: write the baseline / decide whether to
// scan new files / show the confirmation dialog. A modal dialog appears here, so this must stay on the UI
// thread and must not stat files again.
void MainWindow::handleFreshnessProbe(const FreshnessProbe &probe)
{
    if (probe.canceled)
        return;

    const IndexChanges changes = probe.changes;
    if (changes.baselineMissing) {
        // The baseline is written only when the index is complete. An unfinished streaming index (resumable)
        // must not be persisted as a complete one, which would lose the "unfinished" state and the completed
        // file blocks, and the resume entry point with them.
        // The baseline was collected on the background thread (statsComputed); only the write to disk is done here.
        if (probe.statsComputed) {
            m_indexFileStats = probe.stats;
            persistIndex();
        }
        m_indexFreshLabel->clear();
        m_indexFreshLabel->setVisible(false);
        return;
    }

    // The new-file scan walks directories (and reads file heads to detect binaries), so throttle it at a longer
    // interval; only a whole-directory index or an "添加索引" subdirectory scope needs it
    static constexpr qint64 kNewFileScanIntervalMs = 180000;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool canScanNew = m_projectFullyIndexed || !m_indexedDirs.isEmpty();
    const bool scanNewFiles = canScanNew
                              && (m_lastNewFileScanMs == 0
                                  || now - m_lastNewFileScanMs >= kNewFileScanIntervalMs);

    // Scan for new files before asking: otherwise the dialog could only say "content mismatch",
    // and it would pop up even when nothing was added.
    if (scanNewFiles) {
        startNewFileScan(changes);
        return;
    }

    // When the last refusal was for a pure new-file prompt, fold those added paths back in before computing the signature:
    // otherwise the next timer tick (scan not yet due) asks the same question again with a different change set.
    IndexChanges effective = changes;
    if (m_declinedScanOnly) {
        effective.added = m_declinedAdded;
        for (const QString &file : std::as_const(changes.added)) {
            if (!effective.added.contains(file))
                effective.added.append(file);
        }
    }

    if (effective.hasChanges()) {
        if (checkIndexFreshnessPromptNeeded(effective, indexFreshnessSignature(effective)))
            autoRefreshIndex(effective);
        return;
    }

    // No modifications/deletions and the scan is not due: just clear the status bar, keeping the "declined" suppression.
    // Clearing the suppression here would make the "new files" prompt reappear periodically.
    if (!m_declinedScanOnly)
        m_declinedRefreshSignature.clear();
    m_indexFreshLabel->clear();
    m_indexFreshLabel->setVisible(false);
}

// Suppression key for one batch of changes. Added, modified and deleted must all take part, and nothing that
// varies over time (such as whether this round scans) may be mixed in, otherwise a user refusal is followed a
// few minutes later by the same question with a different signature.
QString MainWindow::indexFreshnessSignature(const IndexChanges &changes) const
{
    return QStringLiteral("%1|%2|%3|%4")
        .arg(m_projectRoot)
        .arg(changes.added.join(QLatin1Char(',')))
        .arg(changes.modified.join(QLatin1Char(',')))
        .arg(changes.deleted.join(QLatin1Char(',')));
}

// The new-file scan runs in the background: once done, only ask for confirmation if files were really added,
// showing the count and paths.
void MainWindow::startNewFileScan(const IndexChanges &changes)
{
    if (m_freshnessScanRunning || m_projectRoot.isEmpty())
        return;

    const QString root = m_projectRoot;
    const quint64 generation = m_indexGeneration;
    const QStringList knownFiles = m_projectFiles;
    const QStringList scanDirs = m_projectFullyIndexed ? QStringList() : m_indexedDirs;

    const QSharedPointer<IndexBuilder::CancelFlag> cancel =
        QSharedPointer<IndexBuilder::CancelFlag>::create();
    m_freshnessScanCancel = cancel;
    m_freshnessScanRunning = true;

    auto *watcher = new QFutureWatcher<QStringList>(this);
    m_freshnessScanWatcher = watcher;
    connect(watcher, &QFutureWatcher<QStringList>::finished, this,
            [this, watcher, root, generation, changes]() {
                const QStringList added = watcher->result();
                watcher->deleteLater();
                if (m_freshnessScanWatcher == watcher)
                    m_freshnessScanWatcher = nullptr;
                m_freshnessScanRunning = false;
                m_freshnessScanCancel.reset();

                // The scan was canceled at window close: the task has wrapped up, continue closing
                if (m_closeAfterIndex) {
                    m_closeAfterIndex = false;
                    close();
                    return;
                }

                // The directory was switched/closed, or the index was rebuilt during indexing: discard the result
                if (root != m_projectRoot || generation != m_indexGeneration)
                    return;

                // Record the time as soon as a scan happens, otherwise the whole tree would be walked again every 3 seconds
                m_lastNewFileScanMs = QDateTime::currentMSecsSinceEpoch();

                IndexChanges all = changes;
                all.added = added;
                if (all.added.isEmpty() && !all.hasChanges()) {
                    // The batch of changes refused last time no longer exists (the new files were deleted or indexed)
                    m_declinedRefreshSignature.clear();
                    m_declinedScanOnly = false;
                    m_declinedAdded.clear();
                    if (m_indexFreshLabel) {
                        m_indexFreshLabel->clear();
                        m_indexFreshLabel->setVisible(false);
                    }
                    return;
                }

                // No confirmation dialog during an AI session. Clear the scan timestamp; the re-check after the session scans again.
                if (m_aiBusy) {
                    m_lastNewFileScanMs = 0;
                    return;
                }

                if (checkIndexFreshnessPromptNeeded(all, indexFreshnessSignature(all)))
                    autoRefreshIndex(all);
            });

    watcher->setFuture(QtConcurrent::run([root, knownFiles, scanDirs, cancel]() {
        return IndexBuilder::findNewFiles(root, knownFiles, scanDirs, cancel.data());
    }));
}

// Merge external changes back into the index: deletions are removed at once, modified/added files are
// re-parsed in the background, merged and written to disk. Skipped while a manual index task or another
// automatic task is running; wait for the next check.
void MainWindow::autoRefreshIndex(const IndexChanges &changes)
{
    if (m_projectRoot.isEmpty() || m_indexing || m_activeIndexWatcher
        || m_autoRefreshRunning || !m_includeDirsReady) {
        // Not taken this round: clear the scan timestamp so the next check runs the scan/prompt again instead of
        // leaving new files waiting for up to 3 minutes
        if (!changes.added.isEmpty())
            m_lastNewFileScanMs = 0;
        return;
    }

    const QString root = m_projectRoot;
    const quint64 generation = m_indexGeneration;
    const QStringList modified = changes.modified;
    const QStringList added = changes.added;
    const QStringList deleted = changes.deleted;
    const QStringList includeDirs = m_includeDirs;

    if (m_indexFreshLabel) {
        m_indexFreshLabel->setText(tr("Updating the index automatically…"));
        m_indexFreshLabel->setToolTip(
            tr("%1 files are out of sync with the index; re-parsing them in the background.").arg(changes.count()));
        m_indexFreshLabel->setVisible(true);
    }

    const QSharedPointer<IndexBuilder::CancelFlag> cancel =
        QSharedPointer<IndexBuilder::CancelFlag>::create();
    m_autoRefreshCancel = cancel;

    auto *watcher = new QFutureWatcher<AutoIndexRefreshResult>(this);
    m_autoRefreshWatcher = watcher;
    m_autoRefreshRunning = true;

    connect(watcher, &QFutureWatcher<AutoIndexRefreshResult>::finished, this,
            [this, watcher, root, generation, deleted]() {
                const AutoIndexRefreshResult result = watcher->result();
                watcher->deleteLater();
                if (m_autoRefreshWatcher == watcher)
                    m_autoRefreshWatcher = nullptr;
                m_autoRefreshRunning = false;
                m_autoRefreshCancel.reset();

                // The automatic update was canceled at window close: the task has wrapped up, the window can really close now
                if (m_closeAfterIndex) {
                    m_closeAfterIndex = false;
                    close();
                    return;
                }

                // The directory was switched/closed: the label resets with the new directory, discard the result
                if (root != m_projectRoot)
                    return;

                // The index was changed in-app or rebuilt manually meanwhile: the result is stale, re-check the remaining changes
                if (generation != m_indexGeneration || result.canceled) {
                    if (m_indexFreshLabel) {
                        m_indexFreshLabel->clear();
                        m_indexFreshLabel->setVisible(false);
                    }
                    m_lastFreshnessCheckMs = 0;
                    QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
                    return;
                }

                // Deleted files / files gone by handling time: drop records, file list entries and baseline
                QStringList removed = result.missing;
                for (const QString &file : deleted) {
                    if (!removed.contains(file))
                        removed.append(file);
                }

                QSet<QString> touchedSet;
                for (const QString &file : result.touched)
                    touchedSet.insert(file);

                bool changed = false;
                if (!removed.isEmpty() || !touchedSet.isEmpty()) {
                    QSet<QString> drop = touchedSet;
                    for (const QString &file : removed)
                        drop.insert(file);

                    // Drop the old records of affected files first, then merge this parse result
                    QVector<KeywordRecord> merged;
                    merged.reserve(m_keywords.size() + result.records.size());
                    for (const KeywordRecord &record : m_keywords) {
                        if (!drop.contains(record.file))
                            merged.append(record);
                    }
                    QSet<QString> seen;
                    for (const KeywordRecord &record : std::as_const(merged)) {
                        seen.insert(QStringLiteral("%1|%2|%3|%4")
                                        .arg(record.name, record.kind, record.file)
                                        .arg(record.line));
                    }
                    for (const KeywordRecord &record : result.records) {
                        const QString key = QStringLiteral("%1|%2|%3|%4")
                                                .arg(record.name, record.kind, record.file)
                                                .arg(record.line);
                        if (seen.contains(key))
                            continue;
                        seen.insert(key);
                        merged.append(record);
                    }
                    IndexBuilder::sortRecords(merged);
                    useKeywords(merged);
                    changed = true;
                }

                // File list: drop deleted entries, merge added ones (new non-source text joins the search scope too)
                QStringList files = m_projectFiles;
                bool filesChanged = false;
                for (const QString &file : removed) {
                    if (files.removeAll(file) > 0)
                        filesChanged = true;
                }
                QSet<QString> known;
                for (const QString &file : std::as_const(files))
                    known.insert(file);
                for (const QString &file : result.added) {
                    if (known.contains(file))
                        continue;
                    known.insert(file);
                    files.append(file);
                    filesChanged = true;
                }
                if (filesChanged) {
                    files.sort();
                    setProjectFiles(files);
                    changed = true;
                }

                // Baseline: remove deleted entries, refresh processed files to their current disk state
                for (const QString &file : removed)
                    m_indexFileStats.remove(file);
                for (auto it = result.stats.constBegin(); it != result.stats.constEnd(); ++it)
                    m_indexFileStats.insert(it.key(), it.value());

                if (changed)
                    persistIndex();

                if (m_indexFreshLabel) {
                    m_indexFreshLabel->clear();
                    m_indexFreshLabel->setVisible(false);
                }

                if (!result.added.isEmpty() || !removed.isEmpty() || !touchedSet.isEmpty()) {
                    statusBar()->showMessage(
                        tr("Index updated automatically: %1 added, %2 modified, %3 deleted")
                            .arg(result.added.size())
                            .arg(qMax(0, touchedSet.size() - result.added.size()))
                            .arg(removed.size()),
                        8000);
                }

                // Files may have been modified externally during parsing: check again immediately
                m_lastFreshnessCheckMs = 0;
                QTimer::singleShot(0, this, &MainWindow::checkIndexFreshness);
            });

    watcher->setFuture(QtConcurrent::run(
        [root, modified, added, includeDirs, cancel]() {
            AutoIndexRefreshResult result;

            // added was already produced by startNewFileScan in the background, so do not walk directories again here
            QStringList toParse = modified;
            QSet<QString> seen;
            for (const QString &file : std::as_const(toParse))
                seen.insert(file);
            for (const QString &file : added) {
                if (seen.contains(file))
                    continue;
                seen.insert(file);
                toParse.append(file);
            }

            if (cancel->isCanceled()) {
                result.canceled = true;
                return result;
            }

            result.touched = toParse;
            // Record the baseline before parsing: if a file changes again while parsing, this baseline is not
            // updated and the next check reprocesses it, so an index record never falls behind its baseline and goes unnoticed
            result.stats = IndexBuilder::captureFileStats(root, toParse);
            result.records = IndexBuilder::indexFiles(root, toParse, includeDirs,
                                                      IndexBuilder::ProgressFn(),
                                                      cancel.data());
            const QHash<QString, FileStat> after =
                IndexBuilder::captureFileStats(root, toParse);
            for (const QString &file : std::as_const(toParse)) {
                const auto it = after.constFind(file);
                if (it == after.constEnd()) {
                    result.missing.append(file);
                    result.stats.remove(file);
                    continue;
                }
                const FileStat before = result.stats.value(file);
                if (before.mtimeMs != it.value().mtimeMs || before.size != it.value().size)
                    result.stats.remove(file);
            }

            // New files deleted after the scan but before parsing must not stay in the file list
            QSet<QString> missing;
            for (const QString &file : std::as_const(result.missing))
                missing.insert(file);
            for (const QString &file : added) {
                if (!missing.contains(file))
                    result.added.append(file);
            }

            result.canceled = cancel->isCanceled();
            return result;
        }));
}

