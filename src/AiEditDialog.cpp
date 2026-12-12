// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiEditDialog.h"

#include <QColor>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVBoxLayout>

namespace {

// When both texts exceed this size, skip LCS and replace the whole block to avoid huge memory use
constexpr int kMaxDiffCells = 1000000;

void appendLines(QVector<DiffLine> *out, const QStringList &lines, DiffLine::Kind kind)
{
    for (const QString &line : lines)
        out->append(DiffLine{kind, line});
}

// LCS dynamic programming over the middle diff, backtracked into ordered added/removed lines
void diffMiddle(const QStringList &oldLines, const QStringList &newLines, QVector<DiffLine> *out)
{
    const int n = oldLines.size();
    const int m = newLines.size();

    if (static_cast<qint64>(n) * m > kMaxDiffCells) {
        appendLines(out, oldLines, DiffLine::Removed);
        appendLines(out, newLines, DiffLine::Added);
        return;
    }

    // lcs[i][j] = length of the longest common subsequence of oldLines[i..] and newLines[j..]
    QVector<int> table((n + 1) * (m + 1), 0);
    const auto at = [m, &table](int i, int j) -> int & { return table[i * (m + 1) + j]; };
    for (int i = n - 1; i >= 0; --i) {
        for (int j = m - 1; j >= 0; --j) {
            if (oldLines.at(i) == newLines.at(j))
                at(i, j) = at(i + 1, j + 1) + 1;
            else
                at(i, j) = qMax(at(i + 1, j), at(i, j + 1));
        }
    }

    int i = 0;
    int j = 0;
    while (i < n && j < m) {
        if (oldLines.at(i) == newLines.at(j)) {
            out->append(DiffLine{DiffLine::Context, oldLines.at(i)});
            ++i;
            ++j;
        } else if (at(i + 1, j) >= at(i, j + 1)) {
            out->append(DiffLine{DiffLine::Removed, oldLines.at(i)});
            ++i;
        } else {
            out->append(DiffLine{DiffLine::Added, newLines.at(j)});
            ++j;
        }
    }
    while (i < n) {
        out->append(DiffLine{DiffLine::Removed, oldLines.at(i)});
        ++i;
    }
    while (j < m) {
        out->append(DiffLine{DiffLine::Added, newLines.at(j)});
        ++j;
    }
}

} // namespace

QVector<DiffLine> TextDiff::compute(const QString &oldText, const QString &newText)
{
    QStringList oldLines = oldText.split(QLatin1Char('\n'));
    QStringList newLines = newText.split(QLatin1Char('\n'));

    // Strip the common prefix/suffix first and only look at the part that really changed
    int prefix = 0;
    while (prefix < oldLines.size() && prefix < newLines.size()
           && oldLines.at(prefix) == newLines.at(prefix))
        ++prefix;

    int suffix = 0;
    while (suffix < oldLines.size() - prefix && suffix < newLines.size() - prefix
           && oldLines.at(oldLines.size() - 1 - suffix) == newLines.at(newLines.size() - 1 - suffix))
        ++suffix;

    QVector<DiffLine> result;
    appendLines(&result, oldLines.mid(0, prefix), DiffLine::Context);
    diffMiddle(oldLines.mid(prefix, oldLines.size() - prefix - suffix),
               newLines.mid(prefix, newLines.size() - prefix - suffix), &result);
    appendLines(&result, oldLines.mid(oldLines.size() - suffix), DiffLine::Context);
    return result;
}

DiffView::DiffView(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(qMax(9, mono.pointSize()));
    setFont(mono);
}

void DiffView::setDiff(const QString &oldText, const QString &newText)
{
    const QVector<DiffLine> lines = TextDiff::compute(oldText, newText);

    m_added = 0;
    m_removed = 0;
    QString diffText;
    diffText.reserve(oldText.size() + newText.size() + lines.size());
    for (const DiffLine &line : lines) {
        QChar mark = QLatin1Char(' ');
        if (line.kind == DiffLine::Added) {
            mark = QLatin1Char('+');
            ++m_added;
        } else if (line.kind == DiffLine::Removed) {
            mark = QLatin1Char('-');
            ++m_removed;
        }
        diffText += mark + line.text + QLatin1Char('\n');
    }

    setPlainText(diffText);

    // Tint whole lines by diff kind (must run after setPlainText so blocks map 1:1 to diff lines)
    QTextBlock block = document()->begin();
    for (const DiffLine &line : lines) {
        if (!block.isValid())
            break;
        if (line.kind != DiffLine::Context) {
            QTextCursor cursor(block);
            cursor.select(QTextCursor::BlockUnderCursor);
            QTextCharFormat format;
            format.setBackground(line.kind == DiffLine::Added
                                     ? QColor(0xe6, 0xff, 0xed)
                                     : QColor(0xff, 0xee, 0xf0));
            cursor.mergeCharFormat(format);
        }
        block = block.next();
    }
}

AiEditDialog::AiEditDialog(const QString &path, const QString &oldText, const QString &newText,
                           QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Change suggested by the AI"));

    auto *layout = new QVBoxLayout(this);

    m_view = new DiffView(this);
    m_view->setDiff(oldText, newText);

    m_summary = new QLabel(tr("File: %1    %2 line(s) added, %3 line(s) removed")
                               .arg(QFileInfo(path).fileName())
                               .arg(m_view->addedLines())
                               .arg(m_view->removedLines()),
                           this);
    layout->addWidget(m_summary);
    layout->addWidget(m_view, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Apply changes"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Discard"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Same as the AI settings dialog: raise the minimum size to the layout's real need so nothing shifts when squeezed
    layout->activate();
    const QSize needed = layout->sizeHint();
    resize(qMax(720, needed.width()), qMax(480, needed.height()));
    setMinimumSize(qMin(720, needed.width()), qMin(400, needed.height()));
}

int AiEditDialog::addedLines() const
{
    return m_view->addedLines();
}

int AiEditDialog::removedLines() const
{
    return m_view->removedLines();
}
