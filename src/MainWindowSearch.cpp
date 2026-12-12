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

void MainWindow::recordNavigation(const QString &relativeFile, int line, int column)
{
    if (m_navRestoring || relativeFile.isEmpty())
        return;

    // Do not push a duplicate when it equals the current position
    if (m_navIndex >= 0 && m_navIndex < m_navHistory.size()) {
        const NavLocation &current = m_navHistory.at(m_navIndex);
        if (current.file == relativeFile && current.line == line && current.column == column)
            return;
    }

    // A new navigation position discards the history after the current one
    if (m_navIndex + 1 < m_navHistory.size())
        m_navHistory.remove(m_navIndex + 1, m_navHistory.size() - m_navIndex - 1);
    m_navHistory.append({relativeFile, line, column});
    m_navIndex = m_navHistory.size() - 1;
    updateNavActions();
}

void MainWindow::updateNavActions()
{
    if (m_backAction)
        m_backAction->setEnabled(m_navIndex > 0);
    if (m_forwardAction)
        m_forwardAction->setEnabled(m_navIndex >= 0 && m_navIndex + 1 < m_navHistory.size());
}

void MainWindow::navigateBack()
{
    if (m_navIndex <= 0) {
        statusBar()->showMessage(tr("No previous location to go back to"), 4000);
        return;
    }
    --m_navIndex;
    const NavLocation location = m_navHistory.at(m_navIndex);
    m_navRestoring = true;
    revealLocation(location.file, location.line, location.column);
    m_navRestoring = false;
    updateNavActions();
    statusBar()->showMessage(
        tr("Back: %1 : %2").arg(location.file).arg(location.line), 4000);
}

void MainWindow::navigateForward()
{
    if (m_navIndex < 0 || m_navIndex + 1 >= m_navHistory.size())
        return;
    ++m_navIndex;
    const NavLocation location = m_navHistory.at(m_navIndex);
    m_navRestoring = true;
    revealLocation(location.file, location.line, location.column);
    m_navRestoring = false;
    updateNavActions();
    statusBar()->showMessage(
        tr("Forward: %1 : %2").arg(location.file).arg(location.line), 4000);
}

void MainWindow::openKeyword(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QModelIndex sourceIndex = m_keywordProxy->mapToSource(index);
    const int row = sourceIndex.row();
    if (row < 0 || row >= m_keywords.size())
        return;

    const KeywordRecord &record = m_keywords.at(row);
    recordCurrentPosition();
    revealLocation(record.file, record.line);
    statusBar()->showMessage(
        tr("%1 : %2 — %3").arg(record.file).arg(record.line).arg(record.name), 5000);
}

void MainWindow::openFileFromList(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QString relative = m_fileProxy->mapToSource(index).data(Qt::DisplayRole).toString();
    recordCurrentPosition();
    revealLocation(relative, 1);
    statusBar()->showMessage(tr("Opened: %1").arg(relative), 5000);
}

void MainWindow::openSearchResult(QTreeWidgetItem *item, int /*column*/)
{
    if (!item)
        return;

    const QString relative = item->data(0, Qt::UserRole).toString();
    const int line = item->data(1, Qt::UserRole).toInt();
    recordCurrentPosition();
    revealLocation(relative, line);
}

void MainWindow::showSearchResults(const QString &title, const QVector<SearchHit> &hits)
{
    m_searchTree->clear();
    for (const SearchHit &hit : hits) {
        auto *item = new QTreeWidgetItem(
            m_searchTree, {hit.file, QString::number(hit.line), hit.text});
        item->setData(0, Qt::UserRole, hit.file);
        item->setData(1, Qt::UserRole, hit.line);
    }
    for (int column = 0; column < m_searchTree->columnCount(); ++column)
        m_searchTree->resizeColumnToContents(column);

    const int searchTab = m_sideTabs->indexOf(m_searchTree);
    if (searchTab >= 0) {
        m_sideTabs->setTabText(searchTab, tr("Search Results"));
        m_sideTabs->setTabToolTip(searchTab, title);
    }
    // Switching to the search results is a programmatic action and must not overwrite the panel the
    // user last chose manually
    m_suppressPanelPersist = true;
    m_sideTabs->setCurrentWidget(m_searchTree);
    m_suppressPanelPersist = false;
}

// Prototypes/declarations usually live in headers, definitions in implementation files
static bool isHeaderFile(const QString &file)
{
    return file.endsWith(QLatin1String(".h"), Qt::CaseInsensitive)
        || file.endsWith(QLatin1String(".hpp"), Qt::CaseInsensitive)
        || file.endsWith(QLatin1String(".hh"), Qt::CaseInsensitive);
}

