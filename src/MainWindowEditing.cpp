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

// Max source files one "添加索引" may take; larger selections are rejected to avoid pinning a huge directory
static constexpr int kMaxAddIndexFiles = 60000;

void MainWindow::saveCurrentFile()
{
    QWidget *widget = m_tabs->currentWidget();
    auto *editor = dynamic_cast<IEditor *>(widget);
    if (!editor)
        return;

    const QString path = editor->filePath();

    // Per-tab external-change detection rejects the save inside saveFile() by default. Add the in-product
    // "reload / force overwrite / cancel" entry here instead of only pushing an error to the status bar.
    auto *codeEditor = dynamic_cast<CodeEditor *>(editor);
    bool forceOverwrite = false;
    if (codeEditor && codeEditor->isFileExternallyModified()) {
        QMessageBox box(QMessageBox::Warning, tr("The file was modified by another program"),
                        tr("The file \"%1\" was modified by another program after it was opened.\n\nReloading"
                           " discards the unsaved changes in the current tab; Force overwrite writes the"
                           " current tab's contents back to disk.")
                            .arg(QFileInfo(path).fileName()),
                        QMessageBox::NoButton, this);
        QPushButton *reloadButton =
            box.addButton(tr("Reload"), QMessageBox::DestructiveRole);
        QPushButton *overwriteButton =
            box.addButton(tr("Force overwrite"), QMessageBox::AcceptRole);
        box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(reloadButton);
        box.exec();

        if (box.clickedButton() == reloadButton) {
            QString loadError;
            if (!codeEditor->loadFile(path, &loadError)) {
                statusBar()->showMessage(loadError, 8000);
                return;
            }
            updateTabTitle(widget);
            m_aiController->invalidateToolCache();
            if (!m_projectRoot.isEmpty())
                reindexFile(path, /*persist=*/true);
            statusBar()->showMessage(
                tr("Reloaded: %1").arg(QFileInfo(path).fileName()), 5000);
            return;
        }
        if (box.clickedButton() != overwriteButton)
            return;
        forceOverwrite = true;
    }

    QString error;
    if (forceOverwrite && codeEditor)
        codeEditor->setExternalChangeWarningEnabled(false);
    const bool saved = editor->saveFile(&error);
    if (forceOverwrite && codeEditor)
        codeEditor->setExternalChangeWarningEnabled(true);
    if (!saved) {
        statusBar()->showMessage(error, 8000);
        return;
    }

    updateTabTitle(widget);
    statusBar()->showMessage(
        tr("Saved: %1").arg(QFileInfo(path).fileName()), 5000);

    // A manual save can also happen while an AI answer is running: invalidate this turn's tool result cache
    // so later read_file / search_text calls see the new on-disk content.
    m_aiController->invalidateToolCache();

    // Re-parse the file with libclang after saving to keep the index in sync with the source (text files only)
    if (!editor->isHex() && !m_projectRoot.isEmpty())
        reindexFile(path, /*persist=*/true);
}

void MainWindow::reindexFile(const QString &path, bool persist, bool force)
{
    if (path.isEmpty())
        return;

    // Only code corpora enter the symbol/keyword index: C/C++ via libclang, other languages via the built-in
    // lightweight parser; docs, config and styles still take part in search_text but yield no symbols
    if (!IndexBuilder::isIndexableFile(path))
        return;

    const QString relativePath =
        m_projectRoot.isEmpty() ? path : QDir(m_projectRoot).relativeFilePath(path);

    // Refresh only files already indexed: files not added via "添加索引" are not silently pulled in by a save
    if (!force && !m_keywordRowsByFile.contains(relativePath))
        return;

    // Explicit indexing (AI-created committed files, user "create index for current file"): put the file in
    // the file list first. This must not sit behind the C/C++ parse gate below -- before include dirs are
    // probed, a new file returns early here and never enters the file list or the search scope.
    if (force && !m_projectRoot.isEmpty() && !m_projectFiles.contains(relativePath)) {
        QStringList files = m_projectFiles;
        files.append(relativePath);
        files.sort();
        setProjectFiles(files);
        if (persist)
            persistIndex();
    }

    // No C/C++ parsing until include dirs are probed, so a degraded parse cannot overwrite the existing index
    if (m_includeDirs.isEmpty() && IndexBuilder::isClangParseableFile(path))
        return;

    QString error;
    const QVector<KeywordRecord> symbols =
        IndexBuilder::indexOneFile(m_projectRoot, relativePath, m_includeDirs, &error);
    if (!error.isEmpty()) {
        statusBar()->showMessage(error, 8000);
        return;
    }

    // Replace the file's existing index records with the new parse result
    QVector<KeywordRecord> updated;
    updated.reserve(m_keywords.size() + symbols.size());
    for (const KeywordRecord &record : m_keywords) {
        if (record.file != relativePath)
            updated.append(record);
    }

    QSet<QString> seen;
    for (const KeywordRecord &symbol : symbols) {
        const QString key = QStringLiteral("%1|%2|%3").arg(symbol.name, symbol.kind).arg(symbol.line);
        if (seen.contains(key))
            continue;
        seen.insert(key);

        KeywordRecord record;
        record.name = symbol.name;
        record.kind = symbol.kind;
        record.file = relativePath;
        record.line = symbol.line;
        updated.append(record);
    }

    IndexBuilder::sortRecords(updated);
    useKeywords(updated);
    // The index changed in-app: a running auto-update result is stale and must not overwrite this change
    ++m_indexGeneration;

    // Refresh the file's baseline so the next freshness check does not read it as an external change
    if (!m_projectRoot.isEmpty()) {
        const QFileInfo info(path);
        if (info.exists()) {
            m_indexFileStats.insert(relativePath,
                                    {info.lastModified().toMSecsSinceEpoch(), info.size()});
        } else {
            m_indexFileStats.remove(relativePath);
        }
    }

    if (persist)
        persistIndex();
}

