// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "CodeEditor.h"
#include "SafeFileWriter.h"
#include "SyntaxHighlighter.h"
#include "TextFileCodec.h"

#include <QAbstractItemView>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QStringListModel>
#include <QTextBlock>
#include <QTimer>
#include <QToolTip>
#include <QVector>

#include <utility>

namespace {
const int kCompletionDebounceMs = 150; // Pop up only after typing stops, so not every key computes candidates
const int kMaxCompletionItems = 150;   // Max candidates in the popup
const int kLocalWordScanLines = 120;   // Fallback to words in the current file: lines scanned before and after the cursor

// Offset of the start of line `line` in the raw bytes (1-based line number)
int lineStartOffset(const QByteArray &data, int line)
{
    int offset = 0;
    for (int i = 1; i < line && offset < data.size(); ++i) {
        const int nl = data.indexOf('\n', offset);
        if (nl < 0)
            return data.size();
        offset = nl + 1;
    }
    return offset;
}

// Byte length of one UTF-8 character (decided by the lead byte)
int utf8CharBytes(const QByteArray &data, int offset)
{
    const unsigned char c = static_cast<unsigned char>(data.at(offset));
    if (c >= 0xF0)
        return 4;
    if (c >= 0xE0)
        return 3;
    if (c >= 0xC0)
        return 2;
    return 1;
}

// UTF-16 code units one UTF-8 character occupies in QString/QTextCursor.
// A 4-byte sequence (supplementary-plane characters above U+10000, which covers nearly all emoji)
// decodes to a surrogate pair and takes 2 units; everything else takes 1. Both
// QTextCursor::positionInBlock() and LSP character count code units, so byte <-> column conversion
// must work in units, not code points.
int utf8CharUnits(int bytes)
{
    return bytes == 4 ? 2 : 1;
}
} // namespace

LineNumberArea::LineNumberArea(CodeEditor *editor)
    : QWidget(editor)
    , m_editor(editor)
{
}

QSize LineNumberArea::sizeHint() const
{
    return QSize(m_editor->lineNumberAreaWidth(), 0);
}

void LineNumberArea::paintEvent(QPaintEvent *event)
{
    m_editor->lineNumberAreaPaintEvent(event);
}

CodeEditor::CodeEditor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_lineNumberArea(new LineNumberArea(this))
    , m_highlighter(new SyntaxHighlighter(document()))
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPointSize(10);
    setFont(font);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);

    connect(this, &QPlainTextEdit::blockCountChanged, this, &CodeEditor::updateLineNumberAreaWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, &CodeEditor::updateLineNumberArea);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::highlightCurrentLine);

    updateLineNumberAreaWidth(0);
    highlightCurrentLine();

    // Add the Windows-style Ctrl+Y redo shortcut (X11 redo defaults to Ctrl+Shift+Z)
    auto *redoShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this);
    connect(redoShortcut, &QShortcut::activated, this, &CodeEditor::redo);

    // Completion: QCompleter only owns the popup; insertCompletion replaces the prefix
    m_completionModel = new QStringListModel(this);
    m_completer = new QCompleter(m_completionModel, this);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setMaxVisibleItems(12);
    connect(m_completer, QOverload<const QString &>::of(&QCompleter::activated),
            this, &CodeEditor::insertCompletion);

    m_completionTimer = new QTimer(this);
    m_completionTimer->setSingleShot(true);
    m_completionTimer->setInterval(kCompletionDebounceMs);
    connect(m_completionTimer, &QTimer::timeout, this, &CodeEditor::updateCompletionPopup);
    connect(this, &QPlainTextEdit::textChanged, this, &CodeEditor::scheduleCompletionUpdate);
    // This event filter is installed after QCompleter's, so it handles arrow keys, Enter, etc. first
    installEventFilter(this);
}

void CodeEditor::setCompletionProvider(
    std::function<QStringList(const QString &, const QString &, int)> provider)
{
    m_completionProvider = std::move(provider);
}

