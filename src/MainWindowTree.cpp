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
#include "ContextPolicy.h"
#include "EditProposal.h"
#include "HexEditor.h"
#include "ImageViewer.h"
#include "IndexBuilder.h"
#include "LspManager.h"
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

// Records the expanded directory paths in a subtree (call before detaching children)
static void collectExpandedTreeDirs(QTreeWidgetItem *item, QSet<QString> *paths)
{
    for (int i = 0; i < item->childCount(); ++i) {
        QTreeWidgetItem *child = item->child(i);
        const QString path = child->data(0, Qt::UserRole).toString();
        if (!path.isEmpty() && child->isExpanded())
            paths->insert(path);
        collectExpandedTreeDirs(child, paths);
    }
}

// Re-expand the recorded paths after reattaching
static void restoreExpandedTreeDirs(QTreeWidgetItem *item, const QSet<QString> &paths)
{
    for (int i = 0; i < item->childCount(); ++i) {
        QTreeWidgetItem *child = item->child(i);
        if (paths.contains(child->data(0, Qt::UserRole).toString()))
            child->setExpanded(true);
        restoreExpandedTreeDirs(child, paths);
    }
}

// Whether a directory node still has children: enumerated ones use real children, others use the expand arrow
static bool dirNodeHasChildren(QTreeWidgetItem *item, const QSet<QString> &loaded,
                               const QString &abs)
{
    if (loaded.contains(abs))
        return item->childCount() > 0;
    return item->childIndicatorPolicy() == QTreeWidgetItem::ShowIndicator;
}

void MainWindow::refreshTreeDir(const QString &dirPath)
{
    QTreeWidgetItem *dirItem = dirItemFor(dirPath);
    if (!dirItem)
        return;

    const QString abs = QDir(dirPath).absolutePath();

    // Lazy loading: the children of this level do not exist yet, so enumerate one level only (the first expand goes this way)
    if (!m_treeLoadedDirs.contains(abs)) {
        addTreeChildren(dirItem, abs);
        if (dirItem->childCount() > 0)
            dirItem->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        // Once there is content the expand action owns watching, so release the watch here (the root directory keeps it)
        if (!dirItem->isExpanded() && abs != QDir(m_projectRoot).absolutePath())
            unwatchTreeDir(abs);
        return;
    }

    QDir dir(dirPath);
    dir.setFilter(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    dir.setSorting(QDir::DirsFirst | QDir::Name);

    QHash<QString, QTreeWidgetItem *> existing;
    existing.reserve(dirItem->childCount());
    for (int i = 0; i < dirItem->childCount(); ++i) {
        QTreeWidgetItem *child = dirItem->child(i);
        existing.insert(QFileInfo(child->data(0, Qt::UserRole).toString()).fileName(), child);
    }

    QList<QTreeWidgetItem *> ordered;
    QSet<QString> onDisk;
    for (const QFileInfo &entry : dir.entryInfoList()) {
        const QString name = entry.fileName();
        if (entry.isDir()) {
            if (IndexBuilder::isSkippedDir(name))
                continue;
            onDisk.insert(name);
            const QString childPath = entry.absoluteFilePath();
            QTreeWidgetItem *item = existing.value(name);
            if (!item) {
                item = new QTreeWidgetItem({name});
                item->setData(0, Qt::UserRole, childPath);
                item->setData(0, Qt::UserRole + 1, name);
                m_dirItems.insert(childPath, item);
                prepareTreeDirItem(item, childPath);
            }
            // An empty directory has no expand arrow, so the user cannot trigger sync by expanding; watch it alone.
            // Directories with content that are not expanded are watched by the expand action, so release the watch here
            if (dirNodeHasChildren(item, m_treeLoadedDirs, childPath)) {
                if (!item->isExpanded())
                    unwatchTreeDir(childPath);
            } else {
                watchTreeDir(childPath);
            }
            ordered.append(item);
        } else {
            onDisk.insert(name);
            QTreeWidgetItem *item = existing.value(name);
            if (!item) {
                item = new QTreeWidgetItem({name});
                item->setData(0, Qt::UserRole, entry.absoluteFilePath());
            }
            ordered.append(item);
        }
    }

    // Remove children no longer present on disk (together with their directory registrations)
    for (auto it = existing.cbegin(); it != existing.cend(); ++it) {
        if (!onDisk.contains(it.key()))
            removeTreeItem(it.value());
    }

    // Do nothing when the name difference is empty and the order is unchanged: no rebuild without content
    // changes, so expand/watch refreshes no longer pay for "detach and reattach the whole level plus restore
    // the expanded state"
    bool orderChanged = dirItem->childCount() != ordered.size();
    for (int i = 0; !orderChanged && i < ordered.size(); ++i) {
        if (dirItem->child(i) != ordered.at(i))
            orderChanged = true;
    }

    if (orderChanged) {
        // Detach then reattach in disk order (directories first, names ascending).
        // Node objects are stable, but expanded state lives on view indices and is lost on detach,
        // so record the paths first and restore them after reattaching.
        QSet<QString> expandedPaths;
        collectExpandedTreeDirs(dirItem, &expandedPaths);
        m_restoringTreeExpansion = true;
        dirItem->takeChildren();
        dirItem->addChildren(ordered);
        restoreExpandedTreeDirs(dirItem, expandedPaths);
        m_restoringTreeExpansion = false;
    }

    // The whole level was deleted: collapse the expand arrow and restore "watch empty directories alone"
    if (ordered.isEmpty()) {
        dirItem->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicator);
        watchTreeDir(abs);
    }
}