// Whether an index file already exists for the opened directory
bool MainWindow::projectHasIndex() const
{
    if (m_projectRoot.isEmpty())
        return false;
    return QFileInfo::exists(IndexBuilder::indexPathFor(m_projectRoot));
}

// Whether the file of the current editor is already in the index
bool MainWindow::currentFileIndexed() const
{
    const CodeEditor *editor = currentEditor();
    if (!editor || editor->filePath().isEmpty())
        return false;

    const QString relativePath = m_projectRoot.isEmpty()
                                     ? editor->filePath()
                                     : QDir(m_projectRoot).relativeFilePath(editor->filePath());
    return m_keywordRowsByFile.contains(relativePath);
}

// Refreshes the two "索引" menu items: state depends on directory/file and on indexing; the current-file label follows its indexed state
void MainWindow::updateIndexActionState()
{
    if (m_rebuildIndexAction) {
        m_rebuildIndexAction->setText(tr("Rebuild Index"));
        // Rebuilding also works without an index (same as the first build); only needs a project and no running index
        m_rebuildIndexAction->setEnabled(!m_projectRoot.isEmpty() && !m_indexing);
    }

    if (m_reindexAction) {
        m_reindexAction->setText(currentFileIndexed() ? tr("Reindex Current File")
                                                      : tr("Index Current File"));

        const CodeEditor *editor = currentEditor();
        const bool indexable = editor && !editor->filePath().isEmpty()
                               && IndexBuilder::isIndexableFile(editor->filePath());
        m_reindexAction->setEnabled(indexable && !m_indexing);
    }
}

// Writes the in-memory index out: keywords + file list + indexed directories
void MainWindow::persistIndex()
{
    if (m_projectRoot.isEmpty())
        return;

    ProjectIndex index;
    index.records = m_keywords;
    index.files = m_projectFiles;
    index.indexedDirs = m_indexedDirs;
    index.full = m_projectFullyIndexed;

    // Keep existing baselines (external changes must still be caught before a rebuild); backfill new files
    QHash<QString, FileStat> stats;
    stats.reserve(m_projectFiles.size());
    const QDir root(m_projectRoot);
    for (const QString &file : m_projectFiles) {
        const auto it = m_indexFileStats.constFind(file);
        if (it != m_indexFileStats.constEnd()) {
            stats.insert(file, it.value());
            continue;
        }
        const QFileInfo info(root.absoluteFilePath(file));
        if (info.exists())
            stats.insert(file, {info.lastModified().toMSecsSinceEpoch(), info.size()});
    }
    index.fileStats = stats;
    m_indexFileStats = stats;

    QString error;
    if (!IndexBuilder::writeProjectIndex(m_projectRoot, index, &error) && !error.isEmpty())
        statusBar()->showMessage(error, 8000);
}

// After a file is deleted from disk, drop its keywords and file-list entries
void MainWindow::removeFileFromIndex(const QString &absolute)
{
    if (m_projectRoot.isEmpty())
        return;

    const QString relativePath = QDir(m_projectRoot).relativeFilePath(absolute);
    bool changed = false;

    QVector<KeywordRecord> kept;
    kept.reserve(m_keywords.size());
    for (const KeywordRecord &record : m_keywords) {
        if (record.file == relativePath)
            changed = true;
        else
            kept.append(record);
    }
    if (changed)
        useKeywords(kept);

    if (m_projectFiles.contains(relativePath)) {
        QStringList files = m_projectFiles;
        files.removeAll(relativePath);
        setProjectFiles(files);
        changed = true;
    }

    if (m_indexFileStats.contains(relativePath)) {
        m_indexFileStats.remove(relativePath);
        changed = true;
    }

    if (changed) {
        ++m_indexGeneration;
        if (projectHasIndex())
            persistIndex();
    }
}