void CodeEditor::setMemberCompletionProvider(
    std::function<QStringList(const QString &, const QString &, const QString &, int)> provider)
{
    m_memberCompletionProvider = std::move(provider);
}

void CodeEditor::setValueCompletionProvider(
    std::function<QStringList(const QString &, const QString &, const QString &, const QString &,
                              int)> provider)
{
    m_valueCompletionProvider = std::move(provider);
}

CodeEditor::~CodeEditor() = default;

int CodeEditor::lineNumberAreaWidth() const
{
    int digits = 1;
    int maxLines = qMax(1, blockCount());
    while (maxLines >= 10) {
        maxLines /= 10;
        ++digits;
    }
    return 12 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void CodeEditor::updateLineNumberAreaWidth(int /*newBlockCount*/)
{
    setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

void CodeEditor::updateLineNumberArea(const QRect &rect, int dy)
{
    if (dy)
        m_lineNumberArea->scroll(0, dy);
    else
        m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());

    if (rect.contains(viewport()->rect()))
        updateLineNumberAreaWidth(0);
}

void CodeEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    const QRect cr = contentsRect();
    m_lineNumberArea->setGeometry(
        QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
}

void CodeEditor::highlightCurrentLine()
{
    rebuildExtraSelections();
}

// The current-line highlight and diagnostic underlines share extraSelections and must be rebuilt
// together, or moving the cursor clears the diagnostic squiggles (and vice versa).
void CodeEditor::rebuildExtraSelections()
{
    QList<QTextEdit::ExtraSelection> selections;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection selection;
        selection.format.setBackground(QColor(0xe8, 0xf2, 0xfe));
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selection.cursor = textCursor();
        selection.cursor.clearSelection();
        selections.append(selection);
    }

    for (const EditorDiagnostic &diagnostic : m_diagnostics) {
        const QTextBlock startBlock = document()->findBlockByNumber(diagnostic.startLine);
        if (!startBlock.isValid())
            continue;
        QTextBlock endBlock = document()->findBlockByNumber(diagnostic.endLine);
        if (!endBlock.isValid())
            endBlock = startBlock;

        QTextCursor cursor(startBlock);
        cursor.setPosition(startBlock.position()
                           + qBound(0, diagnostic.startColumn, qMax(0, startBlock.length() - 1)));
        const int endPosition =
            endBlock.position()
            + qBound(0, diagnostic.endColumn, qMax(0, endBlock.length() - 1));
        cursor.setPosition(qMax(cursor.position(), endPosition), QTextCursor::KeepAnchor);
        if (!cursor.hasSelection()) {
            // Zero-length diagnostic: mark at least the rest of the line, or no squiggle is visible
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            if (!cursor.hasSelection())
                cursor.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor);
        }

        QTextEdit::ExtraSelection selection;
        selection.cursor = cursor;
        selection.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        switch (diagnostic.severity) {
        case 2:
            selection.format.setUnderlineColor(QColor(0xbf, 0x8f, 0x00));
            break;
        case 3:
        case 4:
            selection.format.setUnderlineColor(QColor(0x2f, 0x6f, 0xd0));
            break;
        default:
            selection.format.setUnderlineColor(QColor(0xd0, 0x30, 0x30));
            break;
        }
        selection.format.setToolTip(diagnostic.message);
        selections.append(selection);
    }
    setExtraSelections(selections);
}

void CodeEditor::setDiagnostics(const QVector<EditorDiagnostic> &diagnostics)
{
    m_diagnostics = diagnostics;
    rebuildExtraSelections();
}

void CodeEditor::setHoverProvider(std::function<QString(int, int)> provider)
{
    m_hoverProvider = std::move(provider);
}

void CodeEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
    QPainter painter(m_lineNumberArea);
    painter.fillRect(event->rect(), QColor(0xf0, 0xf0, 0xf0));

    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = static_cast<int>(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + static_cast<int>(blockBoundingRect(block).height());

    painter.setPen(QColor(0x80, 0x80, 0x80));
    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            painter.drawText(0, top, m_lineNumberArea->width() - 6,
                             fontMetrics().height(), Qt::AlignRight,
                             QString::number(blockNumber + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + static_cast<int>(blockBoundingRect(block).height());
        ++blockNumber;
    }
}

bool CodeEditor::loadFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("Cannot open file: ") + path;
        return false;
    }
    const QByteArray data = file.readAll();
    file.close();

    m_filePath = path;
    // Switch highlighting rules by file extension (Java/Python/XML/Markdown, etc.)
    m_highlighter->setLanguageForFile(path);
    m_fileMeta = decodeTextFile(data);
    setPlainText(m_fileMeta.text);
    document()->setModified(false);
    refreshExternalChangeBaseline();
    return true;
}

bool CodeEditor::saveFile(QString *error)
{
    if (m_filePath.isEmpty()) {
        if (error)
            *error = tr("File has no associated path");
        return false;
    }
    return saveFileAs(m_filePath, error);
}

bool CodeEditor::saveFileAs(const QString &path, QString *error)
{
    // When writing back to the same file, check the disk baseline first: if another program changed it,
    // block the save and let the user choose between reloading and overwriting with protection off.
    // Save-as to a new path is exempt.
    if (path == m_filePath && m_warnOnExternalChange && isFileExternallyModified()) {
        if (error)
            *error = tr("The file was modified by another program; saving was blocked: ") + path;
        return false;
    }

    DecodedTextFile meta = m_fileMeta;
    if (path != m_filePath) {
        // On save-as, pick highlighting rules from the target path; encoding and line endings stay with the source file.
        m_highlighter->setLanguageForFile(path);
    }
    const QByteArray bytes = encodeTextFile(toPlainText(), meta);
    if (!safeWriteFile(path, bytes, error)) {
        if (error)
            *error = tr("Cannot write file: ") + path;
        return false;
    }

    m_filePath = path;
    m_fileMeta = meta;
    document()->setModified(false);
    // After saving, disk state is owned by this editor, so refresh the baseline
    refreshExternalChangeBaseline();
    return true;
}

bool CodeEditor::isFileExternallyModified() const
{
    if (m_filePath.isEmpty() || !m_hasBaseline)
        return false;

    const QFileInfo info(m_filePath);
    // External deletion or rename also counts as a change: saving directly would recreate the file, so
    // tell the user first
    if (!info.exists())
        return true;
    return info.lastModified() != m_baselineModified || info.size() != m_baselineSize;
}

void CodeEditor::refreshExternalChangeBaseline()
{
    m_hasBaseline = false;
    if (m_filePath.isEmpty())
        return;

    const QFileInfo info(m_filePath);
    if (!info.exists())
        return;
    m_baselineModified = info.lastModified();
    m_baselineSize = info.size();
    m_hasBaseline = true;
}

QString CodeEditor::wordAt(const QPoint &pos) const
{
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));

    // Prefer the whole word under the mouse position
    QTextCursor cursor = cursorForPosition(pos);
    cursor.select(QTextCursor::WordUnderCursor);
    QString word = cursor.selectedText();

    // When the mouse is not over a valid identifier, fall back to the cursor position
    if (!identifier.match(word).hasMatch()) {
        cursor = textCursor();
        cursor.select(QTextCursor::WordUnderCursor);
        word = cursor.selectedText();
    }

    return identifier.match(word).hasMatch() ? word : QString();
}

void CodeEditor::setReadOnly(bool readOnly)
{
    QPlainTextEdit::setReadOnly(readOnly);
    if (readOnly)
        hideCompletion();
}

