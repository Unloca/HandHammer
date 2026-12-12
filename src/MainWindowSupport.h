// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef MAINWINDOWSUPPORT_H
#define MAINWINDOWSUPPORT_H

#include "IndexBuilder.h"

#include <QAbstractTableModel>
#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

class QWidget;

// Default panel widths: left project tree / right panel (which hosts the AI assistant).
// Directories that saved their own width use the saved value; the rest fall back to these defaults.
inline constexpr int kDefaultProjectDockWidth = 260;
inline constexpr int kDefaultSideDockWidth = 520;

// How the user chose to handle unsaved changes
enum class SaveChoice { Save, Discard, Cancel };

// Background result of an automatic incremental update: data only, merging and UI updates happen on the UI thread
struct AutoIndexRefreshResult
{
    QStringList added;              // New files (relative to rootDir)
    QStringList touched;            // Files handled this round (modified + added)
    QStringList missing;            // Files gone by handling time, treated as deletions
    QVector<KeywordRecord> records; // Parse results for touched
    QHash<QString, FileStat> stats; // New baseline for touched
    bool canceled = false;
    QString error;
};

// Read-only keyword table model: data comes straight from m_keywords, avoiding one item object per row
class KeywordModel : public QAbstractTableModel
{
public:
    explicit KeywordModel(const QVector<KeywordRecord> *records, QObject *parent = nullptr)
        : QAbstractTableModel(parent)
        , m_records(records)
    {
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : m_records->size();
    }

    int columnCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : 4;
    }

    QVariant data(const QModelIndex &index, int role) const override;

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    // Refresh the header texts after a language switch
    void refreshHeaders()
    {
        emit headerDataChanged(Qt::Horizontal, 0, columnCount() - 1);
    }

    // Refresh the whole view after the keyword set changes
    void reload()
    {
        beginResetModel();
        endResetModel();
    }

private:
    const QVector<KeywordRecord> *m_records = nullptr;
};

// Code style inferred from the existing code
struct DetectedStyle
{
    bool ok = false;         // Whether a style was parsed successfully
    bool useTabs = false;    // Indent with tabs
    int indentWidth = 4;     // Space indentation width
    bool allmanBraces = true; // Braces on their own line (Allman), otherwise K&R
};

// Roughly infer the current code style from indentation and brace placement; ok = false when undetectable
DetectedStyle detectCodeStyle(const QString &text);

// Build astyle arguments from the inferred style
QStringList astyleArgsForStyle(const DetectedStyle &style);

// Prompt for manual astyle arguments; returns an empty list on cancel or empty input
QStringList askAstyleArgs(QWidget *parent, const QString &prompt, const QString &defaultText);

// Ask the user how to handle unsaved changes. Qt does not ship Simplified Chinese translations for
// the standard buttons, so they would render in English; Chinese button texts are used instead.
SaveChoice askSaveChanges(QWidget *parent, const QString &title, const QString &text,
                          bool allowDiscard, const QString &saveText = QString());

// Replace all matches in the text and return the count; find is treated as plain text (escaped as regex internally)
int replaceAllInText(QString &text, const QString &find, const QString &replace,
                     bool caseSensitive, bool wholeWord);

// File types astyle supports: the C/C++ family, Objective-C, C#, Java
bool isAstyleSupportedFile(const QString &path);

// "Explain selected code" is offered only for real source files: plain text, Markdown, JSON,
// XML/HTML and other data/markup files are excluded
bool isSourceCodeFile(const QString &path);

// Whether the file is binary: contains a NUL byte, or control characters exceed 5%
bool looksBinary(const QByteArray &data);

// Known image extensions: tell the user instead of silently opening them as text/hex.
// Note that .svg is not included: it is text, and editing it directly is more useful than previewing.
bool isImageFile(const QString &path);

// Office document extensions: opened with the system default handler on double click.
// They are binary but a hex view is pointless; binaries outside the whitelist stay in the editor.
bool isExternalDocumentFile(const QString &path);

// Web files that can be opened in an external browser
bool isHtmlFile(const QString &path);

// External browser priority: Firefox first, then Chrome-based; returns an empty string for the
// system default when neither is found. PATH is re-read on every call so a fresh install works
// without a restart and tests can inject a fake executable.
QString detectExternalBrowser();

#endif // MAINWINDOWSUPPORT_H
