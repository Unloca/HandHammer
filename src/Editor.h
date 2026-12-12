// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef EDITOR_H
#define EDITOR_H

#include <QString>

// Common editor interface shared by the text and hex editors,
// so the main window can load/save/navigate without knowing the concrete type.
class IEditor
{
public:
    virtual ~IEditor() = default;

    virtual bool loadFile(const QString &path, QString *error = nullptr) = 0;
    virtual bool saveFile(QString *error = nullptr) = 0;
    virtual QString filePath() const = 0;
    virtual void gotoLine(int line) = 0; // Text: line number; hex: row (16 bytes per row)
    // Move the cursor to a line/column (column is 0-based; in hex it is the byte offset in the row)
    virtual void gotoPosition(int line, int column) = 0;
    virtual int currentLine() const = 0;   // Current line (1-based)
    virtual int currentColumn() const = 0; // Current column (0-based)
    virtual int cursorOffset() const = 0;  // File byte offset of the cursor
    // Jump to a file byte offset (keeps the same character when switching text/hex)
    virtual void gotoOffset(int offset) = 0;
    virtual int topOffset() const = 0;        // Byte offset of the first visible row
    virtual void setTopOffset(int offset) = 0; // Scroll the row containing offset to the top
    // Scroll minimally so the cursor stays visible
    virtual void scrollCursorIntoView() = 0;
    virtual bool isHex() const = 0;
    virtual bool isDirty() const = 0;
    // Read-only browsing: block edits while AI runs, but keep scroll/select/copy
    virtual void setReadOnly(bool readOnly) { Q_UNUSED(readOnly); }
    // Word wrap: only the text editor supports it, others ignore it
    virtual bool supportsWordWrap() const { return false; }
    virtual void setWordWrapEnabled(bool enabled) { Q_UNUSED(enabled); }
};

#endif // EDITOR_H