void CodeEditor::setWordWrapEnabled(bool enabled)
{
    setLineWrapMode(enabled ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    // Compressed files often have lines without any space: wrapping only at word boundaries still
    // overflows horizontally, so allow breaks anywhere.
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
}

void CodeEditor::keyPressEvent(QKeyEvent *event)
{
    // Ctrl+Space manual trigger: offer candidates even after a single character
    if (event->key() == Qt::Key_Space && (event->modifiers() & Qt::ControlModifier)) {
        m_manualCompletion = true;
        updateCompletionPopup();
        event->accept();
        return;
    }

    if (m_completer && m_completer->popup()->isVisible() && !event->text().isEmpty()) {
        // Collapse immediately on a non-identifier character such as space or a bracket, without waiting for the debounce timer
        const QChar ch = event->text().at(0);
        if (!(ch.isLetterOrNumber() || ch == QLatin1Char('_')))
            hideCompletion();
    }

    QPlainTextEdit::keyPressEvent(event);

    // Offer candidates right after a dot/arrow/equals, without waiting for the debounce timer
    if (!event->text().isEmpty()
        && (event->text() == QLatin1String(".") || event->text() == QLatin1String(">")
            || event->text() == QLatin1String("="))) {
        if (m_completionTimer)
            m_completionTimer->stop();
        updateCompletionPopup();
    }
}

bool CodeEditor::eventFilter(QObject *watched, QEvent *event)
{
    // While the popup is visible this class handles navigation and confirm keys: whether the key lands in
    // the editor or the popup, m_completionIndex decides the item, so it never relies on QCompleter's
    // internal selection state
    if (m_completer && m_completer->popup()
        && m_completer->popup()->isVisible()
        && (watched == this || watched == m_completer->popup())
        && event->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(event);
        switch (keyEvent->key()) {
        case Qt::Key_Down:
            moveCompletionSelection(1);
            return true;
        case Qt::Key_Up:
            moveCompletionSelection(-1);
            return true;
        case Qt::Key_PageDown:
            moveCompletionSelection(5);
            return true;
        case Qt::Key_PageUp:
            moveCompletionSelection(-5);
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Tab: {
            const QString completion = currentCompletion();
            if (!completion.isEmpty()) {
                insertCompletion(completion);
                return true;
            }
            break;
        }
        case Qt::Key_Escape:
            hideCompletion();
            return true;
        default:
            break;
        }
    }

    return QPlainTextEdit::eventFilter(watched, event);
}

QString CodeEditor::currentCompletion() const
{
    if (m_completionIndex < 0 || m_completionIndex >= m_completionCandidates.size())
        return QString();
    return m_completionCandidates.at(m_completionIndex);
}

void CodeEditor::moveCompletionSelection(int delta)
{
    if (m_completionCandidates.isEmpty())
        return;
    setCompletionRow(m_completionIndex + delta);
}

void CodeEditor::setCompletionRow(int row)
{
    if (!m_completer || m_completionCandidates.isEmpty())
        return;

    m_completionIndex = qBound(0, row, m_completionCandidates.size() - 1);
    m_completer->setCurrentRow(m_completionIndex);

    QAbstractItemView *popup = m_completer->popup();
    if (popup && popup->model()) {
        const QModelIndex index = popup->model()->index(m_completionIndex, 0);
        if (index.isValid()) {
            popup->setCurrentIndex(index);
            popup->scrollTo(index);
        }
    }
}

void CodeEditor::focusOutEvent(QFocusEvent *event)
{
    hideCompletion();
    QPlainTextEdit::focusOutEvent(event);
}

// Hover tooltip: prefer the clangd help at the cursor (hold Ctrl), otherwise show diagnostics.
bool CodeEditor::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *helpEvent = static_cast<QHelpEvent *>(event);
        const QTextCursor cursor = cursorForPosition(viewport()->mapFromGlobal(helpEvent->globalPos()));
        const int line = cursor.blockNumber();
        const int column = cursor.positionInBlock();

        QString text;
        if (m_hoverProvider && (QApplication::keyboardModifiers() & Qt::ControlModifier))
            text = m_hoverProvider(line, column);
        if (text.isEmpty()) {
            for (const EditorDiagnostic &diagnostic : m_diagnostics) {
                if (line < diagnostic.startLine || line > diagnostic.endLine)
                    continue;
                const QString severity = diagnostic.severity == 1
                                             ? tr("Error")
                                             : diagnostic.severity == 2 ? tr("Warning")
                                                                        : tr("Information");
                text = QStringLiteral("[%1] %2").arg(severity, diagnostic.message);
                break;
            }
        }
        if (!text.isEmpty()) {
            QToolTip::showText(helpEvent->globalPos(), text, this);
            return true;
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    return QPlainTextEdit::event(event);
}

QString CodeEditor::prefixUnderCursor() const
{
    const QTextCursor cursor = textCursor();
    if (cursor.hasSelection())
        return QString();

    const QString text = cursor.block().text();
    const int end = cursor.positionInBlock();
    int start = end;
    while (start > 0) {
        const QChar ch = text.at(start - 1);
        if (!(ch.isLetterOrNumber() || ch == QLatin1Char('_')))
            break;
        --start;
    }

    const QString prefix = text.mid(start, end - start);
    if (prefix.isEmpty())
        return QString();

    // Accept only ASCII identifier start characters, so an IME or a digit cannot trigger it by accident
    const ushort first = prefix.at(0).unicode();
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z')
          || first == '_'))
        return QString();
    return prefix;
}