void MainWindow::removeTreeItem(QTreeWidgetItem *item)
{
    if (!item)
        return;
    const QString path = item->data(0, Qt::UserRole).toString();
    if (m_dirItems.contains(path)) {
        const QString prefix = path + QLatin1Char('/');
        for (auto it = m_dirItems.begin(); it != m_dirItems.end();) {
            if (it.key() == path || it.key().startsWith(prefix)) {
                unwatchTreeDir(it.key());
                m_markedDirs.remove(it.key());
                m_partialMarkedDirs.remove(it.key());
                it = m_dirItems.erase(it);
            } else {
                ++it;
            }
        }
        // Clear the enumerated flag for the subtree too, or a directory with the same name reappearing later is wrongly treated as "already loaded"
        for (auto it = m_treeLoadedDirs.begin(); it != m_treeLoadedDirs.end();) {
            if (*it == path || it->startsWith(prefix))
                it = m_treeLoadedDirs.erase(it);
            else
                ++it;
        }
    }
    delete item;
}

void MainWindow::openFile(QTreeWidgetItem *item, int /*column*/)
{
    if (!item)
        return;

    const QString path = item->data(0, Qt::UserRole).toString();
    if (path.isEmpty() || QFileInfo(path).isDir())
        return;

    // Office documents open with the system-associated program; fall back to hex so binary content is never edited as text
    if (isExternalDocumentFile(path)) {
        if (openWithSystemApp(path))
            return;
        if (QWidget *editor = openEditor(path, /*hexMode=*/1))
            m_tabs->setCurrentWidget(editor);
        return;
    }

    if (QWidget *editor = editorFor(path))
        m_tabs->setCurrentWidget(editor);
}

bool MainWindow::openWithSystemApp(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile()) {
        statusBar()->showMessage(tr("File not found: %1").arg(path), 6000);
        return false;
    }

    // openUrl returning false only means the request was not accepted; both a missing handler and a failed
    // launch of the external program are caught here
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()))) {
        statusBar()->showMessage(tr("Opened with the system default application: %1").arg(info.fileName()), 4000);
        return true;
    }

    statusBar()->showMessage(tr("No application is associated with this file type: %1").arg(info.fileName()), 8000);
    return false;
}

void MainWindow::openFileDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open File"),
        m_projectRoot.isEmpty() ? QDir::homePath() : m_projectRoot);
    if (path.isEmpty())
        return;

    if (QWidget *editor = editorFor(path))
        m_tabs->setCurrentWidget(editor);
}

QWidget *MainWindow::editorFor(const QString &path)
{
    return openEditor(path, /*hexMode=*/-1);
}

