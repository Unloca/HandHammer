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
#include "WorkspaceCheckpoint.h"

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
#include <QVBoxLayout>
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

// With no file open, "save file" and "close file" are unavailable; images are a read-only preview
void MainWindow::updateFileActionsState()
{
    QWidget *current = m_tabs ? m_tabs->currentWidget() : nullptr;
    const bool hasFile = current != nullptr;
    const bool canSave = hasFile && !dynamic_cast<ImageViewer *>(current);
    if (m_saveAction)
        m_saveAction->setEnabled(canSave);
    if (m_closeFileAction)
        m_closeFileAction->setEnabled(hasFile);
}

// "修改历史" needs a project directory or in-memory records; "解释选中代码" needs a source file with a selection
void MainWindow::updateAiActionsState()
{
    const bool historyEnabled = !m_projectRoot.isEmpty() || !m_editHistory.isEmpty();
    if (m_aiHistoryAction)
        m_aiHistoryAction->setEnabled(historyEnabled);
    // Git projects use a hidden ref, non-git ones .handhammer/checkpoints; an existing dir is enough
    if (m_workspaceCheckpointAction)
        m_workspaceCheckpointAction->setEnabled(
            WorkspaceCheckpoint::isSupported(m_projectRoot));
    if (m_aiPanel)
        m_aiPanel->setHistoryEnabled(historyEnabled);

    bool explainEnabled = false;
    bool hasCodeFile = false;
    bool hasSelection = false;
    if (const CodeEditor *editor = currentEditor()) {
        const QString path = editor->filePath();
        hasCodeFile = !path.isEmpty();
        hasSelection = hasCodeFile && editor->textCursor().hasSelection();
        explainEnabled = hasCodeFile && isSourceCodeFile(path) && hasSelection;
    }
    if (m_aiExplainAction)
        m_aiExplainAction->setEnabled(explainEnabled);
    if (m_aiPanel) {
        // Attachment options match what can actually be fetched: grayed out without a text file/selection
        m_aiPanel->setSelectionAttachEnabled(hasSelection);
        m_aiPanel->setFileAttachEnabled(hasCodeFile);
    }
}

// Toolbar actions are grayed out by a two-level "project / file" state:
//   search, replace and their parameter panel depend on the project index; jumps need an open file
void MainWindow::updateToolbarState()
{
    const bool searchReady = !m_projectRoot.isEmpty() && !m_projectFiles.isEmpty();
    if (m_searchAction)
        m_searchAction->setEnabled(searchReady);
    if (m_replaceAction)
        m_replaceAction->setEnabled(searchReady);
    if (m_searchEdit)
        m_searchEdit->setEnabled(searchReady);
    // Ctrl+F follows the search box state: the shortcut is disabled when no project is open
    if (m_focusSearchAction)
        m_focusSearchAction->setEnabled(searchReady);
    if (m_searchScope)
        m_searchScope->setEnabled(searchReady);
    if (m_searchCase)
        m_searchCase->setEnabled(searchReady);
    if (m_searchWholeWord)
        m_searchWholeWord->setEnabled(searchReady);

    const QWidget *current = m_tabs ? m_tabs->currentWidget() : nullptr;
    const auto *editor = dynamic_cast<const IEditor *>(current);
    const bool hasFile = editor && !editor->filePath().isEmpty();
    if (m_gotoAction)
        m_gotoAction->setEnabled(hasFile);
    // Word wrap only makes sense for the text editor; hex/image tabs gray it out
    if (m_wordWrapAction)
        m_wordWrapAction->setEnabled(editor && editor->supportsWordWrap());

    // One-click build needs the project root and build directory; grayed out when no project is open
    if (m_verifyAction)
        m_verifyAction->setEnabled(!m_projectRoot.isEmpty());

    updateToggleActionText();
}