void MainWindow::jumpToSymbol(const QString &word, bool preferPrototype)
{
    if (word.isEmpty())
        return;

    const QVector<int> rows = m_keywordRowsByName.value(word);
    if (rows.isEmpty()) {
        // An old index may not have covered struct fields; fall back to resolving the member
        // definition from the object type on the current line
        if (!preferPrototype && jumpToMemberDefinition(word))
            return;
        statusBar()->showMessage(tr("\"%1\" not found in the index").arg(word), 6000);
        return;
    }

    // Prototypes prefer headers, definitions prefer implementation files; fall back to the other
    // category when no such location exists
    QVector<int> preferred;
    QVector<int> fallback;
    for (int row : rows) {
        if (isHeaderFile(m_keywords.at(row).file) == preferPrototype)
            preferred.append(row);
        else
            fallback.append(row);
    }
    const QVector<int> candidates = preferred.isEmpty() ? fallback : preferred;
    const QString action = preferPrototype ? tr("Prototype") : tr("Definition");

    // Push the current cursor position first, so "back" can return to the line before the jump
    recordCurrentPosition();

    // A single match is jumped to directly
    if (candidates.size() == 1) {
        const KeywordRecord &record = m_keywords.at(candidates.first());
        revealLocation(record.file, record.line);
        statusBar()->showMessage(
            tr("Go to %1: %2 — %3 : %4")
                .arg(action, record.name, record.file)
                .arg(record.line),
            6000);
        return;
    }

    // Multiple matches are listed for the user to pick; never jump automatically
    QVector<SearchHit> hits;
    hits.reserve(candidates.size());
    for (int row : candidates) {
        const KeywordRecord &r = m_keywords.at(row);
        SearchHit hit;
        hit.file = r.file;
        hit.line = r.line;
        hit.text = QStringLiteral("%1  [%2]").arg(r.name, r.kind);
        hits.append(hit);
    }
    showSearchResults(
        tr("%2 for \"%1\" (%3 matches)").arg(word, action).arg(hits.size()), hits);
    statusBar()->showMessage(tr("Found %2 %3 for \"%1\". Choose one from the list above.")
                                 .arg(word)
                                 .arg(hits.size())
                                 .arg(action),
                             8000);
}

// Fallback when the index does not cover fields: take obj.member / obj->member from the current
// line, then resolve the member line from the struct definition of the object's declared type and
// jump there.
bool MainWindow::jumpToMemberDefinition(const QString &word)
{
    auto *editor = dynamic_cast<CodeEditor *>(m_tabs->currentWidget());
    if (!editor || m_projectRoot.isEmpty() || word.isEmpty())
        return false;

    const QTextCursor cursor = editor->textCursor();
    const QString line = cursor.block().text();
    const QRegularExpression access(
        QStringLiteral("([A-Za-z_][A-Za-z0-9_]*)\\s*(?:->|\\.)\\s*%1\\b")
            .arg(QRegularExpression::escape(word)));

    // The cursor may sit inside the word, so take the nearest object access before it
    QString object;
    QRegularExpressionMatchIterator it = access.globalMatch(line);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        if (match.capturedStart() > cursor.positionInBlock())
            break;
        object = match.captured(1);
    }
    if (object.isEmpty())
        return false;

    QString file;
    int lineNumber = 0;
    if (!MemberCompletion::locate(m_keywords, m_projectRoot, object, word, &file, &lineNumber))
        return false;

    recordCurrentPosition();
    revealLocation(file, lineNumber);
    statusBar()->showMessage(
        tr("Go to member definition: %1.%2 — %3 : %4").arg(object, word, file).arg(lineNumber), 6000);
    return true;
}

void MainWindow::gotoDefinition(const QString &word)
{
    jumpToSymbol(word, /*preferPrototype=*/false);
}

void MainWindow::gotoPrototype(const QString &word)
{
    jumpToSymbol(word, /*preferPrototype=*/true);
}

void MainWindow::findCallers(const QString &word)
{
    if (word.isEmpty() || m_projectRoot.isEmpty())
        return;

    if (m_projectFiles.isEmpty()) {
        statusBar()->showMessage(tr("The index is not ready yet. Please try again later."), 5000);
        return;
    }

    const QString root = m_projectRoot;
    const QStringList files = m_projectFiles;
    statusBar()->showMessage(tr("Searching for callers of \"%1\"...").arg(word), 5000);

    // The search runs in the global thread pool; on window close this flag makes it stop early
    const QSharedPointer<IndexBuilder::CancelFlag> cancel(new IndexBuilder::CancelFlag);
    m_searchCancels.append(cancel);

    auto *watcher = new QFutureWatcher<QVector<SearchHit>>(this);
    connect(watcher, &QFutureWatcher<QVector<SearchHit>>::finished, this,
            [this, watcher, word, root, cancel]() {
        const QVector<SearchHit> hits = watcher->result();
        watcher->deleteLater();
        m_searchCancels.removeOne(cancel);
        // Directory switched or closed: hits from the old directory must not be written into the
        // current project's search panel
        if (cancel->isCanceled() || root != m_projectRoot)
            return;

        // Drop the symbol's own definition/declaration lines; what remains are the call sites
        QSet<QString> definitionKeys;
        const QVector<int> rows = m_keywordRowsByName.value(word);
        for (int row : rows) {
            const KeywordRecord &record = m_keywords.at(row);
            definitionKeys.insert(QStringLiteral("%1:%2").arg(record.file).arg(record.line));
        }

        QVector<SearchHit> callers;
        callers.reserve(hits.size());
        for (const SearchHit &hit : hits) {
            const QString key = QStringLiteral("%1:%2").arg(hit.file).arg(hit.line);
            if (definitionKeys.contains(key))
                continue;
            callers.append(hit);
        }

        showSearchResults(tr("Callers of \"%1\" (%2)").arg(word).arg(callers.size()),
                          callers);
        statusBar()->showMessage(
            tr("\"%1\" has %2 caller(s)").arg(word).arg(callers.size()), 8000);
    });
    watcher->setFuture(QtConcurrent::run(
        [root, files, word, cancel]() {
            return IndexBuilder::searchWord(root, files, word, 2000, cancel.data());
        }));
}