bool CodeEditor::memberAccessUnderCursor(QString *object, QString *prefix) const
{
    const QTextCursor cursor = textCursor();
    if (cursor.hasSelection())
        return false;

    // Text before the cursor must be obj. or obj->, with obj a single identifier
    const QString text = cursor.block().text().left(cursor.positionInBlock());
    static const QRegularExpression access(
        QStringLiteral("([A-Za-z_][A-Za-z0-9_]*)\\s*(?:->|\\.)\\s*"
                       "([A-Za-z_][A-Za-z0-9_]*)?$"));
    const QRegularExpressionMatch match = access.match(text);
    if (!match.hasMatch())
        return false;

    if (object)
        *object = match.captured(1);
    if (prefix)
        *prefix = match.captured(2);
    return true;
}

bool CodeEditor::assignmentUnderCursor(QString *object, QString *member, QString *prefix) const
{
    const QTextCursor cursor = textCursor();
    if (cursor.hasSelection())
        return false;

    // Member assignments only: obj.member = ..., obj->member = ... or initializer form .member = ...
    // Plain identifier assignments (count = ...) do not trigger it, avoiding a pointless project-wide scan
    const QString text = cursor.block().text().left(cursor.positionInBlock());
    static const QRegularExpression assignment(
        QStringLiteral("((?:[A-Za-z_][A-Za-z0-9_]*\\s*(?:->|\\.)|(?:->|\\.))\\s*)"
                       "([A-Za-z_][A-Za-z0-9_]*)\\s*=(?!=)\\s*"
                       "([A-Za-z_][A-Za-z0-9_]*)?$"));
    const QRegularExpressionMatch match = assignment.match(text);
    if (!match.hasMatch())
        return false;

    static const QRegularExpression access(
        QStringLiteral("^([A-Za-z_][A-Za-z0-9_]*)?\\s*(?:->|\\.)\\s*$"));
    const QRegularExpressionMatch accessMatch = access.match(match.captured(1));
    if (accessMatch.hasMatch() && object)
        *object = accessMatch.captured(1);
    if (member)
        *member = match.captured(2);
    if (prefix)
        *prefix = match.captured(3);
    return true;
}