// Delete an AI-created file: close the tab, delete from disk, clean index and history; the watcher refreshes the tree
void MainWindow::deleteAiCreatedFile(const QString &absolute)
{
    const QString display = m_projectRoot.isEmpty()
        ? absolute
        : QDir(m_projectRoot).relativeFilePath(absolute);

    // Only regular files inside the current project may be deleted, so tampered history cannot remove outside files or dirs
    const QFileInfo info(absolute);
    const QString relative = m_projectRoot.isEmpty()
        ? QString()
        : QDir(m_projectRoot).relativeFilePath(absolute);
    const bool insideProject = !m_projectRoot.isEmpty() && info.isAbsolute()
        && relative != QLatin1String("..")
        && !relative.startsWith(QLatin1String("../"))
        && !QDir::isAbsolutePath(relative);
    if (!insideProject) {
        const QString message = tr("Not allowed to delete a file outside the current project: %1").arg(display);
        m_aiPanel->appendNotice(message);
        statusBar()->showMessage(message, 6000);
        return;
    }
    if (!info.isFile()) {
        const QString message = tr("Target is not a regular file; deletion cancelled: %1").arg(display);
        m_aiPanel->appendNotice(message);
        statusBar()->showMessage(message, 6000);
        return;
    }

    // Compare against the snapshot of the newest history record to see whether the file changed externally since
    FileEditRecord latest;
    for (const FileEditRecord &record : m_editHistory.records()) {
        if (record.path == absolute && record.hasSnapshot) {
            latest = record;
            break;
        }
    }
    if (latest.hasSnapshot) {
        QString currentText;
        QFile file(absolute);
        if (file.open(QIODevice::ReadOnly)) {
            currentText = QString::fromUtf8(file.readAll());
            file.close();
        }
        if (currentText != m_editHistory.textAfter(latest)) {
            m_aiPanel->appendNotice(tr("The file was modified externally after the last record: %1").arg(display));
            const auto answer = QMessageBox::question(
                this, tr("Delete file"),
                tr("The content of \"%1\" has been modified externally since the last"
                   " record.\nDeleting it will lose those changes. Delete anyway?")
                    .arg(display),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes)
                return;
        }
    }

    if (IEditor *editor = m_openEditors.value(absolute)) {
        auto *widget = dynamic_cast<QWidget *>(editor);
        const int index = widget ? m_tabs->indexOf(widget) : -1;
        if (index >= 0) {
            m_openEditors.remove(absolute);
            m_tabs->removeTab(index);
            widget->deleteLater();
        }
    }

    if (!QFile::remove(absolute)) {
        const QString message = tr("Cannot delete file: %1").arg(display);
        m_aiPanel->appendNotice(message);
        statusBar()->showMessage(message, 6000);
        return;
    }

    removeFileFromIndex(absolute);
    m_editHistory.removeForPath(absolute);

    if (!m_projectRoot.isEmpty())
        refreshTreeDir(QFileInfo(absolute).absolutePath());

    m_aiPanel->appendNotice(tr("Deleted the file created by AI: %1").arg(display));
    statusBar()->showMessage(tr("Deleted file: %1").arg(display), 6000);
}