void MainWindow::openSymbol(QTreeWidgetItem *item, int /*column*/)
{
    if (!item)
        return;

    CodeEditor *editor = currentEditor();
    if (!editor)
        return;

    const int line = item->data(2, Qt::UserRole).toInt();
    editor->gotoLine(line);
    statusBar()->showMessage(
        QStringLiteral("%1 : %2").arg(QFileInfo(editor->filePath()).fileName()).arg(line), 5000);
}

QStringList MainWindow::filesForSearchScope(const QString &scope, QString *error) const
{
    if (m_projectRoot.isEmpty() || m_projectFiles.isEmpty()) {
        if (error)
            *error = tr("The project index is not ready yet. Please try again later.");
        return {};
    }

    if (scope == tr("All Files"))
        return m_projectFiles;

    auto *editor = dynamic_cast<IEditor *>(m_tabs->currentWidget());
    if (!editor || editor->filePath().isEmpty()) {
        if (error)
            *error = tr("Please open a file first");
        return {};
    }

    const QDir root(m_projectRoot);
    const QString relative = root.relativeFilePath(editor->filePath());

    if (scope == tr("Current File"))
        return {relative};

    // Current subdirectory: all files in the directory of the current file
    QString prefix = QFileInfo(relative).path();
    if (prefix == QLatin1String("."))
        prefix.clear();

    QStringList files;
    for (const QString &file : m_projectFiles) {
        if (prefix.isEmpty() || file == relative
            || file.startsWith(prefix + QLatin1Char('/')))
            files.append(file);
    }
    return files;
}

static bool isSearchWordChar(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}

// Whole-word match: neither side of the hit may touch a word character
static bool isWholeWordMatch(const QTextCursor &match)
{
    QTextDocument *document = match.document();
    const int start = match.selectionStart();
    const int end = match.selectionEnd();
    if (start > 0 && isSearchWordChar(document->characterAt(start - 1)))
        return false;
    if (end < document->characterCount() - 1 && isSearchWordChar(document->characterAt(end)))
        return false;
    return true;
}

// F3: with the scope "current file" (「当前文件」), a selection or the word under the cursor first fills
// and selects in the search box (no jump this time), and when the search box already holds the same
// word the next hit in the current file is selected; with the scope "current subdirectory/all
// files" (「当前子目录/所有文件」), a project-wide search runs directly with the search box content (or
// the selection/word under the cursor when empty).
void MainWindow::searchAction()
{
    // With a multi-file scope, F3 should search the whole project rather than jump within the current file
    const bool projectScope =
        m_searchScope && m_searchScope->currentText() != tr("Current File");

    // When the search box has content and focus, F3 finds the next hit in the current file instead of
    // overwriting the word the user just typed with the word under the editor cursor
    if (m_searchEdit->hasFocus() && !m_searchEdit->text().isEmpty()) {
        if (projectScope)
            runSearch();
        else
            findNextInEditor();
        return;
    }

    CodeEditor *editor = currentEditor();
    if (!editor) {
        runSearch(); // in hex mode and other cases without a text cursor, keep the full-text search
        return;
    }

    QTextCursor cursor = editor->textCursor();
    const bool fromSelection = cursor.hasSelection();
    QString target = cursor.selectedText();
    if (!fromSelection) {
        cursor.select(QTextCursor::WordUnderCursor);
        target = cursor.selectedText();
        // Whitespace or punctuation under the cursor is not a word, so blanks never reach the search box
        bool hasWordChar = false;
        for (const QChar ch : target) {
            if (isSearchWordChar(ch)) {
                hasWordChar = true;
                break;
            }
        }
        if (!hasWordChar)
            target.clear();
    }

    if (!target.isEmpty() && target != m_searchEdit->text()) {
        m_searchEdit->setText(target);
        if (!fromSelection) {
            QTextCursor word = editor->textCursor();
            word.select(QTextCursor::WordUnderCursor);
            editor->setTextCursor(word);
        }
        if (projectScope) {
            runSearch();
            return;
        }
        editor->setFocus();
        return;
    }

    // Neither a selection nor on a word: keep the original full-text search behavior
    if (target.isEmpty()) {
        runSearch();
        return;
    }

    // With a multi-file scope, search the whole project with the search box content
    if (projectScope) {
        runSearch();
        return;
    }

    if (!findTextInEditor(m_searchEdit->text(), true))
        statusBar()->showMessage(
            tr("No match for \"%1\" in the current file").arg(m_searchEdit->text()), 4000);
}