// The toggle shows "what clicking switches to": HEX in text mode, TXT in hex mode; images cannot toggle
void MainWindow::updateToggleActionText()
{
    if (!m_toggleAction)
        return;

    const QWidget *current = m_tabs ? m_tabs->currentWidget() : nullptr;
    const auto *editor = dynamic_cast<const IEditor *>(current);
    const bool hasFile = editor && !editor->filePath().isEmpty();
    if (!hasFile) {
        m_toggleAction->setEnabled(false);
        m_toggleAction->setText(tr("HEX(F10)"));
        if (m_imageZoomAction)
            m_imageZoomAction->setVisible(false);
        if (m_browserAction)
            m_browserAction->setVisible(false);
        return;
    }
    // Only HTML files (text or hex mode) show "browser(F11)"; other files hide it
    if (m_browserAction) {
        const bool htmlFile = isHtmlFile(editor->filePath());
        m_browserAction->setVisible(htmlFile);
        m_browserAction->setEnabled(htmlFile);
    }
    // Image tab: F10 switches to hex, the F9 button toggles between "original" and "preview"
    if (const auto *viewer = dynamic_cast<const ImageViewer *>(current)) {
        m_toggleAction->setEnabled(true);
        m_toggleAction->setText(tr("HEX(F10)"));
        if (m_imageZoomAction) {
            m_imageZoomAction->setVisible(true);
            // For a small image that fits the window, fit-to-window equals 1:1, so the toggle is pointless
            m_imageZoomAction->setEnabled(viewer->canToggleZoom());
            m_imageZoomAction->setText(viewer->isFitToWindow() ? tr("Actual Pixels(F9)")
                                                               : tr("Fit to Window(F9)"));
        }
        return;
    }
    if (m_imageZoomAction)
        m_imageZoomAction->setVisible(false);

    m_toggleAction->setEnabled(true);
    // After switching an image file to hex, F10 means "back to the image preview"
    if (editor && editor->isHex() && isImageFile(editor->filePath())) {
        m_toggleAction->setText(tr("Image(F10)"));
        return;
    }
    m_toggleAction->setText(editor && editor->isHex() ? tr("TXT(F10)") : tr("HEX(F10)"));
}

void MainWindow::toggleImageZoom()
{
    if (auto *viewer = qobject_cast<ImageViewer *>(m_tabs->currentWidget())) {
        if (viewer->isFitToWindow())
            viewer->zoomToActual();
        else
            viewer->zoomToFit();
    }
}