QStringList CodeEditor::localWords(const QString &prefix, int limit) const
{
    QStringList words;
    if (prefix.isEmpty() || limit <= 0)
        return words;

    static const QRegularExpression identifier(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*"));
    QSet<QString> seen;
    QVector<QTextBlock> blocks;

    // Collect backwards from the cursor's line, then append the lines after it, nearest first
    QTextBlock block = textCursor().block();
    for (int i = 0; i <= kLocalWordScanLines && block.isValid(); ++i) {
        blocks.append(block);
        block = block.previous();
    }
    const int forwardStart = blocks.size();
    block = textCursor().block().next();
    for (int i = 0; i < kLocalWordScanLines && block.isValid(); ++i) {
        blocks.append(block);
        block = block.next();
    }

    auto scan = [&](const QTextBlock &current) {
        QRegularExpressionMatchIterator it = identifier.globalMatch(current.text());
        while (it.hasNext()) {
            const QString word = it.next().captured(0);
            if (!word.startsWith(prefix, Qt::CaseInsensitive))
                continue;
            // The word being typed is not a candidate, or the popup would always list the current prefix first
            if (word.compare(prefix, Qt::CaseInsensitive) == 0)
                continue;
            const QString key = word.toLower();
            if (seen.contains(key))
                continue;
            seen.insert(key);
            words.append(word);
            if (words.size() >= limit)
                return false;
        }
        return true;
    };

    for (int i = forwardStart - 1; i >= 0; --i) {
        if (!scan(blocks.at(i)))
            return words;
    }
    for (int i = forwardStart; i < blocks.size(); ++i) {
        if (!scan(blocks.at(i)))
            return words;
    }
    return words;
}

void CodeEditor::refreshCompletionPopup()
{
    if (m_completionTimer)
        m_completionTimer->stop();
    updateCompletionPopup();
}

void CodeEditor::scheduleCompletionUpdate()
{
    if (m_insertingCompletion || isReadOnly() || !hasFocus()
        || (!m_completionProvider && !m_memberCompletionProvider && !m_valueCompletionProvider))
        return;
    m_completionTimer->start();
}

void CodeEditor::updateCompletionPopup()
{
    if (!m_completer || isReadOnly() || !hasFocus()
        || (!m_completionProvider && !m_memberCompletionProvider && !m_valueCompletionProvider)) {
        m_manualCompletion = false;
        hideCompletion();
        return;
    }
    if (textCursor().hasSelection()) {
        m_manualCompletion = false;
        hideCompletion();
        return;
    }

    // Value suggestions for assignments first: after obj.member = (or initializer form .member =)
    QString valueObject;
    QString valueMember;
    QString valuePrefix;
    const bool value = m_valueCompletionProvider
                       && assignmentUnderCursor(&valueObject, &valueMember, &valuePrefix);

    // Member completion after a dot/arrow: list all members even before any member prefix is typed
    QString object;
    QString memberPrefix;
    const bool member = !value && m_memberCompletionProvider
                        && memberAccessUnderCursor(&object, &memberPrefix);

    QStringList candidates;
    QString prefix;
    if (value) {
        prefix = valuePrefix;
        candidates = m_valueCompletionProvider(valueObject, valueMember, prefix, m_filePath,
                                               kMaxCompletionItems);
    } else if (member) {
        prefix = memberPrefix;
        candidates = m_memberCompletionProvider(object, prefix, m_filePath,
                                                kMaxCompletionItems);
    } else {
        prefix = prefixUnderCursor();
        const int minimum = m_manualCompletion ? 1 : 2;
        if (prefix.size() < minimum) {
            m_manualCompletion = false;
            hideCompletion();
            return;
        }

        // Words from the current file first, then project index candidates, deduplicated by name
        candidates = localWords(prefix, kMaxCompletionItems);
        QSet<QString> seen;
        for (const QString &word : candidates)
            seen.insert(word.toLower());

        const QStringList indexed = m_completionProvider
                                        ? m_completionProvider(prefix, m_filePath,
                                                               kMaxCompletionItems)
                                        : QStringList();
        for (const QString &word : indexed) {
            if (word.compare(prefix, Qt::CaseInsensitive) == 0)
                continue;
            const QString key = word.toLower();
            if (seen.contains(key))
                continue;
            seen.insert(key);
            candidates.append(word);
            if (candidates.size() >= kMaxCompletionItems)
                break;
        }
    }
    m_manualCompletion = false;

    if (candidates.isEmpty()) {
        hideCompletion();
        return;
    }

    m_completionCandidates = candidates;
    m_completionModel->setStringList(m_completionCandidates);
    m_completer->setCompletionPrefix(prefix);

    QRect rect = cursorRect();
    rect.moveTopLeft(viewport()->mapTo(this, rect.topLeft()));
    const int width = m_completer->popup()->sizeHintForColumn(0)
                      + m_completer->popup()->verticalScrollBar()->sizeHint().width() + 24;
    rect.setWidth(qMax(200, width));
    m_completer->complete(rect);

    // Reinstall on the popup so this class's filter runs before QCompleter's for navigation and confirm keys
    if (QAbstractItemView *popup = m_completer->popup()) {
        popup->removeEventFilter(this);
        popup->installEventFilter(this);
    }
    setCompletionRow(0);
}

void CodeEditor::insertCompletion(const QString &completion)
{
    if (completion.isEmpty())
        return;

    const QString prefix = prefixUnderCursor();
    QTextCursor cursor = textCursor();
    if (!prefix.isEmpty())
        cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, prefix.size());

    m_insertingCompletion = true;
    cursor.insertText(completion);
    setTextCursor(cursor);
    m_insertingCompletion = false;
    hideCompletion();
}