void MainWindow::showTreeContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_projectTree->itemAt(pos);
    if (!item)
        return;

    const QString path = item->data(0, Qt::UserRole).toString();
    if (path.isEmpty())
        return;

    m_projectTree->setCurrentItem(item);

    // Deletion is allowed only for indexed subdirectories; the project root uses 「清空工程索引」 instead (see below)
    const QString relativeDir = relativeDirOf(path);
    const bool indexed = !relativeDir.isEmpty() && m_indexedDirs.contains(relativeDir);

    // When files under this directory are already indexed, the first menu item becomes "更新索引"
    bool hasIndexedFiles = false;
    if (relativeDir.isEmpty()) {
        hasIndexedFiles = projectHasIndex();
    } else {
        const QString prefix = relativeDir + QLatin1Char('/');
        const QStringList indexedFiles = m_keywordRowsByFile.keys();
        for (const QString &file : indexedFiles) {
            if (file.startsWith(prefix)) {
                hasIndexedFiles = true;
                break;
            }
        }
    }

    QMenu menu(this);
    menu.setToolTipsVisible(true);
    // The explicit entry works for any file: double-click only opens whitelisted documents, this is the fallback
    QAction *openExternalAction = nullptr;
    if (!QFileInfo(path).isDir()) {
        openExternalAction = menu.addAction(tr("Open with System Program"));
        openExternalAction->setToolTip(tr("Open this file with the system default application"));
        menu.addSeparator();
    }
    QAction *addIndexAction = menu.addAction(hasIndexedFiles ? tr("Update Index") : tr("Add to Index"));
    // A root index means a full index: never delete silently, use a confirmed "clear" instead
    const bool atRoot = relativeDir.isEmpty();
    QAction *removeIndexAction = nullptr;
    if (atRoot) {
        removeIndexAction = menu.addAction(tr("Clear project index…"));
        removeIndexAction->setToolTip(tr("Delete the index file and clear symbol records; you can rebuild at any time"));
        removeIndexAction->setEnabled((projectHasIndex() || !m_keywords.isEmpty())
                                      && !m_indexing);
    } else {
        removeIndexAction = menu.addAction(tr("Remove This Directory's Index"));
        removeIndexAction->setEnabled(indexed && !m_indexing);
    }
    // While indexing, no new index run or change is allowed, to avoid concurrent writes to the index file
    addIndexAction->setEnabled(!m_indexing);

    QAction *chosen = menu.exec(m_projectTree->viewport()->mapToGlobal(pos));
    if (openExternalAction && chosen == openExternalAction) {
        openWithSystemApp(path);
    } else if (chosen == addIndexAction) {
        addDirectoryToIndex(path);
    } else if (chosen == removeIndexAction) {
        if (atRoot)
            clearProjectIndex();
        else
            removeDirectoryFromIndex(path);
    }
}

// Directory of a path relative to the project root (a file uses its own directory); empty for the root or outside
QString MainWindow::relativeDirOf(const QString &path) const
{
    if (m_projectRoot.isEmpty() || path.isEmpty())
        return {};

    const QFileInfo info(path);
    const QString absDir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    const QString relative = QDir(m_projectRoot).relativeFilePath(absDir);
    if (relative.isEmpty() || relative == QLatin1String("."))
        return {};
    return relative;
}

void MainWindow::addDirectoryToIndex(const QString &dirPath)
{
    if (m_projectRoot.isEmpty()) {
        statusBar()->showMessage(tr("Please open a directory first"), 4000);
        return;
    }

    if (m_indexing)
        return;

    // A selected file is handled by the directory it lives in
    const QFileInfo info(dirPath);
    const QString dir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();

    // The project root itself is selected, which is the same as rebuilding the whole index
    if (QDir(dir).absolutePath() == QDir(m_projectRoot).absolutePath()) {
        startIndexing();
        return;
    }

    // Count the files first: reject when empty or above the per-run limit
    const QStringList relativeFiles = IndexBuilder::sourceFilesUnder(m_projectRoot, dir);
    if (relativeFiles.isEmpty()) {
        QMessageBox::information(this, tr("Add to Index"),
                                 tr("There are no indexable source files in this directory."));
        return;
    }
    if (relativeFiles.size() > kMaxAddIndexFiles) {
        QMessageBox::warning(this, tr("Add to Index"),
                             tr("This directory has %1 source files, exceeding the per-operation limit of %2."
                                " Cannot add.\nPlease choose a smaller subdirectory.")
                                 .arg(relativeFiles.size())
                                 .arg(kMaxAddIndexFiles));
        return;
    }

    const QString relativeDir = QDir(m_projectRoot).relativeFilePath(dir);
    startAddDirectoryIndex(relativeDir, relativeFiles, false);
}