void MainWindow::formatCurrentCode()
{
    CodeEditor *editor = currentEditor();
    if (!editor || editor->filePath().isEmpty()) {
        statusBar()->showMessage(tr("Please open a file first"), 4000);
        return;
    }

    const QString path = editor->filePath();

    // Guide the user to install astyle when it is missing
    if (m_astylePath.isEmpty()) {
        QMessageBox::information(
            this, tr("Format Code"),
            tr("astyle (Artistic Style) was not found.\n\nPlease install it and try again, for"
               " example:\n    sudo apt install astyle\n\nOr download it from"
               " https://astyle.sourceforge.net."));
        return;
    }

    if (!isAstyleSupportedFile(path)) {
        statusBar()->showMessage(
            tr("The current file type is not supported by astyle: %1").arg(QFileInfo(path).suffix()), 5000);
        return;
    }

    // astyle works on the file on disk, so save unsaved changes first
    if (editor->isDirty()) {
        const SaveChoice choice = askSaveChanges(
            this, tr("Format Code"),
            tr("“%1” has unsaved changes and must be saved before formatting. Save now?")
                .arg(QFileInfo(path).fileName()),
            false);
        if (choice != SaveChoice::Save)
            return;

        QString saveError;
        if (!editor->saveFile(&saveError)) {
            statusBar()->showMessage(saveError, 8000);
            return;
        }
        m_aiController->invalidateToolCache();
    }

    // Try to parse the current code style first; if that fails, let the user type the astyle options
    QStringList args;
    const DetectedStyle style = detectCodeStyle(editor->toPlainText());
    bool fromDetection = style.ok;
    if (style.ok) {
        args = astyleArgsForStyle(style);
    } else {
        args = askAstyleArgs(this,
                             tr("Cannot detect the current code style automatically. Enter astyle options"
                                " manually:"),
                             QStringLiteral("--style=allman --indent=spaces=4 --suffix=none"));
        if (args.isEmpty())
            return;
    }

    // Record the cursor position so it can be restored after formatting
    const QTextCursor before = editor->textCursor();
    const int cursorLine = before.blockNumber();
    const int cursorColumn = before.positionInBlock();

    QString failure;
    for (int attempt = 0; attempt < 2; ++attempt) {
        QProcess process;
        process.start(m_astylePath, args + QStringList{path});
        if (!process.waitForStarted(5000)) {
            failure = tr("Cannot start astyle: %1").arg(m_astylePath);
            break;
        }
        if (!process.waitForFinished(30000)) {
            process.kill();
            process.waitForFinished(2000);
            failure = tr("astyle timed out");
            break;
        }

        const QString standardOut =
            QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
            failure.clear();
            break;
        }

        const QString standardErr = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        failure = tr("astyle failed (exit code %1).\n\n%2")
                      .arg(process.exitCode())
                      .arg(standardErr.isEmpty() ? standardOut : standardErr);

        // When astyle rejects the auto-parsed options, let the user specify them and retry once
        if (!fromDetection)
            break;
        fromDetection = false;
        args = askAstyleArgs(this,
                             tr("astyle rejected the auto-detected options:\n%1\n\nEdit them and retry:")
                                 .arg(args.join(QLatin1Char(' '))),
                             args.join(QLatin1Char(' ')));
        if (args.isEmpty()) {
            statusBar()->showMessage(tr("Code formatting cancelled"), 4000);
            return;
        }
    }

    if (!failure.isEmpty()) {
        QMessageBox::warning(this, tr("Format Code"), failure);
        return;
    }

    // astyle rewrote the file on disk; write the result back into the editor as "one undoable edit"
    // instead of calling loadFile (its internal setPlainText clears the undo stack, so Ctrl+Z could
    // not restore it)
    QFile formatted(path);
    if (!formatted.open(QIODevice::ReadOnly)) {
        statusBar()->showMessage(tr("Cannot read the formatting result: %1").arg(path), 8000);
        return;
    }
    const QString newText = QString::fromUtf8(formatted.readAll());
    formatted.close();

    {
        QTextCursor edit(editor->document());
        edit.beginEditBlock();
        edit.select(QTextCursor::Document);
        edit.insertText(newText);
        edit.endEditBlock();
    }
    // The disk content now matches the editor, so do not mark the file as modified
    editor->document()->setModified(false);

    // Restore the cursor line/column
    const int lastLine = qMax(0, editor->document()->blockCount() - 1);
    const int targetLine = qBound(0, cursorLine, lastLine);
    const QString lineText = editor->document()->findBlockByNumber(targetLine).text();
    QTextCursor cursor = editor->textCursor();
    cursor.movePosition(QTextCursor::Start);
    cursor.movePosition(QTextCursor::Down, QTextCursor::MoveAnchor, targetLine);
    cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor,
                        qBound(0, cursorColumn, lineText.size()));
    editor->setTextCursor(cursor);

    // Line numbers may have shifted, so reparse to keep the index consistent
    if (!m_projectRoot.isEmpty())
        reindexFile(path, /*persist=*/true);

    statusBar()->showMessage(
        tr("Formatted: %1 (%2)")
            .arg(QFileInfo(path).fileName(), args.join(QLatin1Char(' '))),
        6000);
}

// Sessions are stored per directory; the key generation rule is maintained in SessionStore
static QString sessionKey(const QString &dir)
{
    return SessionStore::sessionKey(dir);
}

// Save the panel widths on both sides for this directory: the left directory tree (directory window)
// and the right panel (including the AI assistant).
// Widths are recorded per directory, so switching projects restores each one's own habits instead of
// the construction-time defaults.
void MainWindow::saveDockLayout(const QString &root)
{
    if (root.isEmpty() || !m_projectDock || !m_sideDock)
        return;

    QSettings settings;
    const QString group = QStringLiteral("ui/dockLayout/%1").arg(sessionKey(root));
    settings.beginGroup(group);
    settings.setValue(QStringLiteral("projectDockWidth"), m_projectDock->width());
    settings.setValue(QStringLiteral("sideDockWidth"), m_sideDock->width());
    settings.endGroup();
}

void MainWindow::restoreDockLayout(const QString &root)
{
    if (root.isEmpty() || !m_projectDock || !m_sideDock)
        return;

    QSettings settings;
    const QString group = QStringLiteral("ui/dockLayout/%1").arg(sessionKey(root));
    // A directory never seen before falls back to the default layout instead of inheriting the previous widths
    const int projectWidth =
        settings.value(group + QStringLiteral("/projectDockWidth"), kDefaultProjectDockWidth)
            .toInt();
    const int sideWidth =
        settings.value(group + QStringLiteral("/sideDockWidth"), kDefaultSideDockWidth).toInt();
    if (projectWidth <= 0 || sideWidth <= 0)
        return;

    resizeDocks({m_projectDock, m_sideDock}, {projectWidth, sideWidth}, Qt::Horizontal);
}