// Ctrl+F: move focus to the toolbar's "search text" (「搜索内容」) edit box, keeping the previous term
// and selecting it all so typing replaces it. Only focuses; no search is triggered (Enter goes through
// returnPressed to runSearch).
// With no project/file the search box is disabled (see updateToolbarState), so this action is greyed
// out and never fires.
void MainWindow::focusSearchEdit()
{
    if (!m_searchEdit || !m_searchEdit->isEnabled())
        return;
    m_searchEdit->setFocus(Qt::ShortcutFocusReason);
    m_searchEdit->selectAll();
}

// F4: jump to the previous match in the current file and select it
void MainWindow::findPreviousInEditor()
{
    const QString text = m_searchEdit->text();
    if (text.isEmpty()) {
        statusBar()->showMessage(tr("Please enter search text"), 4000);
        m_searchEdit->setFocus();
        return;
    }
    if (!currentEditor()) {
        statusBar()->showMessage(tr("Search is not supported in hex mode"), 4000);
        return;
    }

    // From the search box, keep focus there after the jump so typing stays out of the source
    const bool keepSearchFocus = m_searchEdit->hasFocus();
    if (!findTextInEditor(text, false)) {
        statusBar()->showMessage(tr("No match for \"%1\" in the current file").arg(text), 4000);
        return;
    }
    if (keepSearchFocus)
        m_searchEdit->setFocus();
}

// F3: jump to the next match in the current file and select it
void MainWindow::findNextInEditor()
{
    const QString text = m_searchEdit->text();
    if (text.isEmpty()) {
        statusBar()->showMessage(tr("Please enter search text"), 4000);
        m_searchEdit->setFocus();
        return;
    }
    if (!currentEditor()) {
        statusBar()->showMessage(tr("Search is not supported in hex mode"), 4000);
        return;
    }

    // From the search box, keep focus there after the jump to keep editing the term for F3/F4
    const bool keepSearchFocus = m_searchEdit->hasFocus();
    if (!findTextInEditor(text, true)) {
        statusBar()->showMessage(tr("No match for \"%1\" in the current file").arg(text), 4000);
        return;
    }
    if (keepSearchFocus)
        m_searchEdit->setFocus();
}

bool MainWindow::findTextInEditor(const QString &text, bool forward, int fromLine)
{
    CodeEditor *editor = currentEditor();
    if (!editor || text.isEmpty())
        return false;

    QTextDocument *document = editor->document();
    QTextDocument::FindFlags flags;
    if (m_searchCase->isChecked())
        flags |= QTextDocument::FindCaseSensitively;
    if (!forward)
        flags |= QTextDocument::FindBackward;
    const bool wholeWord = m_searchWholeWord->isChecked();

    auto findFrom = [&](const QTextCursor &from) {
        QTextCursor match = document->find(text, from, flags);
        while (!match.isNull() && wholeWord && !isWholeWordMatch(match)) {
            match = document->find(text,
                                   forward ? match.selectionEnd() : match.selectionStart(),
                                   flags);
        }
        return match;
    };

    QTextCursor position;
    if (fromLine > 0) {
        QTextBlock block = document->findBlockByLineNumber(fromLine - 1);
        if (!block.isValid())
            return false;
        position = QTextCursor(block);
        position.movePosition(QTextCursor::StartOfBlock);
    } else {
        position = editor->textCursor();
        if (position.hasSelection())
            position.setPosition(forward ? position.selectionEnd() : position.selectionStart());
    }

    QTextCursor match = findFrom(position);
    if (match.isNull() && fromLine <= 0) {
        // After reaching the end/start of the document, continue from the other end for wrapping
        QTextCursor edge(document);
        if (forward)
            edge.movePosition(QTextCursor::Start);
        else
            edge.movePosition(QTextCursor::End);
        match = findFrom(edge);
    }
    if (match.isNull())
        return false;
    if (fromLine > 0 && match.blockNumber() != fromLine - 1)
        return false;

    editor->setTextCursor(match);
    editor->centerCursor();
    editor->setFocus();
    return true;
}