// Background job for 「添加索引」: results stream into the resume file file by file and merge into the main index at the end.
// So if the window closes or the process is killed mid-index, the next open can offer to continue.
void MainWindow::startAddDirectoryIndex(const QString &relativeDir,
                                        const QStringList &relativeFiles, bool resume)
{
    if (m_projectRoot.isEmpty() || m_indexing)
        return;

    const QString root = m_projectRoot;
    QStringList dirs;
    if (!relativeDir.isEmpty())
        dirs.append(relativeDir);

    ++m_indexGeneration;
    setIndexing(true);
    startIndexProgress();
    setIndexingTarget(relativeDir.isEmpty() ? root : QDir(root).absoluteFilePath(relativeDir));
    updateStatusLabel();

    const IndexBuilder::ProgressFn progress = progressReporter();
    const QStringList includeDirs = m_includeDirs;
    const QSharedPointer<IndexBuilder::CancelFlag> cancel =
        QSharedPointer<IndexBuilder::CancelFlag>::create();
    m_indexCancel = cancel;

    auto *watcher = new QFutureWatcher<DirectoryIndexResult>(this);
    m_activeIndexWatcher = watcher;
    connect(watcher, &QFutureWatcher<DirectoryIndexResult>::finished, this,
            [this, watcher, root, relativeDir]() {
                const DirectoryIndexResult result = watcher->result();
                watcher->deleteLater();
                if (m_activeIndexWatcher == watcher)
                    m_activeIndexWatcher = nullptr;

                // Reset the indexing state first (whatever the result), so it cannot stick at "adding index"
                stopIndexProgress();
                setIndexing(false);
                m_indexCancel.reset();
                updateStatusLabel();

                // Indexing was cancelled at window close: the job has finished, so the window can really close
                if (m_closeAfterIndex) {
                    m_closeAfterIndex = false;
                    close();
                    return;
                }

                // The user may have switched or closed the directory meanwhile: discard the result (keep the resume file)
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

                mergeDirectoryIndex(relativeDir, result.files, result.records);
                IndexBuilder::removePendingIndex(root);
                statusBar()->showMessage(
                    tr("Added to index: %1 files / %2 keywords")
                        .arg(result.files.size())
                        .arg(result.records.size()),
                    8000);
            });
    watcher->setFuture(QtConcurrent::run(
        [root, relativeFiles, includeDirs, dirs, progress, cancel, resume]() {
            return IndexBuilder::indexFilesToPending(root, relativeFiles, includeDirs, dirs,
                                                     progress, cancel.data(), resume);
        }));
}

// The previous 「添加索引」 did not finish: ask the user whether to continue
void MainWindow::resolvePendingIndex()
{
    if (m_projectRoot.isEmpty())
        return;

    const QString root = m_projectRoot;
    const PendingIndex pending = IndexBuilder::readPendingIndex(root);
    if (!pending.exists)
        return;

    // Task list missing (corrupt file), or the job finished but was never merged into the main index
    if (pending.files.isEmpty() || pending.dirs.isEmpty()) {
        IndexBuilder::removePendingIndex(root);
        return;
    }
    if (pending.complete) {
        mergeDirectoryIndex(pending.dirs.first(), pending.files, pending.records);
        IndexBuilder::removePendingIndex(root);
        statusBar()->showMessage(tr("Merged the directory index left over from last time"), 6000);
        return;
    }

    QMessageBox box(QMessageBox::Question, tr("Index incomplete"),
                    tr("Creating the index was not finished last time. Continue?"),
                    QMessageBox::Yes | QMessageBox::No, this);
    box.button(QMessageBox::Yes)->setText(tr("Yes"));
    box.button(QMessageBox::No)->setText(tr("No"));
    if (box.exec() != QMessageBox::Yes) {
        IndexBuilder::removePendingIndex(root);
        statusBar()->showMessage(tr("Discarded the incomplete index. You can rebuild it later."), 8000);
        return;
    }

    statusBar()->showMessage(
        tr("Continuing indexing: %1 files already done").arg(pending.completedFiles.size()), 6000);
    startAddDirectoryIndex(pending.dirs.first(), pending.files, true);
}

void MainWindow::mergeDirectoryIndex(const QString &relativeDir, const QStringList &relativeFiles,
                                     const QVector<KeywordRecord> &added)
{
    ++m_indexGeneration;

    QSet<QString> targets;
    for (const QString &relative : relativeFiles)
        targets.insert(relative);

    // First drop existing records in this directory range, then merge the new ones:
    // looking only at files parsed now would leave stale records for files since excluded (e.g. now binary)
    const QString prefix = relativeDir.isEmpty() ? QString() : relativeDir + QLatin1Char('/');
    QVector<KeywordRecord> merged;
    merged.reserve(m_keywords.size() + added.size());
    QSet<QString> seen;
    for (const KeywordRecord &record : m_keywords) {
        if (targets.contains(record.file))
            continue;
        if (!relativeDir.isEmpty() && record.file.startsWith(prefix))
            continue;
        merged.append(record);
        seen.insert(QStringLiteral("%1|%2|%3|%4")
                        .arg(record.name, record.kind)
                        .arg(record.file)
                        .arg(record.line));
    }
    for (const KeywordRecord &record : added) {
        const QString key = QStringLiteral("%1|%2|%3|%4")
                                .arg(record.name, record.kind)
                                .arg(record.file)
                                .arg(record.line);
        if (seen.contains(key))
            continue;
        seen.insert(key);
        merged.append(record);
    }

    IndexBuilder::sortRecords(merged);
    useKeywords(merged);

    // Rebuild the file list by directory range too: drop old entries under it (deleted/excluded), then add this scan
    QStringList files;
    files.reserve(m_projectFiles.size() + relativeFiles.size());
    QSet<QString> known;
    for (const QString &file : m_projectFiles) {
        if (!relativeDir.isEmpty() && file.startsWith(prefix))
            continue;
        files.append(file);
        known.insert(file);
    }
    for (const QString &relative : relativeFiles) {
        if (known.contains(relative))
            continue;
        known.insert(relative);
        files.append(relative);
    }
    files.sort();
    setProjectFiles(files);

    // Record that this directory is indexed and mark it in the tree
    if (!relativeDir.isEmpty() && !m_indexedDirs.contains(relativeDir)) {
        m_indexedDirs.append(relativeDir);
        m_indexedDirs.sort();
    }
    refreshIndexedDirMarks();

    if (m_indexFreshLabel) {
        m_indexFreshLabel->clear();
        m_indexFreshLabel->setVisible(false);
    }

    // This directory was just scanned, so skip new-file scanning until the next cycle
    m_lastNewFileScanMs = QDateTime::currentMSecsSinceEpoch();
    persistIndex();
}