// Save the current directory's session: opened tabs, current tab, cursor and editor mode per file
void MainWindow::saveSession()
{
    if (m_projectRoot.isEmpty())
        return;

    QVector<SessionFile> files;
    QString current;
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto *editor = dynamic_cast<IEditor *>(m_tabs->widget(i));
        if (!editor || editor->filePath().isEmpty())
            continue;
        SessionFile entry;
        entry.file = QDir(m_projectRoot).relativeFilePath(editor->filePath());
        entry.line = editor->currentLine();
        entry.column = editor->currentColumn();
        entry.hex = editor->isHex();
        if (auto *area = dynamic_cast<QAbstractScrollArea *>(m_tabs->widget(i)))
            entry.scroll = area->verticalScrollBar()->value();
        // Record a first line per mode: the active mode takes the live value, the other the stored one
        if (entry.hex)
            m_hexTopOffsets.insert(editor->filePath(), editor->topOffset());
        else
            m_textTopOffsets.insert(editor->filePath(), editor->topOffset());
        entry.textTop = m_textTopOffsets.value(editor->filePath(), -1);
        entry.hexTop = m_hexTopOffsets.value(editor->filePath(), -1);
        files.append(entry);
        if (m_tabs->currentWidget() == m_tabs->widget(i))
            current = entry.file;
    }

    QSettings settings;
    const QString group = QStringLiteral("sessions/%1").arg(sessionKey(m_projectRoot));
    settings.remove(group);
    settings.beginGroup(group);
    settings.setValue(QStringLiteral("path"), QDir(m_projectRoot).absolutePath());
    settings.setValue(QStringLiteral("current"), current);
    settings.beginWriteArray(QStringLiteral("files"), files.size());
    for (int i = 0; i < files.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("file"), files.at(i).file);
        settings.setValue(QStringLiteral("line"), files.at(i).line);
        settings.setValue(QStringLiteral("column"), files.at(i).column);
        settings.setValue(QStringLiteral("scroll"), files.at(i).scroll);
        settings.setValue(QStringLiteral("textTop"), files.at(i).textTop);
        settings.setValue(QStringLiteral("hexTop"), files.at(i).hexTop);
        settings.setValue(QStringLiteral("hex"), files.at(i).hex);
    }
    settings.endArray();
    settings.endGroup();
}