QWidget *MainWindow::openEditor(const QString &path, int hexMode)
{
    if (IEditor *existing = m_openEditors.value(path))
        return dynamic_cast<QWidget *>(existing);

    // Prefer the read-only image preview: even when session restore passes hexMode=0, binary must not be
    // opened as text.
    // For known image extensions that fail to decode, ask the user once whether to switch to hex instead
    // of silently swapping editors.
    if (hexMode != 1 && isImageFile(path)) {
        QImageReader reader(path);
        if (reader.canRead()) {
            auto *viewer = new ImageViewer(this);
            QString error;
            if (viewer->loadFile(path, &error))
                return registerEditorTab(path, viewer);
            delete viewer;
            if (!promptOpenImageAsHex(path, error))
                return nullptr;
        } else if (!promptOpenImageAsHex(path, reader.errorString())) {
            return nullptr;
        }
        hexMode = 1; // User chose the hex view
    }

    // hexMode < 0 means inspect the file header: files containing non-printable bytes open in the hex editor
    bool binary = false;
    if (hexMode >= 0) {
        binary = (hexMode == 1);
    } else {
        QFile probe(path);
        if (probe.open(QIODevice::ReadOnly)) {
            binary = looksBinary(probe.read(8192));
            probe.close();
        }
    }

    IEditor *editor = binary ? static_cast<IEditor *>(new HexEditor(this))
                             : static_cast<IEditor *>(new CodeEditor(this));
    auto *widget = dynamic_cast<QWidget *>(editor);

    QString error;
    if (!editor->loadFile(path, &error)) {
        statusBar()->showMessage(error, 5000);
        delete widget;
        return nullptr;
    }

    return registerEditorTab(path, editor);
}

QWidget *MainWindow::registerEditorTab(const QString &path, IEditor *editor)
{
    auto *widget = dynamic_cast<QWidget *>(editor);
    m_openEditors.insert(path, editor);
    if (m_aiBusy) // Tabs opened while the AI runs are read-only too
        editor->setReadOnly(true);

    // Word wrap is a global view preference: new tabs follow the current setting too
    if (auto *codeEditor = dynamic_cast<CodeEditor *>(editor)) {
        codeEditor->setWordWrapEnabled(
            QSettings().value(QStringLiteral("editor/wordWrap"), false).toBool());
    }

    const int tabIndex = m_tabs->addTab(widget, QFileInfo(path).fileName());
    m_tabs->setTabToolTip(tabIndex, path);
    installTabCloseButton(tabIndex);
    if (auto *codeEditor = dynamic_cast<CodeEditor *>(editor)) {
        codeEditor->setCompletionProvider(
            [this](const QString &prefix, const QString &filePath, int limit) {
                return completionCandidates(prefix, filePath, limit);
            });
        codeEditor->setMemberCompletionProvider(
            [this](const QString &object, const QString &prefix, const QString &filePath,
                   int limit) {
                return memberCandidates(object, prefix, filePath, limit);
            });
        codeEditor->setValueCompletionProvider(
            [this](const QString &object, const QString &member, const QString &prefix,
                   const QString &filePath, int limit) {
                return memberValueCandidates(object, member, prefix, filePath, limit);
            });
        connect(codeEditor->document(), &QTextDocument::modificationChanged, this,
                [this, widget](bool) { updateTabTitle(widget); });
        connect(codeEditor, &CodeEditor::gotoDefinitionRequested, this,
                &MainWindow::gotoDefinition);
        connect(codeEditor, &CodeEditor::gotoPrototypeRequested, this, &MainWindow::gotoPrototype);
        connect(codeEditor, &CodeEditor::findCallersRequested, this, &MainWindow::findCallers);
        connect(codeEditor, &CodeEditor::askAiRequested, this, &MainWindow::explainSelectionWithAi);
        // Whether there is a selection decides if "附带选中代码" is available
        connect(codeEditor, &QPlainTextEdit::selectionChanged, this,
                &MainWindow::updateAiActionsState);

        // clangd: sync the document on open, then incremental sync after a 250 ms typing debounce; the main window feeds diagnostics back
        if (m_lsp && LspManager::supportsPath(path)) {
            m_lsp->openDocument(path, codeEditor->toPlainText());
            codeEditor->setHoverProvider([this, path](int line, int column) {
                return m_lsp ? m_lsp->hover(path, line, column) : QString();
            });
            connect(codeEditor, &CodeEditor::renameSymbolRequested, this,
                    [this, codeEditor](const QString &word, int line, int column) {
                        renameSymbolAt(codeEditor, word, line, column);
                    });
            auto *lspTimer = new QTimer(codeEditor);
            lspTimer->setSingleShot(true);
            lspTimer->setInterval(250);
            connect(codeEditor, &QPlainTextEdit::textChanged, lspTimer,
                    qOverload<>(&QTimer::start));
            connect(lspTimer, &QTimer::timeout, codeEditor, [this, path, codeEditor]() {
                if (m_lsp)
                    m_lsp->changeDocument(path, codeEditor->toPlainText());
            });
            applyLspDiagnostics(path);
        }
    } else if (auto *hexEditor = dynamic_cast<HexEditor *>(editor)) {
        connect(hexEditor, &HexEditor::modifiedChanged, this,
                [this, widget](bool) { updateTabTitle(widget); });
    } else if (auto *viewer = dynamic_cast<ImageViewer *>(editor)) {
        // After zoom or wheel changes the view mode, the F10 button text must switch between "原图/预览"
        connect(viewer, &ImageViewer::zoomChanged, this, [this, widget]() {
            if (m_tabs->currentWidget() == widget)
                updateToggleActionText();
        });
    }

    m_tabs->setCurrentWidget(widget);
    return widget;
}