// Remove a subdirectory's index: drop all its keywords and file-list entries, and clear the mark
void MainWindow::removeDirectoryFromIndex(const QString &dirPath)
{
    const QString relativeDir = relativeDirOf(dirPath);
    if (relativeDir.isEmpty()) {
        statusBar()->showMessage(tr("The project root index cannot be removed"), 5000);
        return;
    }

    const QString prefix = relativeDir + QLatin1Char('/');

    QVector<KeywordRecord> kept;
    kept.reserve(m_keywords.size());
    for (const KeywordRecord &record : m_keywords) {
        if (record.file.startsWith(prefix))
            continue;
        kept.append(record);
    }

    QStringList files;
    files.reserve(m_projectFiles.size());
    for (const QString &file : m_projectFiles) {
        if (file.startsWith(prefix))
            continue;
        files.append(file);
    }

    m_indexedDirs.removeAll(relativeDir);
    // Once a directory range is gone, the index no longer covers the whole project
    m_projectFullyIndexed = false;

    useKeywords(kept);
    setProjectFiles(files);
    refreshIndexedDirMarks();
    ++m_indexGeneration;
    persistIndex();

    statusBar()->showMessage(
        tr("Removed index of directory: %1 (%2 files)")
            .arg(relativeDir)
            .arg(m_projectFiles.size()),
        8000);
}