// Restore the session on reopen: open files in their original mode (text/hex), restore cursors, re-select the tab
void MainWindow::restoreSession(const QString &root)
{
    if (root.isEmpty())
        return;

    QSettings settings;
    const QString group = QStringLiteral("sessions/%1").arg(sessionKey(root));
    settings.beginGroup(group);
    const QString savedPath = settings.value(QStringLiteral("path")).toString();
    const QString current = settings.value(QStringLiteral("current")).toString();
    QVector<SessionFile> files;
    const int count = settings.beginReadArray(QStringLiteral("files"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        SessionFile entry;
        entry.file = settings.value(QStringLiteral("file")).toString();
        entry.line = settings.value(QStringLiteral("line"), 1).toInt();
        entry.column = settings.value(QStringLiteral("column"), 0).toInt();
        entry.scroll = settings.value(QStringLiteral("scroll"), 0).toInt();
        entry.textTop = settings.value(QStringLiteral("textTop"), -1).toInt();
        entry.hexTop = settings.value(QStringLiteral("hexTop"), -1).toInt();
        entry.hex = settings.value(QStringLiteral("hex")).toBool();
        if (!entry.file.isEmpty())
            files.append(entry);
    }
    settings.endArray();
    settings.endGroup();

    // When the directory was moved or rebuilt, the old relative paths are untrustworthy, so skip restoring
    if (savedPath.isEmpty() || QDir(savedPath).absolutePath() != QDir(root).absolutePath())
        return;

    QWidget *currentWidget = nullptr;
    for (const SessionFile &entry : files) {
        const QString absolute = QFileInfo(entry.file).isAbsolute()
            ? entry.file
            : QDir(root).absoluteFilePath(entry.file);
        if (!QFileInfo::exists(absolute))
            continue;

        // Restore each mode's stored first line, so later mode switches continue from the closing view
        if (entry.textTop >= 0)
            m_textTopOffsets.insert(absolute, entry.textTop);
        if (entry.hexTop >= 0)
            m_hexTopOffsets.insert(absolute, entry.hexTop);

        QWidget *widget = openEditor(absolute, entry.hex ? 1 : 0);
        if (!widget)
            continue;
        if (auto *editor = dynamic_cast<IEditor *>(widget))
            editor->gotoPosition(entry.line, entry.column);
        // Restore the scroll position (the first visible line); while the tab is still hidden the text
        // editor may not have computed its scroll range, so set it once and correct it again after
        // this layout pass
        if (auto *area = dynamic_cast<QAbstractScrollArea *>(widget)) {
            area->verticalScrollBar()->setValue(entry.scroll);
            if (entry.scroll > 0) {
                QTimer::singleShot(0, area, [area, scroll = entry.scroll]() {
                    area->verticalScrollBar()->setValue(scroll);
                });
            }
        }
        if (entry.file == current)
            currentWidget = widget;
    }

    if (currentWidget)
        m_tabs->setCurrentWidget(currentWidget);
}

void MainWindow::rememberRecentDir(const QString &dir)
{
    if (dir.isEmpty())
        return;
    SessionStore().remember(dir);
    rebuildRecentMenu();
}

QVector<MainWindow::RecentDirEntry> MainWindow::loadRecentDirs() const
{
    return SessionStore().loadRecentDirs();
}

void MainWindow::saveRecentDirs(const QVector<RecentDirEntry> &entries) const
{
    SessionStore().saveRecentDirs(entries);
}

void MainWindow::rebuildRecentMenu()
{
    if (!m_recentMenu)
        return;

    m_recentMenu->clear();
    const QVector<RecentDirEntry> entries = loadRecentDirs();

    if (entries.isEmpty()) {
        QAction *empty = m_recentMenu->addAction(tr("(No records)"));
        empty->setEnabled(false);
        return;
    }

    // At most 10 entries are listed in the menu
    const int shown = qMin(10, entries.size());
    for (int i = 0; i < shown; ++i) {
        const RecentDirEntry &entry = entries.at(i);
        const QString name = QDir(entry.path).dirName();
        QAction *action = m_recentMenu->addAction(name.isEmpty() ? entry.path : name);
        action->setToolTip(entry.path);
        connect(action, &QAction::triggered, this, [this, path = entry.path]() { openRecentDir(path); });
    }

    // Offer a "more..." entry when there are more than 10 records
    if (entries.size() > shown) {
        m_recentMenu->addSeparator();
        m_recentMenu->addAction(tr("More..."), this, &MainWindow::showAllRecentDirs);
    }
}

void MainWindow::openRecentDir(const QString &dir)
{
    if (!QFileInfo(dir).isDir()) {
        statusBar()->showMessage(tr("Directory does not exist: ") + dir, 6000);
        return;
    }
    openProjectDirectory(dir);
}

void MainWindow::showAllRecentDirs()
{
    const QVector<RecentDirEntry> entries = loadRecentDirs();
    if (entries.isEmpty()) {
        statusBar()->showMessage(tr("No recent directories"), 4000);
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Recent Directories"));
    dialog.resize(700, 400);

    auto *tree = new QTreeWidget(&dialog);
    tree->setColumnCount(3);
    tree->setHeaderLabels({tr("Directory"), tr("First Opened"),
                           tr("Last Opened")});
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    for (const RecentDirEntry &entry : entries) {
        auto *item = new QTreeWidgetItem(
            tree, {entry.path, entry.firstOpened, entry.lastOpened});
        item->setToolTip(0, entry.path);
    }
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    // Double-clicking a row is the same as confirming the selection
    connect(tree, &QTreeWidget::itemDoubleClicked, &dialog, &QDialog::accept);

    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(tree);
    layout->addWidget(buttons);

    if (tree->topLevelItemCount() > 0)
        tree->setCurrentItem(tree->topLevelItem(0));

    if (dialog.exec() != QDialog::Accepted)
        return;

    QTreeWidgetItem *selected = tree->currentItem();
    if (selected)
        openRecentDir(selected->text(0));
}

