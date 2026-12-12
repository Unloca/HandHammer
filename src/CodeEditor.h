// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef CODEEDITOR_H
#define CODEEDITOR_H

#include "Editor.h"

#include <QPlainTextEdit>
#include <QTextDocument>

#include <QDateTime>

#include "SafeFileWriter.h"
#include "TextFileCodec.h"

#include <functional>

class QCompleter;
class QContextMenuEvent;
class QFocusEvent;
class QKeyEvent;
class QStringListModel;
class QTimer;

class SyntaxHighlighter;
class CodeEditor;

// One diagnostic in the editor (line/column 0-based, same as LSP)
struct EditorDiagnostic
{
    int startLine = 0;
    int startColumn = 0;
    int endLine = 0;
    int endColumn = 0;
    int severity = 1; // 1=Error 2=Warning 3=Info 4=Hint
    QString message;
};

// Line number gutter: attached to the left of CodeEditor and delegates painting back to it
class LineNumberArea : public QWidget
{
public:
    explicit LineNumberArea(CodeEditor *editor);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    CodeEditor *m_editor = nullptr;
};

// Code editor: line numbers, current-line highlight, per-file-type syntax highlighting, file I/O
class CodeEditor : public QPlainTextEdit, public IEditor
{
    Q_OBJECT

public:
    explicit CodeEditor(QWidget *parent = nullptr);
    ~CodeEditor() override;

    bool loadFile(const QString &path, QString *error = nullptr) override; // Load file contents
    bool saveFile(QString *error = nullptr) override;                      // Write back to the original file
    bool saveFileAs(const QString &path, QString *error = nullptr);

    // External-change detection: record a disk mtime+size baseline on open/save and compare before saving.
    // Saving is blocked by default when another program changed the file, so their edits are not silently lost.
    // Does not use the index fileStats: works equally for small unindexed and non-project files.
    bool isFileExternallyModified() const;
    bool externalChangeWarningEnabled() const { return m_warnOnExternalChange; }
    void setExternalChangeWarningEnabled(bool enabled) { m_warnOnExternalChange = enabled; }
    // Rebuild the baseline from the current disk state (after reload, or once the user confirms overwriting)
    void refreshExternalChangeBaseline();

    QString filePath() const override { return m_filePath; }
    void setFilePath(const QString &path) { m_filePath = path; }

    // Set candidate source: prefix is the identifier before the cursor, filePath the file, limit the cap
    void setCompletionProvider(std::function<QStringList(const QString &prefix,
                                                         const QString &filePath,
                                                         int limit)> provider);
    // Set member source: object is the variable before . or ->, prefix is the member prefix typed
    void setMemberCompletionProvider(std::function<QStringList(const QString &object,
                                                               const QString &prefix,
                                                               const QString &filePath,
                                                               int limit)> provider);
    // Set assignment RHS source: object may be empty (initializer like .member =), member is the target
    void setValueCompletionProvider(std::function<QStringList(const QString &object,
                                                              const QString &member,
                                                              const QString &prefix,
                                                              const QString &filePath,
                                                              int limit)> provider);

    void gotoLine(int line) override; // Move to the given line (1-based) and center it
    void refreshCompletionPopup();    // Reopen the popup at the cursor after candidates update asynchronously
    bool manualCompletionActive() const { return m_manualCompletion; }
    void gotoPosition(int line, int column) override; // Place the cursor at line/column (column 0-based)
    int currentLine() const override;   // Line the cursor is on (1-based)
    int currentColumn() const override; // Column the cursor is on (0-based)
    int cursorOffset() const override;  // File byte offset of the cursor
    void gotoOffset(int offset) override; // Move to a file byte offset
    int topOffset() const override;       // Byte offset where the first visible line starts
    void setTopOffset(int offset) override; // Scroll the line containing this offset to the top
    void scrollCursorIntoView() override;   // Scroll minimally to reveal the cursor when hidden
    bool isHex() const override { return false; }
    bool isDirty() const override { return document()->isModified(); }
    void setReadOnly(bool readOnly) override; // Read-only browsing: no typing, scrolling/selection/copy kept
    // Word wrap: when on, long lines wrap at the viewport width (off by default)
    bool supportsWordWrap() const override { return true; }
    void setWordWrapEnabled(bool enabled) override;
    bool wordWrapEnabled() const { return lineWrapMode() != QPlainTextEdit::NoWrap; }

