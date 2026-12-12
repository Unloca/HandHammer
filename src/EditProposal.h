// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef EDITPROPOSAL_H
#define EDITPROPOSAL_H

#include <QMetaType>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

// Unified policy for whole-file rewrites: once an existing file exceeds this line count,
// only local apply_patch edits are accepted. The disk write (MainWindow), the in-turn guard
// (AgentLoop) and the prompt shown to the model all use the same number to avoid drift.
constexpr int kMaxFullRewriteLines = 200;

struct EditProposal
{
    QString path;
    QString content;
    // File deletion: content is empty; the file is removed on write and the old content is
    // restored from history on rollback
    bool deleted = false;
    // Content was staged by a local patch (apply_patch / create_file), not cut off from a
    // full model answer, so it is exempt from the "whole-file rewrite only for small files" rule.
    bool stagedPatch = false;
};

Q_DECLARE_METATYPE(EditProposal)

// Fence opening line: ```edit path=<relative path>, which must start a line.
// Paths may contain spaces (e.g. "Part C Version 2 Doc Audit.md"), so capture the whole line
// after path= first, then let editProposalPath() strip quotes, extra attributes and the trailing fence.
inline const QRegularExpression &editProposalOpening()
{
    static const QRegularExpression pattern(
        QStringLiteral("^```edit[ \\t]+path=(.*)$"));
    return pattern;
}

// Extract the real path from the whole line after path=:
// - quoted forms are supported: "docs/A B.md" or 'docs/A B.md'
// - unquoted paths keep spaces up to an extra attribute (lang=cpp) or a backtick
inline QString editProposalPath(const QString &rest)
{
    QString value = rest.trimmed();
    if (value.isEmpty())
        return QString();

    const QChar quote = value.at(0);
    if (quote == QLatin1Char('"') || quote == QLatin1Char('\'')) {
        const int close = value.indexOf(quote, 1);
        if (close > 0)
            return value.mid(1, close - 1).trimmed();
    }

    static const QRegularExpression terminator(
        QStringLiteral("\\s+[A-Za-z_][A-Za-z0-9_-]*=|`"));
    const QRegularExpressionMatch match = terminator.match(value);
    if (match.hasMatch())
        value.truncate(match.capturedStart());
    return value.trimmed();
}

// Explicit terminator: ```edit end, on its own line (trailing whitespace and CRLF allowed).
// The content itself may be Markdown containing paired ``` fences, so a terminator is the only
// unambiguous way to close the block.
inline bool isEditEndMarker(const QString &line)
{
    return line.trimmed() == QLatin1String("```edit end");
}

// Whether a fence opening line appears anywhere in the text. In truncated answers the fence is
// usually unclosed, so only the opening line is checked to tell whether "the truncated part
// contains a whole-file rewrite".
inline bool hasEditProposalStart(const QString &text)
{
    static const QRegularExpression start(QStringLiteral("^```edit[ \\t]+path="),
                                          QRegularExpression::MultilineOption);
    return start.match(text).hasMatch();
}

// Number of lines in a file body. A trailing newline does not add a line, so "200 lines plus a
// final newline" is not miscounted as 201.
inline int editContentLines(const QString &content)
{
    if (content.isEmpty())
        return 0;
    int lines = content.count(QLatin1Char('\n'));
    if (!content.endsWith(QLatin1Char('\n')))
        ++lines;
    return lines;
}

struct EditProposalBlock
{
    int startLine = -1;   // Fence opening line (inclusive)
    int endLine = -1;     // Closing fence line (inclusive)
    int startOffset = 0;  // Char index of the opening line; rewinds the tail already displayed
    EditProposal proposal;
};

// Parse whole-file rewrite blocks from the text.
//
// The explicit terminator ```edit end is preferred, so the content may safely contain paired
// ``` fences. Legacy format: without a terminator, the last ``` alone on a line before the next
// edit fence is used; that fallback cannot tell code fences inside the content apart, hence the
// new prompt requires the model to emit the terminator.
// Blocks without a closing fence produce nothing (a half-written body must not be written), and
// the caller treats them as truncated.
inline QVector<EditProposalBlock> editProposalBlocks(const QString &text)
{
    QVector<EditProposalBlock> blocks;
    const QStringList lines = text.split(QLatin1Char('\n'));
    const QRegularExpression &opening = editProposalOpening();

    // Start index of each line in the source (every split line is followed by \n except the last)
    QVector<int> lineOffsets(lines.size());
    int offset = 0;
    for (int i = 0; i < lines.size(); ++i) {
        lineOffsets[i] = offset;
        offset += lines.at(i).size() + 1;
    }

    for (int i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch match = opening.match(lines.at(i));
        if (!match.hasMatch())
            continue;

        int segmentEnd = lines.size();
        for (int j = i + 1; j < lines.size(); ++j) {
            if (opening.match(lines.at(j)).hasMatch()) {
                segmentEnd = j;
                break;
            }
        }

        int close = -1;
        for (int j = i + 1; j < segmentEnd; ++j) {
            if (isEditEndMarker(lines.at(j))) {
                close = j;
                break;
            }
        }
        if (close < 0) { // Legacy format fallback
            for (int j = segmentEnd - 1; j > i; --j) {
                if (lines.at(j).trimmed() == QLatin1String("```")) {
                    close = j;
                    break;
                }
            }
        }
        if (close < 0)
            continue;

        EditProposalBlock block;
        block.startLine = i;
        block.endLine = close;
        block.startOffset = lineOffsets.at(i);
        block.proposal.path = editProposalPath(match.captured(1));
        const QStringList contentLines = lines.mid(i + 1, close - i - 1);
        block.proposal.content = contentLines.join(QLatin1Char('\n'));
        if (!contentLines.isEmpty())
            block.proposal.content += QLatin1Char('\n');
        blocks.append(block);

        i = close; // Skip the parsed block so fences inside it are not taken as new blocks
    }
    return blocks;
}

inline QVector<EditProposal> parseEditProposals(const QString &text)
{
    QVector<EditProposal> proposals;
    for (const EditProposalBlock &block : editProposalBlocks(text)) {
        if (!block.proposal.path.isEmpty())
            proposals.append(block.proposal);
    }
    return proposals;
}

// Drop only the given blocks; everything else (including other blocks) is kept as is.
// The in-turn guard uses this to remove just the rejected blocks, leaving the part already
// shown in the UI untouched.
inline QString stripEditProposalBlocks(const QString &text, const QVector<EditProposalBlock> &drop)
{
    if (drop.isEmpty())
        return text;

    const QStringList lines = text.split(QLatin1Char('\n'));
    QVector<bool> removed(lines.size(), false);
    for (const EditProposalBlock &block : drop) {
        for (int i = block.startLine; i <= block.endLine && i < removed.size(); ++i)
            removed[i] = true;
    }

    QStringList kept;
    kept.reserve(lines.size());
    for (int i = 0; i < lines.size(); ++i) {
        if (!removed.at(i))
            kept.append(lines.at(i));
    }
    return kept.join(QLatin1Char('\n'));
}

// Drop every whole-file block and keep only the explanatory prose.
inline QString stripEditProposals(const QString &text)
{
    return stripEditProposalBlocks(text, editProposalBlocks(text));
}

#endif // EDITPROPOSAL_H
