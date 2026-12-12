// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef HEXEDITOR_H
#define HEXEDITOR_H

#include "Editor.h"

#include <QAbstractScrollArea>
#include <QByteArray>
#include <QScrollBar>
#include <QVector>

// Hex editor: opens binary files with non-printable bytes and supports byte-level read/write
class HexEditor : public QAbstractScrollArea, public IEditor
{
    Q_OBJECT

public:
    explicit HexEditor(QWidget *parent = nullptr);

    bool loadFile(const QString &path, QString *error = nullptr) override;
    bool saveFile(QString *error = nullptr) override;
    QString filePath() const override { return m_filePath; }
    void gotoLine(int line) override; // A "line" here is one 16-byte display row
    void gotoPosition(int line, int column) override; // Row + byte offset within the row (0..15)
    int currentLine() const override { return m_cursor / bytesPerRow() + 1; }
    int currentColumn() const override { return m_cursor % bytesPerRow(); }
    int cursorOffset() const override { return m_cursor; }
    void gotoOffset(int offset) override { moveCursorTo(offset); }
    int topOffset() const override { return verticalScrollBar()->value() * bytesPerRow(); }
    void setTopOffset(int offset) override
    {
        verticalScrollBar()->setValue(qMax(0, offset) / bytesPerRow());
    }
    void scrollCursorIntoView() override { ensureCursorVisible(); }
    bool isHex() const override { return true; }
    bool isDirty() const override { return m_modified; }
    // Read-only browsing: block byte edits and undo/redo, keep arrow keys/paging
    void setReadOnly(bool readOnly) override { m_readOnly = readOnly; }

    // Byte-level undo/redo: one step per finished byte; two consecutive nibble inputs merge
    void undo();
    void redo();
    bool canUndo() const { return m_historyIndex > 0; }
    bool canRedo() const { return m_historyIndex < m_history.size(); }

signals:
    void modifiedChanged(bool modified);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    static int bytesPerRow() { return 16; }
    int rowCount() const;
    int offsetWidth() const;
    int hexWidth() const;
    int asciiX() const;
    int contentWidth() const;
    int visibleRows() const;

    void updateScrollBars();
    void ensureCursorVisible();
    void moveCursorTo(int position);
    void setModified(bool modified);
    // Byte index under the mouse position, -1 if invalid; inAscii reports whether it hit the ASCII pane
    int byteAt(const QPoint &pos, bool *inAscii) const;

    // One byte edit: undo writes oldValue back, redo writes newValue
    struct EditRecord
    {
        int offset = 0;
        char oldValue = 0;
        char newValue = 0;
        int beforeCursor = 0;
        int afterCursor = 0;
        bool beforeAscii = false;
        bool afterAscii = false;
        bool beforeHigh = true;
        bool afterHigh = true;
        bool mergePending = false; // High nibble just typed; waiting for the low nibble of the same byte
    };
    void recordEdit(const EditRecord &record);
    void applyHistoryState(bool forward);

    QByteArray m_data;
    QString m_filePath;
    QVector<EditRecord> m_history;
    int m_historyIndex = 0;       // Number of applied history entries, also the redo start
    int m_savedHistoryIndex = 0;  // History position at the last save or load
    int m_cursor = 0;            // Current byte index
    bool m_highNibble = true;    // Whether hex input is editing the high or low 4 bits
    bool m_asciiColumn = false;  // Last click landed in the ASCII pane
    bool m_modified = false;
    bool m_readOnly = false;     // Read-only browsing: no byte edits while AI runs
    int m_charWidth = 0;
    int m_lineHeight = 0;
};

#endif // HEXEDITOR_H