void MainWindow::revealSearchHit(const SearchHit &hit, const QString &text)
{
    if (hit.file.isEmpty())
        return;

    const QString absolutePath = QDir(m_projectRoot).absoluteFilePath(hit.file);
    QWidget *widget = editorFor(absolutePath);
    auto *editor = qobject_cast<CodeEditor *>(widget);
    if (!editor)
        return;

    // editorFor only returns an existing tab for an already open file and does not guarantee it is current
    m_tabs->setCurrentWidget(widget);
    recordNavigation(hit.file, hit.line, 0);
    editor->gotoPosition(hit.line, 0);

    // Same as F3 from the search box: after highlighting, return focus to the search box for further edits
    const bool keepSearchFocus = m_searchEdit && m_searchEdit->hasFocus();
    if (!text.isEmpty())
        findTextInEditor(text, true, hit.line);
    if (keepSearchFocus)
        m_searchEdit->setFocus();
}

void MainWindow::runSearch()
{
    const QString text = m_searchEdit->text();
    if (text.isEmpty()) {
        statusBar()->showMessage(tr("Please enter search text"), 4000);
        m_searchEdit->setFocus();
        return;
    }

    QString error;
    const QString scope = m_searchScope->currentText();
    const QStringList files = filesForSearchScope(scope, &error);
    if (files.isEmpty()) {
        statusBar()->showMessage(error.isEmpty() ? tr("No files to search") : error, 5000);
        return;
    }

    SearchOptions options;
    options.caseSensitive = m_searchCase->isChecked();
    options.wholeWord = m_searchWholeWord->isChecked();

    const QString root = m_projectRoot;
    statusBar()->showMessage(
        tr("Searching for \"%2\" in [%1]...").arg(scope, text), 5000);

    const QSharedPointer<IndexBuilder::CancelFlag> cancel(new IndexBuilder::CancelFlag);
    m_searchCancels.append(cancel);

    auto *watcher = new QFutureWatcher<QVector<SearchHit>>(this);
    connect(watcher, &QFutureWatcher<QVector<SearchHit>>::finished, this,
            [this, watcher, text, scope, root, cancel]() {
                const QVector<SearchHit> hits = watcher->result();
                watcher->deleteLater();
                m_searchCancels.removeOne(cancel);
                // Directory switched or closed: hits from the old directory must not be written into the
                // current project's search panel
                if (cancel->isCanceled() || root != m_projectRoot)
                    return;

                showSearchResults(
                    tr("Search \"%1\" (%2, %3 matches)").arg(text, scope).arg(hits.size()),
                    hits);
                // After the Enter search, locate and select the first match like F3 does; the results
                // panel stays on the "search results" page.
                if (!hits.isEmpty()) {
                    if (QTreeWidgetItem *first = m_searchTree->topLevelItem(0)) {
                        m_searchTree->setCurrentItem(first);
                        m_searchTree->scrollToItem(first);
                    }
                    revealSearchHit(hits.first(), text);
                }
                statusBar()->showMessage(
                    tr("\"%1\" matched %2 time(s)").arg(text).arg(hits.size()), 8000);
            });
    watcher->setFuture(QtConcurrent::run(
        [root, files, text, options, cancel]() {
            return IndexBuilder::searchText(root, files, text, options, cancel.data());
        }));
}

void MainWindow::showReplaceDialog()
{
    // Modeless dialog: the editor stays usable while open, and replacements can be undone with Ctrl+Z
    if (!m_replaceDialog) {
        m_replaceDialog = new QDialog(this);
        m_replaceDialog->setWindowTitle(tr("Replace"));

        auto *findEdit = new QLineEdit(m_searchEdit->text(), m_replaceDialog);
        findEdit->setClearButtonEnabled(true);
        findEdit->setMinimumWidth(280);
        m_replaceFindEdit = findEdit;

        auto *replaceEdit = new QLineEdit(m_replaceDialog);
        replaceEdit->setClearButtonEnabled(true);

        auto *scopeBox = new QComboBox(m_replaceDialog);
        scopeBox->addItems({tr("Current File"), tr("Current Subdirectory"),
                            tr("All Files")});
        scopeBox->setCurrentIndex(m_searchScope->currentIndex()); // default to the toolbar's search scope

        auto *caseBox = new QCheckBox(tr("Case Sensitive"), m_replaceDialog);
        caseBox->setChecked(m_searchCase->isChecked());
        auto *wordBox = new QCheckBox(tr("Whole Word"), m_replaceDialog);
        wordBox->setChecked(m_searchWholeWord->isChecked());

        auto *form = new QFormLayout;
        form->addRow(tr("Find"), findEdit);
        form->addRow(tr("Replace with"), replaceEdit);
        form->addRow(tr("Scope"), scopeBox);

        auto *optionsRow = new QHBoxLayout;
        optionsRow->addWidget(caseBox);
        optionsRow->addWidget(wordBox);
        optionsRow->addStretch();

        auto *replaceNextButton = new QPushButton(tr("Replace Next"), m_replaceDialog);
        replaceNextButton->setDefault(true);
        auto *replaceAllButton = new QPushButton(tr("Replace All"), m_replaceDialog);
        auto *closeButton = new QPushButton(tr("Close"), m_replaceDialog);

        auto *buttonRow = new QHBoxLayout;
        buttonRow->addStretch();
        buttonRow->addWidget(replaceNextButton);
        buttonRow->addWidget(replaceAllButton);
        buttonRow->addWidget(closeButton);

        auto *layout = new QVBoxLayout(m_replaceDialog);
        layout->addLayout(form);
        layout->addLayout(optionsRow);
        layout->addLayout(buttonRow);

        connect(closeButton, &QPushButton::clicked, m_replaceDialog, &QDialog::close);
        connect(replaceNextButton, &QPushButton::clicked, m_replaceDialog,
                [this, findEdit, replaceEdit, caseBox, wordBox]() {
                    replaceNextInCurrentFile(findEdit->text(), replaceEdit->text(),
                                             caseBox->isChecked(), wordBox->isChecked());
                });
        connect(replaceAllButton, &QPushButton::clicked, m_replaceDialog,
                [this, findEdit, replaceEdit, scopeBox, caseBox, wordBox]() {
                    replaceAllInScope(findEdit->text(), replaceEdit->text(),
                                      scopeBox->currentText(), caseBox->isChecked(),
                                      wordBox->isChecked());
                });
    }

    m_replaceDialog->show();
    m_replaceDialog->raise();
    m_replaceDialog->activateWindow();
    m_replaceFindEdit->setFocus();
    m_replaceFindEdit->selectAll();
}