bool MainWindow::promptOpenImageAsHex(const QString &path, const QString &reason)
{
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Cannot Preview Image"));
    box.setText(tr("Cannot preview image \"%1\".").arg(QFileInfo(path).fileName()));
    box.setInformativeText(reason.isEmpty()
                               ? tr("The file may be corrupted, or this format is not supported in this version.")
                               : tr("Reason: %1").arg(reason));
    QPushButton *hexButton = box.addButton(tr("View as Hex"), QMessageBox::AcceptRole);
    box.addButton(tr("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(hexButton);
    box.exec();
    return box.clickedButton() == hexButton;
}

CodeEditor *MainWindow::currentEditor() const
{
    return qobject_cast<CodeEditor *>(m_tabs->currentWidget());
}

void MainWindow::updateTabTitle(QWidget *editor)
{
    const int index = m_tabs->indexOf(editor);
    if (index < 0)
        return;

    auto *edited = dynamic_cast<IEditor *>(editor);
    if (!edited)
        return;

    const QString name = QFileInfo(edited->filePath()).fileName();
    m_tabs->setTabText(index, edited->isDirty() ? name + tr(" ●") : name);
}

void MainWindow::installTabCloseButton(int index)
{
    QWidget *page = m_tabs->widget(index);
    if (!page)
        return;

    auto *button = new QPushButton(QStringLiteral("\u00d7"), m_tabs->tabBar());
    button->setFixedSize(16, 16);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::ArrowCursor);
    button->setToolTip(tr("Close"));
    button->setAccessibleName(tr("Close"));
    button->setStyleSheet(QStringLiteral(
        "QPushButton { background: #e3e3e3; color: #555555; border: none;"
        " border-radius: 3px; padding: 0; font-size: 12px; }"
        "QPushButton:hover { background: #d32f2f; color: #ffffff; }"
        "QPushButton:pressed { background: #b71c1c; color: #ffffff; }"));
    connect(button, &QPushButton::clicked, this, [this, page]() {
        const int tabIndex = m_tabs->indexOf(page);
        if (tabIndex >= 0)
            emit m_tabs->tabCloseRequested(tabIndex);
    });
    m_tabs->tabBar()->setTabButton(index, QTabBar::RightSide, button);
    updateTabCloseButtons();
}

void MainWindow::updateTabCloseButtons()
{
    if (!m_tabs)
        return;

    QTabBar *bar = m_tabs->tabBar();
    const int current = m_tabs->currentIndex();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (QWidget *button = bar->tabButton(i, QTabBar::RightSide)) {
            // Files may still be closed while the AI runs; only the close buttons of non-current tabs are hidden
            button->setVisible(i == current);
            button->setEnabled(true);
        }
    }
}