// Clear the project root index: delete the on-disk index and drop all symbol records, keeping project and file list
// (global search still works), and 「重建索引」 restores it at any time.
void MainWindow::clearProjectIndex()
{
    if (m_projectRoot.isEmpty() || m_indexing)
        return;

    const int fileCount = m_projectFiles.size();
    const int symbolCount = m_keywords.size();
    if (!projectHasIndex() && symbolCount == 0) {
        statusBar()->showMessage(tr("This project has no index to clear"), 5000);
        return;
    }

    const auto answer = QMessageBox::question(
        this, tr("Clear project index"),
        tr("Clear the index for the current project?\n\nThis deletes the index file and %1"
           " symbol records (across %2 files). You can rebuild it later with \"Rebuild"
           " index\".")
            .arg(symbolCount)
            .arg(fileCount),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const QString indexPath = IndexBuilder::indexPathFor(m_projectRoot);
    if (QFileInfo::exists(indexPath) && !QFile::remove(indexPath)) {
        statusBar()->showMessage(tr("Failed to delete the index file: %1").arg(indexPath), 8000);
        return;
    }
    IndexBuilder::removePendingIndex(m_projectRoot);

    m_indexedDirs.clear();
    m_projectFullyIndexed = false;
    m_indexFileStats.clear();
    m_declinedRefreshSignature.clear();
    m_declinedScanOnly = false;
    m_declinedAdded.clear();

    useKeywords(QVector<KeywordRecord>());
    refreshIndexedDirMarks();
    ++m_indexGeneration;
    updateIndexActionState();

    if (m_indexFreshLabel) {
        m_indexFreshLabel->clear();
        m_indexFreshLabel->setVisible(false);
    }

    statusBar()->showMessage(
        tr("Project index cleared (previously %1 symbols); use \"Rebuild index\" to restore it").arg(symbolCount), 8000);
}

// Tree node for an absolute path: look in the subdirectory table first, then match the tree root
QTreeWidgetItem *MainWindow::dirItemFor(const QString &dirPath) const
{
    const QString abs = QDir(dirPath).absolutePath();
    QTreeWidgetItem *item = m_dirItems.value(abs);
    if (item)
        return item;

    if (m_projectTree->topLevelItemCount() > 0) {
        QTreeWidgetItem *rootItem = m_projectTree->topLevelItem(0);
        if (QDir(rootItem->data(0, Qt::UserRole).toString()).absolutePath() == abs)
            return rootItem;
    }
    return nullptr;
}

// Add/remove the "已索引" mark on a tree node: bold + green + name suffix
void MainWindow::applyIndexedDirMark(const QString &dirPath, bool indexed)
{
    QTreeWidgetItem *item = dirItemFor(dirPath);
    if (!item)
        return;

    const QString name = item->data(0, Qt::UserRole + 1).toString();
    if (name.isEmpty())
        return;

    QFont font = item->font(0);
    font.setBold(indexed);
    item->setFont(0, font);

    if (indexed) {
        item->setForeground(0, QBrush(QColor(0x1a, 0x7f, 0x37)));
        item->setText(0, name + tr("  [Indexed]"));
        item->setToolTip(0, tr("This directory is indexed; right-click to remove its index"));
    } else {
        item->setForeground(0, QBrush());
        item->setText(0, name);
        item->setToolTip(0, QString());
    }
}

// Add/remove the "部分索引" mark on a tree node: blue + name suffix (only some subdirectories are indexed)
void MainWindow::applyPartialIndexedDirMark(const QString &dirPath, bool partial)
{
    QTreeWidgetItem *item = dirItemFor(dirPath);
    if (!item)
        return;

    const QString name = item->data(0, Qt::UserRole + 1).toString();
    if (name.isEmpty())
        return;

    QFont font = item->font(0);
    font.setBold(false);
    item->setFont(0, font);

    if (partial) {
        item->setForeground(0, QBrush(QColor(0x1d, 0x4e, 0xd8)));
        item->setText(0, name + tr("  [Partial index]"));
        item->setToolTip(0, tr("Only some of the subdirectories of this directory are indexed"));
    } else {
        item->setForeground(0, QBrush());
        item->setText(0, name);
        item->setToolTip(0, QString());
    }
}

// Stamp marks from the current index set when a node is created or expanded:
// with lazy loading refreshIndexedDirMarks() only sees created nodes, so ancestors are stamped when they appear,
// otherwise the 「已索引 / 部分索引」 marks would be lost
void MainWindow::applyDirMarkFor(const QString &dirPath)
{
    const QString abs = QDir(dirPath).absolutePath();
    if (m_indexingDir == abs)
        return; // the node being indexed keeps its text via setIndexingTarget
    if (m_markedDirs.contains(abs))
        applyIndexedDirMark(abs, true);
    else if (m_partialMarkedDirs.contains(abs))
        applyPartialIndexedDirMark(abs, true);
}

void MainWindow::refreshIndexedDirMarks()
{
    const QString rootAbs = QDir(m_projectRoot).absolutePath();

    // Fully indexed directories: explicit "添加索引" subdirectories, plus the project root for a full index
    QSet<QString> full;
    for (const QString &relative : std::as_const(m_indexedDirs)) {
        if (relative.isEmpty())
            continue;
        full.insert(QDir(QDir(m_projectRoot).absoluteFilePath(relative)).absolutePath());
    }
    if (m_projectFullyIndexed)
        full.insert(rootAbs);

    // Ancestors aggregate to "部分索引": with a full index every directory is covered, so nothing to mark
    QSet<QString> partial;
    if (!m_projectFullyIndexed) {
        for (const QString &abs : std::as_const(full)) {
            // Under lazy loading the ancestor node may not exist yet; aggregate anyway here:
            // marks are filtered by node existence when applied, and applyDirMarkFor adds them on creation
            QString parent = QFileInfo(abs).absolutePath();
            while (parent == rootAbs || parent.startsWith(rootAbs + QLatin1Char('/'))) {
                if (!full.contains(parent))
                    partial.insert(parent);
                if (parent == rootAbs)
                    break;
                const QString next = QFileInfo(parent).absolutePath();
                if (next == parent)
                    break;
                parent = next;
            }
        }
    }
    partial.subtract(full);

    // Drop stale marks first, then add new ones, avoiding a full tree walk
    for (const QString &abs : std::as_const(m_markedDirs)) {
        if (!full.contains(abs))
            applyIndexedDirMark(abs, false);
    }
    for (const QString &abs : std::as_const(m_partialMarkedDirs)) {
        if (!partial.contains(abs))
            applyPartialIndexedDirMark(abs, false);
    }
    for (const QString &abs : full) {
        if (dirItemFor(abs))
            applyIndexedDirMark(abs, true);
    }
    for (const QString &abs : partial) {
        if (dirItemFor(abs))
            applyPartialIndexedDirMark(abs, true);
    }

    m_markedDirs = full;
    m_partialMarkedDirs = partial;
}

// Mark the directory being indexed: "正在创建索引" next to the tree node, full path at the window bottom
void MainWindow::setIndexingTarget(const QString &dirPath)
{
    const QString abs = QDir(dirPath).absolutePath();
    if (m_indexingDir == abs)
        return;
    clearIndexingTarget();
    m_indexingDir = abs;

    if (QTreeWidgetItem *item = dirItemFor(abs)) {
        const QString name = item->data(0, Qt::UserRole + 1).toString();
        if (!name.isEmpty()) {
            QFont font = item->font(0);
            font.setBold(true);
            item->setFont(0, font);
            item->setForeground(0, QBrush(QColor(0x1d, 0x4e, 0xd8)));
            item->setText(0, name + QStringLiteral("  [") + tr("Creating index")
                                  + QLatin1Char(']'));
            item->setToolTip(0, tr("Creating index: %1").arg(abs));
        }
    }

    m_indexDirLabel->setText(tr("Creating index: %1").arg(abs));
    m_indexDirLabel->setToolTip(abs);
}

void MainWindow::clearIndexingTarget()
{
    if (m_indexingDir.isEmpty())
        return;

    const QString abs = m_indexingDir;
    m_indexingDir.clear();

    // Restore the node: back to "[已索引]" or "[部分索引]" when the directory is indexed
    if (dirItemFor(abs)) {
        if (m_markedDirs.contains(abs))
            applyIndexedDirMark(abs, true);
        else if (m_partialMarkedDirs.contains(abs))
            applyPartialIndexedDirMark(abs, true);
        else
            applyIndexedDirMark(abs, false);
    }

    m_indexDirLabel->clear();
    m_indexDirLabel->setToolTip(QString());
}

void MainWindow::indexCurrentFile()
{
    CodeEditor *editor = currentEditor();
    if (!editor || editor->filePath().isEmpty())
        return;

    const QString path = editor->filePath();
    if (!IndexBuilder::isIndexableFile(path))
        return;

    const QString fileName = QFileInfo(path).fileName();
    const bool creating = !currentFileIndexed();

    // force: this is an explicit user action, so files not yet indexed may be added
    reindexFile(path, /*persist=*/true, /*force=*/true);
    statusBar()->showMessage(creating ? tr("Index created: %1").arg(fileName)
                                      : tr("Reindexed: %1").arg(fileName),
                             5000);
    updateIndexActionState();
}

void MainWindow::refreshCurrentFileSymbols()
{
    m_symbolTree->clear();

    CodeEditor *editor = currentEditor();
    if (!editor)
        return;

    const QString path = editor->filePath();
    if (path.isEmpty())
        return;

    // Use in-memory index data to avoid calling libclang again on every file switch
    const QString relativePath =
        m_projectRoot.isEmpty() ? path : QDir(m_projectRoot).relativeFilePath(path);

    const QVector<int> rows = m_keywordRowsByFile.value(relativePath);
    for (int row : rows) {
        const KeywordRecord &record = m_keywords.at(row);
        auto *item = new QTreeWidgetItem(
            m_symbolTree, {record.name, record.kind, QString::number(record.line)});
        item->setData(2, Qt::UserRole, record.line);
    }

    // New items must be re-filtered by the current filter condition
    applySymbolFilter();

    for (int column = 0; column < m_symbolTree->columnCount(); ++column)
        m_symbolTree->resizeColumnToContents(column);
}

void MainWindow::applySymbolFilter()
{
    if (!m_symbolTree || !m_symbolFilter)
        return;
    const QString pattern = m_symbolFilter->text().trimmed();
    for (int i = 0; i < m_symbolTree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_symbolTree->topLevelItem(i);
        const bool visible = pattern.isEmpty()
            || item->text(0).contains(pattern, Qt::CaseInsensitive);
        item->setHidden(!visible);
    }
}

void MainWindow::revealLocation(const QString &relativeFile, int line, int column)
{
    if (relativeFile.isEmpty())
        return;

    const QString absolutePath = QDir(m_projectRoot).absoluteFilePath(relativeFile);
    QWidget *widget = editorFor(absolutePath);
    auto *editor = dynamic_cast<IEditor *>(widget);
    if (!editor)
        return;

    recordNavigation(relativeFile, line, column);
    m_tabs->setCurrentWidget(widget);
    editor->gotoPosition(line, column);
}

void MainWindow::recordCurrentPosition()
{
    auto *editor = dynamic_cast<IEditor *>(m_tabs->currentWidget());
    if (!editor || editor->filePath().isEmpty())
        return;

    const QString relative = m_projectRoot.isEmpty()
        ? editor->filePath()
        : QDir(m_projectRoot).relativeFilePath(editor->filePath());
    recordNavigation(relative, editor->currentLine(), editor->currentColumn());
}