void MainWindow::replaceNextInCurrentFile(const QString &find, const QString &replace,
                                          bool caseSensitive, bool wholeWord)
{
    CodeEditor *editor = currentEditor();
    if (!editor || editor->filePath().isEmpty()) {
        statusBar()->showMessage(tr("Open a file in the text editor first"), 4000);
        return;
    }
    if (find.isEmpty()) {
        statusBar()->showMessage(tr("Please enter text to find"), 4000);
        return;
    }

    QTextDocument::FindFlags flags;
    if (caseSensitive)
        flags |= QTextDocument::FindCaseSensitively;
    if (wholeWord)
        flags |= QTextDocument::FindWholeWords;

    // If the current selection is exactly the previous match, continue from its end, so the same spot
    // is not replaced over and over
    QTextCursor cursor = editor->textCursor();
    if (cursor.hasSelection())
        cursor.setPosition(cursor.selectionEnd());
    editor->setTextCursor(cursor);

    if (!editor->find(find, flags)) {
        // Not found: wrap around to the start of the document and try once more
        editor->setTextCursor(QTextCursor(editor->document()));
        if (!editor->find(find, flags)) {
            statusBar()->showMessage(tr("\"%1\" not found").arg(find), 4000);
            return;
        }
    }

    QTextCursor selection = editor->textCursor();
    selection.insertText(replace); // with a selection, insertText replaces the selected text
    editor->setTextCursor(selection);
    statusBar()->showMessage(tr("Replaced 1 occurrence"), 3000);
}

void MainWindow::replaceAllInScope(const QString &find, const QString &replace, const QString &scope,
                                   bool caseSensitive, bool wholeWord)
{
    if (find.isEmpty()) {
        statusBar()->showMessage(tr("Please enter text to find"), 4000);
        return;
    }

    QString error;
    const QStringList files = filesForSearchScope(scope, &error);
    if (files.isEmpty()) {
        statusBar()->showMessage(error.isEmpty() ? tr("No files to replace in") : error, 5000);
        return;
    }

    const QDir root(m_projectRoot);
    int changedFiles = 0;
    int totalReplacements = 0;
    QStringList changedPaths;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    int unsavedEditors = 0;
    for (const QString &relativeFile : files) {
        const QString absolute = root.absoluteFilePath(relativeFile);
        IEditor *open = m_openEditors.value(absolute);

        if (open && open->isHex()) // files open in hex editing do not take part in text replacement
            continue;

        if (auto *code = dynamic_cast<CodeEditor *>(open)) {
            // Already-open text file: replace the matching text in place inside the document instead of
            // rewriting it whole. A whole-document select(Document) + insertText would push the editor
            // cursor to the end of the file.
            QTextDocument *document = code->document();
            QTextDocument::FindFlags flags;
            if (caseSensitive)
                flags |= QTextDocument::FindCaseSensitively;
            if (wholeWord)
                flags |= QTextDocument::FindWholeWords;

            int hits = 0;
            QTextCursor editBlock(document);
            editBlock.beginEditBlock(); // replace-all counts as one undoable edit
            QTextCursor search(document);
            search.movePosition(QTextCursor::Start);
            QTextCursor match = document->find(find, search, flags);
            while (!match.isNull()) {
                match.insertText(replace);
                ++hits;
                match = document->find(find, match, flags);
            }
            editBlock.endEditBlock();

            if (hits == 0)
                continue;
            totalReplacements += hits;
            ++changedFiles;
            ++unsavedEditors;
            continue; // not written to disk; the index refreshes on save
        }
        if (open) // other editor types are skipped
            continue;

        QFile file(absolute);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        DecodedTextFile meta = decodeTextFile(file.readAll());
        file.close();

        const int hits = replaceAllInText(meta.text, find, replace, caseSensitive, wholeWord);
        if (hits == 0)
            continue;

        if (!safeWriteFile(absolute, encodeTextFile(meta.text, meta))) {
            statusBar()->showMessage(tr("Failed to write file: %1").arg(absolute), 5000);
            continue;
        }
        totalReplacements += hits;
        ++changedFiles;
        changedPaths.append(absolute); // written to disk; the index refreshes later
    }
    QApplication::restoreOverrideCursor();

    // Replacement may shift line numbers and symbols, so refresh the index of the affected files (every
    // supported language is re-parsed)
    if (!m_projectRoot.isEmpty() && !changedPaths.isEmpty()) {
        for (const QString &path : changedPaths)
            reindexFile(path, /*persist=*/false);
        persistIndex();
    }

    if (totalReplacements == 0) {
        statusBar()->showMessage(tr("No replaceable content found"), 5000);
    } else {
        QString message = tr("Replace all complete: %1 occurrence(s) in %2 file(s)")
                              .arg(totalReplacements)
                              .arg(changedFiles);
        if (unsavedEditors > 0)
            message += tr(" (%1 open file(s) can be undone with Ctrl+Z)").arg(unsavedEditors);
        statusBar()->showMessage(message, 8000);
    }
}