bool MainWindow::maybeSaveEditor(IEditor *editor)
{
    if (!editor || !editor->isDirty())
        return true;

    const QString name = QFileInfo(editor->filePath()).fileName();
    const SaveChoice choice =
        askSaveChanges(this, tr("Unsaved Changes"),
                       tr("“%1” has unsaved changes. Save now?").arg(name), true);
    if (choice == SaveChoice::Cancel)
        return false;
    if (choice == SaveChoice::Discard)
        return true;

    QString error;
    if (!editor->saveFile(&error)) {
        statusBar()->showMessage(error, 8000);
        return false;
    }
    // Line numbers and symbols may change after saving; keep the index consistent
    if (!editor->isHex() && !m_projectRoot.isEmpty())
        reindexFile(editor->filePath(), /*persist=*/true);
    return true;
}

bool MainWindow::closeTabAt(int index)
{
    QWidget *widget = m_tabs->widget(index);
    if (!widget)
        return true;

    auto *editor = dynamic_cast<IEditor *>(widget);
    if (!maybeSaveEditor(editor)) // Do not close the tab when the user cancels
        return false;
    if (editor)
        m_openEditors.remove(editor->filePath());
    m_tabs->removeTab(index);
    widget->deleteLater();
    return true;
}

bool MainWindow::closeTabs(const QVector<QWidget *> &pages)
{
    if (pages.isEmpty())
        return true;

    // Ask about unsaved changes one by one first: canceling any one aborts the whole batch, so it never ends up "half closed"
    for (QWidget *page : pages) {
        auto *editor = dynamic_cast<IEditor *>(page);
        if (!maybeSaveEditor(editor))
            return false;
    }
    // Close them all after every confirmation: re-read the index each time, so earlier closes do not shift later indices
    for (QWidget *page : pages) {
        auto *editor = dynamic_cast<IEditor *>(page);
        if (editor)
            m_openEditors.remove(editor->filePath());
        const int index = m_tabs->indexOf(page);
        if (index >= 0)
            m_tabs->removeTab(index);
        page->deleteLater();
    }
    return true;
}