void CodeEditor::hideCompletion()
{
    if (m_completionTimer)
        m_completionTimer->stop();
    if (m_completer && m_completer->popup()->isVisible())
        m_completer->popup()->hide();
}

void CodeEditor::contextMenuEvent(QContextMenuEvent *event)
{
    const QString word = wordAt(event->pos());

    // Keep the standard cut/copy/paste actions, then append this project's two jump actions
    QMenu *menu = createStandardContextMenu();
    menu->addSeparator();

    QAction *gotoAction = menu->addAction(tr("Go to Definition"));
    QAction *prototypeAction = menu->addAction(tr("Go to Prototype"));
    QAction *callersAction = menu->addAction(tr("Find Callers"));
    gotoAction->setEnabled(!word.isEmpty());
    prototypeAction->setEnabled(!word.isEmpty());
    callersAction->setEnabled(!word.isEmpty());

    // Rename symbol: clangd returns a WorkspaceEdit; the main window confirms and writes it back
    const QTextCursor contextCursor = cursorForPosition(event->pos());
    const int renameLine = contextCursor.blockNumber();
    const int renameColumn = contextCursor.positionInBlock();
    QAction *renameAction = menu->addAction(tr("Rename symbol…"));
    renameAction->setEnabled(!word.isEmpty());

    menu->addSeparator();
    QAction *askAiAction = menu->addAction(tr("Ask AI"));
    askAiAction->setEnabled(textCursor().hasSelection());

    connect(gotoAction, &QAction::triggered, this,
            [this, word]() { emit gotoDefinitionRequested(word); });
    connect(prototypeAction, &QAction::triggered, this,
            [this, word]() { emit gotoPrototypeRequested(word); });
    connect(callersAction, &QAction::triggered, this,
            [this, word]() { emit findCallersRequested(word); });
    connect(renameAction, &QAction::triggered, this, [this, word, renameLine, renameColumn]() {
        emit renameSymbolRequested(word, renameLine, renameColumn);
    });
    connect(askAiAction, &QAction::triggered, this, [this]() { emit askAiRequested(); });

    menu->exec(event->globalPos());
    delete menu;
}

void CodeEditor::gotoLine(int line)
{
    gotoPosition(line, 0);
}

void CodeEditor::gotoPosition(int line, int column)
{
    if (line < 1)
        line = 1;

    QTextBlock block = document()->findBlockByNumber(line - 1);
    if (!block.isValid())
        block = document()->lastBlock();

    QTextCursor cursor(block);
    // Columns are placed in UTF-16 code units (same basis as currentColumn()/positionInBlock).
    // movePosition(Right, column) cannot be used: it counts "characters", so with emoji a surrogate
    // pair advances only 1 position while occupying 2 code units and the column math drifts.
    const QString lineText = block.text();
    int units = qBound(0, column, qMax(0, block.length() - 1));
    if (units > 0 && units < lineText.size() && lineText.at(units).isLowSurrogate()
        && lineText.at(units - 1).isHighSurrogate()) {
        --units; // Landing inside a surrogate pair steps back to the character start, so the cursor never splits an emoji
    }
    cursor.setPosition(block.position() + units);
    setTextCursor(cursor);
    centerCursor();
    setFocus();
}

int CodeEditor::currentLine() const
{
    return textCursor().blockNumber() + 1;
}

