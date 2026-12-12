// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIEDITDIALOG_H
#define AIEDITDIALOG_H

#include <QDialog>
#include <QPlainTextEdit>
#include <QString>
#include <QVector>

class QLabel;

// One line of a line-level diff: kind decides the prefix and background tint
struct DiffLine
{
    enum Kind { Context, Added, Removed };
    Kind kind = Context;
    QString text;
};

namespace TextDiff {
// Line-by-line compare: equal prefix/suffix stays as context, the rest uses LCS for a minimal edit script
QVector<DiffLine> compute(const QString &oldText, const QString &newText);
} // namespace TextDiff

// Read-only line-by-line diff view: +/- prefixes and tinted added/removed lines.
// Shared by AI edit previews and history rollback previews.
class DiffView : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit DiffView(QWidget *parent = nullptr);

    void setDiff(const QString &oldText, const QString &newText);
    int addedLines() const { return m_added; }
    int removedLines() const { return m_removed; }

private:
    int m_added = 0;
    int m_removed = 0;
};

// Diff preview for an AI-suggested rewrite: the caller writes to disk/editor only after confirmation
class AiEditDialog : public QDialog
{
    Q_OBJECT

public:
    AiEditDialog(const QString &path, const QString &oldText, const QString &newText,
                 QWidget *parent = nullptr);

    int addedLines() const;
    int removedLines() const;

private:
    QLabel *m_summary = nullptr;
    DiffView *m_view = nullptr;
};

#endif // AIEDITDIALOG_H
