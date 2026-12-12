// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "HexEditor.h"
#include "SafeFileWriter.h"

#include <QFile>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>

namespace {
const int kCursorBack = 0x33;
} // namespace

HexEditor::HexEditor(QWidget *parent)
    : QAbstractScrollArea(parent)
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPointSize(10);
    setFont(font);

    m_charWidth = fontMetrics().horizontalAdvance(QLatin1Char('0'));
    m_lineHeight = fontMetrics().height() + 2;

    viewport()->setCursor(Qt::IBeamCursor);
}

int HexEditor::rowCount() const
{
    return (m_data.size() + bytesPerRow() - 1) / bytesPerRow();
}

int HexEditor::offsetWidth() const
{
    return 9 * m_charWidth; // 8 offset characters + 1 space
}

int HexEditor::hexWidth() const
{
    return bytesPerRow() * 3 * m_charWidth; // "XX " per byte
}

int HexEditor::asciiX() const
{
    return offsetWidth() + hexWidth() + m_charWidth;
}

int HexEditor::contentWidth() const
{
    return asciiX() + bytesPerRow() * m_charWidth;
}

int HexEditor::visibleRows() const
{
    return qMax(1, viewport()->height() / m_lineHeight);
}

void HexEditor::updateScrollBars()
{
    const int rows = rowCount();
    verticalScrollBar()->setRange(0, qMax(0, rows - visibleRows()));
    verticalScrollBar()->setPageStep(visibleRows());
    verticalScrollBar()->setSingleStep(1);

    horizontalScrollBar()->setRange(0, qMax(0, contentWidth() - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(m_charWidth);
}

void HexEditor::ensureCursorVisible()
{
    const int row = m_cursor / bytesPerRow();
    const int first = verticalScrollBar()->value();
    if (row < first)
        verticalScrollBar()->setValue(row);
    else if (row >= first + visibleRows())
        verticalScrollBar()->setValue(row - visibleRows() + 1);
}

void HexEditor::moveCursorTo(int position)
{
    if (position < 0)
        position = 0;
    if (position > m_data.size() - 1)
        position = m_data.size() - 1;
    m_cursor = qMax(0, position);
    ensureCursorVisible();
    viewport()->update();
}

void HexEditor::setModified(bool modified)
{
    if (m_modified == modified)
        return;
    m_modified = modified;
    emit modifiedChanged(m_modified);
}

bool HexEditor::loadFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("Cannot open file: ") + path;
        return false;
    }
    m_data = file.readAll();
    file.close();

    m_filePath = path;
    m_cursor = 0;
    m_modified = false;
    m_highNibble = true;
    m_asciiColumn = false;
    m_history.clear();
    m_historyIndex = 0;
    m_savedHistoryIndex = 0;
    updateScrollBars();
    viewport()->update();
    return true;
}

bool HexEditor::saveFile(QString *error)
{
    if (m_filePath.isEmpty()) {
        if (error)
            *error = tr("File has no associated path");
        return false;
    }

    if (!safeWriteFile(m_filePath, m_data, error)) {
        if (error)
            *error = tr("Cannot write file: ") + m_filePath;
        return false;
    }

    setModified(false);
    m_savedHistoryIndex = m_historyIndex;
    // A low nibble typed after saving must not merge into the saved record, or the dirty flag
    // would be computed wrongly
    if (!m_history.isEmpty())
        m_history.last().mergePending = false;
    return true;
}

void HexEditor::recordEdit(const EditRecord &record)
{
    // A new edit at a position reached by undo discards the redo branch ahead
    if (m_historyIndex < m_history.size())
        m_history.resize(m_historyIndex);
    if (!m_history.isEmpty())
        m_history.last().mergePending = false;
    m_history.append(record);
    m_historyIndex = m_history.size();
    setModified(m_historyIndex != m_savedHistoryIndex);
}

void HexEditor::applyHistoryState(bool forward)
{
    if (forward) {
        if (!canRedo())
            return;
        const EditRecord &record = m_history.at(m_historyIndex);
        if (record.offset >= 0 && record.offset < m_data.size())
            m_data[record.offset] = record.newValue;
        ++m_historyIndex;
        moveCursorTo(record.afterCursor);
        m_asciiColumn = record.afterAscii;
        m_highNibble = record.afterHigh;
    } else {
        if (!canUndo())
            return;
        --m_historyIndex;
        const EditRecord &record = m_history.at(m_historyIndex);
        if (record.offset >= 0 && record.offset < m_data.size())
            m_data[record.offset] = record.oldValue;
        moveCursorTo(record.beforeCursor);
        m_asciiColumn = record.beforeAscii;
        m_highNibble = record.beforeHigh;
    }

    // No merging with an unfinished nibble input after undo/redo
    for (int i = m_historyIndex; i < m_history.size(); ++i)
        m_history[i].mergePending = false;

    setModified(m_historyIndex != m_savedHistoryIndex);
    updateScrollBars();
    viewport()->update();
}