void MainWindow::showTabContextMenu(const QPoint &pos)
{
    QTabBar *bar = m_tabs->tabBar();
    const int clicked = bar->tabAt(pos);
    if (clicked < 0) // Clicked blank space on the tab bar: no menu
        return;

    const int count = m_tabs->count();
    QMenu menu(this);
    QAction *closeAction = menu.addAction(tr("Close"));
    QAction *closeOthersAction = menu.addAction(tr("Close Others"));
    QAction *closeRightAction = menu.addAction(tr("Close All to the Right"));
    QAction *closeAllAction = menu.addAction(tr("Close All"));
    // Availability of each entry is decided relative to the clicked tab
    closeOthersAction->setEnabled(count > 1);
    closeRightAction->setEnabled(clicked < count - 1);

    QAction *chosen = menu.exec(bar->mapToGlobal(pos));
    if (!chosen)
        return;

    if (chosen == closeAction) {
        closeTabAt(clicked);
        return;
    }

    QVector<QWidget *> pages;
    if (chosen == closeOthersAction) {
        for (int i = 0; i < count; ++i) {
            if (i != clicked)
                pages.append(m_tabs->widget(i));
        }
    } else if (chosen == closeRightAction) {
        for (int i = clicked + 1; i < count; ++i)
            pages.append(m_tabs->widget(i));
    } else if (chosen == closeAllAction) {
        for (int i = 0; i < count; ++i)
            pages.append(m_tabs->widget(i));
    } else {
        return;
    }
    closeTabs(pages);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Confirm every open file one by one, so closing the window never silently drops unsaved changes
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto *editor = dynamic_cast<IEditor *>(m_tabs->widget(i));
        if (!maybeSaveEditor(editor)) {
            event->ignore();
            return;
        }
    }

    // Indexing is running in the background: cancel cooperatively first, wait for it to wind down
    // (finished files are already persisted as they complete), then really close.
    // Otherwise the window hides but the process is still held by thread pool destruction until the
    // whole project has been parsed.
    if (m_indexing && m_activeIndexWatcher && m_activeIndexWatcher->isRunning()) {
        if (m_indexCancel)
            m_indexCancel->cancel();
        m_closeAfterIndex = true;
        event->ignore();
        m_statusLabel->setText(tr("Stopping indexing..."));
        m_indexProgress->setRange(0, 0); // Back to indeterminate while winding down
        return;
    }

    // Automatic incremental updates are running in the background: cancel those too and keep closing from the callback
    if (m_autoRefreshRunning && m_autoRefreshWatcher
        && m_autoRefreshWatcher->isRunning()) {
        if (m_autoRefreshCancel)
            m_autoRefreshCancel->cancel();
        m_closeAfterIndex = true;
        event->ignore();
        m_statusLabel->setText(tr("Stopping indexing..."));
        return;
    }

    // The new-file scan is walking directories: cancel it first and close for real once it winds down
    if (m_freshnessScanRunning && m_freshnessScanWatcher
        && m_freshnessScanWatcher->isRunning()) {
        if (m_freshnessScanCancel)
            m_freshnessScanCancel->cancel();
        m_closeAfterIndex = true;
        event->ignore();
        m_statusLabel->setText(tr("Stopping indexing..."));
        return;
    }

    // The freshness check is stat-ing files in the background: cancel it first and keep closing from the callback
    if (m_freshnessDetectRunning && m_freshnessDetectWatcher
        && m_freshnessDetectWatcher->isRunning()) {
        if (m_freshnessDetectCancel)
            m_freshnessDetectCancel->cancel();
        m_closeAfterIndex = true;
        event->ignore();
        m_statusLabel->setText(tr("Stopping indexing..."));
        return;
    }

    // Scans and searches also go to the global thread pool and would hold shutdown up: set the cancel flag
    // first, and scans must wind down for real (they may still be walking the tree) before closing
    for (const auto &cancel : std::as_const(m_searchCancels))
        cancel->cancel();
    for (const auto &cancel : std::as_const(m_scanCancels))
        cancel->cancel();
    if (m_scanTasks > 0) {
        m_closeAfterScan = true;
        event->ignore();
        return;
    }

    // The login check is still running: no request has been sent yet, so cancel it and keep closing without
    // warning about an interrupted session
    if (m_aiPreparing) {
        m_aiPreparing = false;
        if (m_loginCheckProcess) {
            // Do not let QProcess destruction kill traecli: it spawns lsb_release -a at startup, and closing
            // the pipe early makes lsb_release raise BrokenPipe and pop a crash dialog.
            detachProbeProcess(m_loginCheckProcess);
            m_loginCheckProcess = nullptr;
        }
        m_aiPanel->setRunning(false);
    }
    // Reading the model list is another read-only probe: detach it and let it finish on its own
    if (m_traecliModelsProcess) {
        detachProbeProcess(m_traecliModelsProcess);
        m_traecliModelsProcess = nullptr;
    }

    // An AI session is in progress: confirm before quitting. Quitting must also shut down synchronously
    // (end child processes / tool loop), otherwise child processes may linger after the window is gone.
    if (m_aiController->isRunning()) {
        QMessageBox box(QMessageBox::Warning, tr("An AI session is running"),
                        tr("The AI is still handling the current request; quitting now interrupts this"
                           " session.\n\nQuit anyway?"),
                        QMessageBox::NoButton, this);
        QPushButton *quitButton = box.addButton(tr("Exit"), QMessageBox::DestructiveRole);
        QPushButton *waitButton = box.addButton(tr("Keep waiting"), QMessageBox::RejectRole);
        box.setDefaultButton(waitButton); // Default to "继续等待" so quitting is not triggered by accident
        box.setEscapeButton(waitButton);
        box.exec();
        if (box.clickedButton() != quitButton) {
            event->ignore();
            return;
        }
        m_aiController->shutdown();
        // Thaw the UI, persist this round's content, then finish the quit flow as usual
        m_aiPanel->setRunning(false);
    }

    // Stop the AI request explicitly before closing, so no TRAE CLI child process lingers after the window exits
    m_aiController->shutdown();

    // Remember this directory's panel widths before quitting, to restore them the next time it is opened
    saveDockLayout(m_projectRoot);

    QMainWindow::closeEvent(event);

    // Record the session for the current directory, to restore it the next time that directory is opened
    saveSession();
}