void MainWindow::gotoLineDialog()
{
    auto *editor = dynamic_cast<IEditor *>(m_tabs->currentWidget());
    if (!editor) {
        statusBar()->showMessage(tr("Please open a file first"), 4000);
        return;
    }

    bool ok = false;
    const int line = QInputDialog::getInt(this, tr("Go to Line"),
                                          tr("Line number: "), 1, 1, 100000000, 1, &ok);
    if (!ok)
        return;

    editor->gotoLine(line);
    statusBar()->showMessage(tr("Jumped to line %1").arg(line), 4000);
}

void MainWindow::toggleWordWrap(bool enabled)
{
    QSettings().setValue(QStringLiteral("editor/wordWrap"), enabled);
    // Hex and image editors do not support word wrap; the default IEditor implementation ignores it
    for (IEditor *editor : m_openEditors)
        editor->setWordWrapEnabled(enabled);
}

void MainWindow::toggleEditorMode()
{
    QWidget *old = m_tabs->currentWidget();
    auto *oldEditor = dynamic_cast<IEditor *>(old);
    if (!oldEditor || oldEditor->filePath().isEmpty()) {
        statusBar()->showMessage(tr("Please open a file first"), 4000);
        return;
    }

    const QString path = oldEditor->filePath();

    // Ask first when there are unsaved changes, so they are not lost after the switch
    if (oldEditor->isDirty()) {
        const SaveChoice choice = askSaveChanges(
            this, tr("Switch Editor"),
            tr("“%1” has unsaved changes that will be lost. Save first?")
                .arg(QFileInfo(path).fileName()),
            true);
        if (choice == SaveChoice::Cancel)
            return;
        if (choice == SaveChoice::Save) {
            QString error;
            if (!oldEditor->saveFile(&error)) {
                statusBar()->showMessage(error, 8000);
                return;
            }
            if (!oldEditor->isHex() && !m_projectRoot.isEmpty())
                reindexFile(path, /*persist=*/true);
        }
    }

    const bool fromHex = oldEditor->isHex();
    const bool fromImage = dynamic_cast<ImageViewer *>(old) != nullptr;
    const int mode = fromHex ? 0 : 1; // target: 0 text editor (image files go to the preview), 1 hex editor
    // Remember the file byte offset of the cursor, so it lands on the same character after switching
    const int byteOffset = oldEditor->cursorOffset();
    // Record the first line this mode shows, so the same view is restored when switching back
    const int topOffset = oldEditor->topOffset();
    (fromHex ? m_hexTopOffsets : m_textTopOffsets).insert(path, topOffset);
    // The hex-side cursor is tracked separately: when switching back from an image the source editor
    // has no convertible cursor
    if (fromHex)
        m_hexCursorOffsets.insert(path, byteOffset);
    // Before switching from an image to hex, remember the zoom and scroll position for restoring later
    if (auto *viewer = dynamic_cast<ImageViewer *>(old))
        m_imageViewStates.insert(path, viewer->viewState());
    const int index = m_tabs->indexOf(old);

    // Close the old editor, release the path registration, then reopen as the other type
    m_openEditors.remove(path);
    m_tabs->removeTab(index);
    old->deleteLater();

    QWidget *widget = openEditor(path, mode);
    if (!widget)
        return;

    m_tabs->setCurrentWidget(widget);
    if (auto *editor = dynamic_cast<IEditor *>(widget)) {
        // If the target mode was viewed before, return to its own first line; else convert from current
        const QHash<QString, int> &targetTops = editor->isHex() ? m_hexTopOffsets : m_textTopOffsets;
        const int restoreTop = targetTops.value(path, topOffset);
        // When switching back from an image to hex the source has no convertible cursor, so use the
        // position saved when leaving hex
        const int restoreCursor = (fromImage && editor->isHex())
            ? m_hexCursorOffsets.value(path, byteOffset)
            : byteOffset;
        // When switching back from an image to hex, the first line wins: the cursor may sit at 0 (the
        // user only scrolled, never clicked), and pulling it back into view would wipe the first line
        // just restored
        const bool keepHexTop = fromImage && editor->isHex();
        editor->gotoOffset(restoreCursor);
        // Positioning the cursor scrolls the view, so pull the first line back to the target mode's
        // original position; the scroll range may not be ready when the tab first shows, so correct
        // once more after layout.
        // Only when the cursor was scrolled out of view after restoring the first line, pull it back into
        // view by the smallest amount
        editor->setTopOffset(restoreTop);
        if (!keepHexTop)
            editor->scrollCursorIntoView();
        QTimer::singleShot(0, widget, [editor, restoreTop, keepHexTop]() {
            editor->setTopOffset(restoreTop);
            if (!keepHexTop)
                editor->scrollCursorIntoView();
        });
    }
    // When switching back to an image, restore the zoom and scroll position from before the switch;
    // the viewport size and scroll range are not final when the tab is added, so correct after layout
    if (auto *viewer = dynamic_cast<ImageViewer *>(widget)) {
        const ImageViewState state = m_imageViewStates.value(path);
        viewer->setViewState(state);
        QTimer::singleShot(0, widget, [viewer, state]() { viewer->setViewState(state); });
    }
    // Switching editor mode only changes how the same file is presented and is not written into the
    // navigation history, so records with hard-coded line numbers do not pollute the "back" target
    updateToggleActionText();
    const QString targetName = dynamic_cast<ImageViewer *>(widget)
        ? tr("Image Preview")
        : (mode == 1 ? tr("Hex Editor") : tr("Text Editor"));
    statusBar()->showMessage(tr("Switched to %1: %2").arg(targetName, QFileInfo(path).fileName()),
                             4000);
}