void HexEditor::undo()
{
    applyHistoryState(false);
}

void HexEditor::redo()
{
    applyHistoryState(true);
}

void HexEditor::gotoLine(int line)
{
    gotoPosition(line, 0);
}

void HexEditor::gotoPosition(int line, int column)
{
    if (line < 1)
        line = 1;
    moveCursorTo((line - 1) * bytesPerRow() + qBound(0, column, bytesPerRow() - 1));
}

void HexEditor::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateScrollBars();
}

void HexEditor::paintEvent(QPaintEvent *event)
{
    QPainter painter(viewport());
    painter.setFont(font());
    painter.fillRect(event->rect(), Qt::white);

    const int firstRow = verticalScrollBar()->value();
    const int xOffset = horizontalScrollBar()->value();
    const int lastRow = qMin(rowCount(), firstRow + visibleRows());

    for (int row = firstRow; row < lastRow; ++row) {
        const int y = (row - firstRow) * m_lineHeight;
        const int base = row * bytesPerRow();

        painter.setPen(QColor(0x80, 0x80, 0x80));
        painter.drawText(-xOffset, y, offsetWidth() - m_charWidth, m_lineHeight,
                         Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1").arg(base, 8, 16, QLatin1Char('0')).toUpper());

        for (int i = 0; i < bytesPerRow(); ++i) {
            const int index = base + i;
            if (index >= m_data.size())
                break;

            const unsigned char value = static_cast<unsigned char>(m_data.at(index));
            const int hexX = offsetWidth() + i * 3 * m_charWidth - xOffset;
            const int asciiColumnX = asciiX() + i * m_charWidth - xOffset;

            if (index == m_cursor) {
                const int hlX = m_asciiColumn ? asciiColumnX : hexX;
                const int hlW = m_asciiColumn ? m_charWidth : 2 * m_charWidth;
                painter.fillRect(hlX, y, hlW, m_lineHeight, QColor(kCursorBack, 0x99, 0xff));
            }

            painter.setPen(Qt::black);
            painter.drawText(hexX, y, 2 * m_charWidth, m_lineHeight,
                             Qt::AlignLeft | Qt::AlignVCenter,
                             QStringLiteral("%1")
                                 .arg(value, 2, 16, QLatin1Char('0'))
                                 .toUpper());

            const QChar ch = (value >= 0x20 && value < 0x7f) ? QChar(value) : QLatin1Char('.');
            painter.drawText(asciiColumnX, y, m_charWidth, m_lineHeight,
                             Qt::AlignLeft | Qt::AlignVCenter, QString(ch));
        }
    }
}

int HexEditor::byteAt(const QPoint &pos, bool *inAscii) const
{
    const int row = verticalScrollBar()->value() + pos.y() / m_lineHeight;
    const int x = pos.x() + horizontalScrollBar()->value();

    int column = -1;
    if (x >= asciiX()) {
        column = (x - asciiX()) / m_charWidth;
        if (inAscii)
            *inAscii = true;
    } else if (x >= offsetWidth()) {
        const int rel = (x - offsetWidth()) / m_charWidth;
        const int index = rel / 3;
        if (rel % 3 < 2)
            column = index;
        if (inAscii)
            *inAscii = false;
    } else {
        if (inAscii)
            *inAscii = false;
    }

    if (column < 0 || column >= bytesPerRow())
        return -1;

    const int index = row * bytesPerRow() + column;
    return (index >= 0 && index < m_data.size()) ? index : -1;
}

void HexEditor::mousePressEvent(QMouseEvent *event)
{
    bool inAscii = false;
    const int index = byteAt(event->position().toPoint(), &inAscii);
    if (index < 0) {
        QAbstractScrollArea::mousePressEvent(event);
        return;
    }
    m_cursor = index;
    m_asciiColumn = inAscii;
    m_highNibble = true;
    viewport()->update();
}

void HexEditor::keyPressEvent(QKeyEvent *event)
{
    // Handle undo/redo first so Ctrl+Z is not taken as a control character input
    if (event->matches(QKeySequence::Undo)) {
        if (!m_readOnly)
            undo();
        return;
    }
    if (event->matches(QKeySequence::Redo)
        || (event->key() == Qt::Key_Y && event->modifiers() == Qt::ControlModifier)) {
        if (!m_readOnly)
            redo();
        return;
    }

    if (m_data.isEmpty()) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }

    switch (event->key()) {
    case Qt::Key_Left:
        moveCursorTo(m_cursor - 1);
        return;
    case Qt::Key_Right:
        moveCursorTo(m_cursor + 1);
        return;
    case Qt::Key_Up:
        moveCursorTo(m_cursor - bytesPerRow());
        return;
    case Qt::Key_Down:
        moveCursorTo(m_cursor + bytesPerRow());
        return;
    case Qt::Key_PageUp:
        moveCursorTo(m_cursor - bytesPerRow() * visibleRows());
        return;
    case Qt::Key_PageDown:
        moveCursorTo(m_cursor + bytesPerRow() * visibleRows());
        return;
    case Qt::Key_Home:
        moveCursorTo((m_cursor / bytesPerRow()) * bytesPerRow());
        return;
    case Qt::Key_End:
        moveCursorTo((m_cursor / bytesPerRow()) * bytesPerRow() + bytesPerRow() - 1);
        return;
    default:
        break;
    }

    // Read-only browsing: navigation keys were handled above, so no byte input is accepted here
    if (m_readOnly) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }

    const QString text = event->text();
    if (text.size() != 1) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }

    const QChar ch = text.at(0);
    const bool isHexDigit = ch.isDigit()
        || (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'))
        || (ch >= QLatin1Char('A') && ch <= QLatin1Char('F'));

    if (m_asciiColumn) {
        // ASCII pane: write printable characters directly
        if (ch.unicode() < 0x20 || ch.unicode() >= 0x7f)
            return;
        EditRecord record;
        record.offset = m_cursor;
        record.oldValue = m_data.at(m_cursor);
        record.newValue = static_cast<char>(ch.unicode());
        record.beforeCursor = m_cursor;
        record.afterCursor = m_cursor + 1;
        record.beforeAscii = true;
        record.afterAscii = true;
        record.beforeHigh = m_highNibble;
        record.afterHigh = m_highNibble;
        if (record.oldValue == record.newValue) {
            moveCursorTo(m_cursor + 1);
            return;
        }
        m_data[m_cursor] = record.newValue;
        recordEdit(record);
        moveCursorTo(m_cursor + 1);
        return;
    }

    if (!isHexDigit)
        return;

    const int value = QString(ch).toInt(nullptr, 16);
    const char oldValue = m_data.at(m_cursor);
    unsigned char byte = static_cast<unsigned char>(oldValue);
    if (m_highNibble) {
        byte = static_cast<unsigned char>((byte & 0x0f) | (value << 4));
        m_data[m_cursor] = static_cast<char>(byte);
        m_highNibble = false;
        if (byte == static_cast<unsigned char>(oldValue)) {
            // No change means no record, which also avoids a bogus merge with the previous input
            if (!m_history.isEmpty())
                m_history.last().mergePending = false;
            viewport()->update();
            return;
        }
        EditRecord record;
        record.offset = m_cursor;
        record.oldValue = oldValue;
        record.newValue = static_cast<char>(byte);
        record.beforeCursor = m_cursor;
        record.afterCursor = m_cursor;
        record.beforeAscii = false;
        record.afterAscii = false;
        record.beforeHigh = true;
        record.afterHigh = false;
        record.mergePending = true; // Wait for the low nibble of the same byte to merge into one step
        recordEdit(record);
        viewport()->update();
        return;
    }

    byte = static_cast<unsigned char>((byte & 0xf0) | value);
    m_data[m_cursor] = static_cast<char>(byte);
    m_highNibble = true;
    const bool merge = !m_history.isEmpty() && m_history.last().offset == m_cursor
        && m_history.last().mergePending;
    if (byte == static_cast<unsigned char>(oldValue)) {
        if (!m_history.isEmpty())
            m_history.last().mergePending = false;
        moveCursorTo(m_cursor + 1);
        return;
    }
    if (merge) {
        // Both nibbles entered: merge into a single history record
        EditRecord &last = m_history.last();
        last.newValue = static_cast<char>(byte);
        last.afterCursor = m_cursor + 1;
        last.afterHigh = true;
        last.mergePending = false;
        setModified(m_historyIndex != m_savedHistoryIndex);
    } else {
        EditRecord record;
        record.offset = m_cursor;
        record.oldValue = oldValue;
        record.newValue = static_cast<char>(byte);
        record.beforeCursor = m_cursor;
        record.afterCursor = m_cursor + 1;
        record.beforeAscii = false;
        record.afterAscii = false;
        record.beforeHigh = false;
        record.afterHigh = true;
        recordEdit(record);
    }
    moveCursorTo(m_cursor + 1);
}