int CodeEditor::currentColumn() const
{
    return textCursor().positionInBlock();
}

// Converted from the raw bytes on disk: the text editor decodes as UTF-8 with \n or \r\n line
// endings, and only the raw bytes line up with the same character in the hex view
int CodeEditor::cursorOffset() const
{
    if (m_filePath.isEmpty())
        return 0;
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray data = file.readAll();

    int offset = lineStartOffset(data, currentLine());
    // Columns accumulate in UTF-16 code units, matching positionInBlock: 4-byte sequences such as emoji count as 2
    int units = 0;
    const int column = currentColumn();
    while (offset < data.size() && units < column) {
        if (data.at(offset) == '\n' || data.at(offset) == '\r')
            break;
        const int declared = utf8CharBytes(data, offset);
        offset += qBound(1, declared, data.size() - offset);
        units += utf8CharUnits(declared);
    }
    return qMin(offset, data.size());
}

void CodeEditor::gotoOffset(int offset)
{
    QByteArray data;
    if (!m_filePath.isEmpty()) {
        QFile file(m_filePath);
        if (file.open(QIODevice::ReadOnly))
            data = file.readAll();
    }
    if (data.isEmpty()) {
        gotoLine(1);
        return;
    }

    offset = qBound(0, offset, data.size());
    int line = 1;
    int lineStart = 0;
    for (int i = 0; i < offset; ++i) {
        if (data.at(i) == '\n') {
            ++line;
            lineStart = i + 1;
        }
    }

    // Count within the line in UTF-16 code units (the same unit gotoPosition uses):
    // skip multi-byte sequences one by one, 4-byte sequences (emoji, etc.) count as 2, \r does not count
    int column = 0;
    int i = lineStart;
    while (i < offset) {
        const char ch = data.at(i);
        if (ch == '\r') {
            ++i;
            continue;
        }
        const int declared = utf8CharBytes(data, i);
        column += utf8CharUnits(declared);
        i += qBound(1, declared, data.size() - i);
    }
    gotoPosition(line, column);
}

// Byte offset of the first line (block) currently shown
int CodeEditor::topOffset() const
{
    if (m_filePath.isEmpty())
        return 0;
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray data = file.readAll();
    return qMin(lineStartOffset(data, firstVisibleBlock().blockNumber() + 1), data.size());
}

void CodeEditor::setTopOffset(int offset)
{
    int line = 1;
    if (!m_filePath.isEmpty()) {
        QFile file(m_filePath);
        if (file.open(QIODevice::ReadOnly)) {
            const QByteArray data = file.readAll();
            offset = qBound(0, offset, data.size());
            for (int i = 0; i < offset; ++i) {
                if (data.at(i) == '\n')
                    ++line;
            }
        }
    }

    QScrollBar *bar = verticalScrollBar();
    if (lineWrapMode() == QPlainTextEdit::NoWrap) {
        // Without wrapping the scrollbar unit is the block number
        bar->setValue(qMax(0, line - 1));
        return;
    }

    // When wrapping, the scrollbar unit is the visual line, but QPlainTextDocumentLayout lays out
    // lazily: unlaid-out blocks count as 1 line, so firstLineNumber() is clearly too small and using it
    // scrolls to an earlier block. Trigger layout for every block up to and including the target so each
    // block's visual line count settles, then set the target block's visual line number.
    // If the target block is at the end and does not fill a screen, the scrollbar clamps to the bottom.
    const int targetBlockNumber = qMax(0, line - 1);
    const QTextBlock target = document()->findBlockByNumber(targetBlockNumber);
    if (!target.isValid())
        return;

    QAbstractTextDocumentLayout *layout = document()->documentLayout();
    QTextBlock block = document()->firstBlock();
    while (block.isValid() && block.blockNumber() <= targetBlockNumber) {
        layout->blockBoundingRect(block);
        block = block.next();
    }
    bar->setValue(target.firstLineNumber());
}

void CodeEditor::scrollCursorIntoView()
{
    QPlainTextEdit::ensureCursorVisible();
}