    // clangd diagnostics: squiggly underline plus hover tooltip; an empty list clears them
    void setDiagnostics(const QVector<EditorDiagnostic> &diagnostics);
    void clearDiagnostics() { setDiagnostics({}); }
    QVector<EditorDiagnostic> diagnostics() const { return m_diagnostics; }
    // Hover (with Ctrl held) for type/doc info; empty when unset or the service is not ready
    void setHoverProvider(std::function<QString(int line, int column)> provider);

    // Called from the line number gutter
    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);

signals:
    void gotoDefinitionRequested(const QString &word); // Context menu: go to definition
    void gotoPrototypeRequested(const QString &word);  // Context menu: go to prototype
    void findCallersRequested(const QString &word);     // Context menu: find callers
    void askAiRequested();                              // Context menu: ask the AI about the selection
    void renameSymbolRequested(const QString &word, int line, int column); // Context menu: rename symbol

protected:
    void resizeEvent(QResizeEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void updateLineNumberAreaWidth(int newBlockCount);
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightCurrentLine();
    void scheduleCompletionUpdate();
    void updateCompletionPopup();
    void insertCompletion(const QString &completion);

private:
    // Full identifier at the given position; falls back to the word under the cursor
    QString wordAt(const QPoint &pos) const;
    QString prefixUnderCursor() const;                          // identifier prefix before the cursor
    QStringList localWords(const QString &prefix, int limit) const; // words visible in the current file
    bool memberAccessUnderCursor(QString *object, QString *prefix) const; // whether after obj. / obj->
    bool assignmentUnderCursor(QString *object, QString *member, QString *prefix) const; // whether after obj.member =
    void hideCompletion();
    void setCompletionRow(int row);       // keep internal selection and popup highlight in sync
    void moveCompletionSelection(int delta);
    QString currentCompletion() const;    // current highlighted candidate, without QCompleter internals
    void rebuildExtraSelections();         // rebuild current-line highlight and diagnostic underlines together

    LineNumberArea *m_lineNumberArea = nullptr;
    SyntaxHighlighter *m_highlighter = nullptr;
    QCompleter *m_completer = nullptr;
    QStringListModel *m_completionModel = nullptr;
    QTimer *m_completionTimer = nullptr;
    std::function<QStringList(const QString &, const QString &, int)> m_completionProvider;
    std::function<QStringList(const QString &, const QString &, const QString &, int)> m_memberCompletionProvider;
    std::function<QStringList(const QString &, const QString &, const QString &, const QString &, int)> m_valueCompletionProvider;
    QStringList m_completionCandidates; // candidates of the current popup, in list order
    int m_completionIndex = 0;          // index of the highlighted item
    bool m_manualCompletion = false;    // this popup was opened by Ctrl+Space
    bool m_insertingCompletion = false; // writing a completion, so it does not retrigger
    QString m_filePath;
    DecodedTextFile m_fileMeta; // encoding/BOM/EOL recorded on open, written back verbatim on save

    QVector<EditorDiagnostic> m_diagnostics;
    std::function<QString(int, int)> m_hoverProvider;

    // Disk baseline: not a copy of index fileStats, it only protects saving for this tab
    QDateTime m_baselineModified;
    qint64 m_baselineSize = 0;
    bool m_hasBaseline = false;
    bool m_warnOnExternalChange = true;
};

#endif // CODEEDITOR_H