// Open the current HTML in an external browser: Chrome first, Firefox second, otherwise hand it to the
// system default browser
void MainWindow::openInExternalBrowser()
{
    auto *editor = dynamic_cast<IEditor *>(m_tabs->currentWidget());
    if (!editor || editor->filePath().isEmpty() || !isHtmlFile(editor->filePath())) {
        statusBar()->showMessage(tr("The current file is not an HTML page"), 4000);
        return;
    }

    const QString path = editor->filePath();
    const QString fileName = QFileInfo(path).fileName();

    // The browser reads the file on disk, so unsaved changes must be settled first
    if (editor->isDirty()) {
        const SaveChoice choice = askSaveChanges(
            this, tr("Open in Browser"),
            tr("“%1” has unsaved changes; the browser will load the version on disk. Save first?").arg(fileName),
            true);
        if (choice == SaveChoice::Cancel)
            return;
        if (choice == SaveChoice::Save) {
            QString error;
            if (!editor->saveFile(&error)) {
                statusBar()->showMessage(error, 8000);
                return;
            }
            m_aiController->invalidateToolCache();
            if (!editor->isHex() && !m_projectRoot.isEmpty())
                reindexFile(path, /*persist=*/true);
        }
    }

    const QUrl url = QUrl::fromLocalFile(path);
    // The command-line argument must be fully percent-encoded, so spaces/special characters in file
    // names are not misparsed by the browser
    const QString urlArg = url.toString(QUrl::FullyEncoded);
    const QString browser = detectExternalBrowser();
    bool launched = false;
    if (!browser.isEmpty())
        launched = QProcess::startDetached(browser, {urlArg});
    // Fall back to the system default browser when no Chrome/Firefox was detected (or launching failed)
    if (!launched)
        launched = QDesktopServices::openUrl(url);
    if (!launched) {
        statusBar()->showMessage(tr("No usable browser found; cannot open: %1").arg(fileName), 8000);
        return;
    }

    const QString target = browser.isEmpty() ? tr("the system default browser")
                                             : QFileInfo(browser).fileName();
    statusBar()->showMessage(tr("Opened %2 with %1").arg(target, fileName), 4000);
}

// Formatting is allowed only for text code astyle supports (greyed out in the hex editor)
void MainWindow::updateFormatActionState()
{
    if (!m_formatAction)
        return;

    const CodeEditor *editor = currentEditor();
    const bool supported =
        editor && !editor->filePath().isEmpty() && isAstyleSupportedFile(editor->filePath());
    m_formatAction->setEnabled(supported);
}

