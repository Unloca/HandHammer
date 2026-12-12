// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "EmojiFont.h"

#include <QFont>
#include <QFontDatabase>
#include <QHash>
#include <QPair>
#include <QRawFont>
#include <QStringList>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QVector>

namespace {

// System color emoji family: monospace code fonts usually ship monochrome symbol glyphs (e.g. ✅ in
// DejaVu Sans), and Qt's fallback stops there instead of seeking a color font, so ask for it explicitly.
QString findColorEmojiFamily()
{
    static const QStringList preferred = {QStringLiteral("Noto Color Emoji"),
                                          QStringLiteral("Apple Color Emoji"),
                                          QStringLiteral("Segoe UI Emoji")};
    const QStringList installed = QFontDatabase().families();
    for (const QString &family : preferred) {
        if (installed.contains(family))
            return family;
    }
    return QString();
}

// Broad candidates: symbols in these blocks may request emoji presentation via U+FE0F
bool isEmojiCandidate(uint codePoint)
{
    return (codePoint >= 0x1F000 && codePoint <= 0x1FAFF)
        || (codePoint >= 0x2190 && codePoint <= 0x21FF)
        || (codePoint >= 0x2300 && codePoint <= 0x23FF)
        || (codePoint >= 0x25A0 && codePoint <= 0x27BF)
        || (codePoint >= 0x2900 && codePoint <= 0x297F)
        || (codePoint >= 0x2B00 && codePoint <= 0x2BFF) || codePoint == 0x00A9
        || codePoint == 0x00AE || codePoint == 0x203C || codePoint == 0x2049
        || codePoint == 0x2122 || codePoint == 0x2139 || codePoint == 0x24C2
        || codePoint == 0x3030 || codePoint == 0x303D || codePoint == 0x3297
        || codePoint == 0x3299;
}

// Keycap sequence base characters: #, *, 0-9
bool isKeycapBase(uint codePoint)
{
    return codePoint == 0x23 || codePoint == 0x2A
        || (codePoint >= 0x30 && codePoint <= 0x39);
}

// Code points with emoji presentation by default (Unicode Emoji_Presentation=Yes).
// Supplementary planes are taken whole; BMP must be per code point, or text symbols like ✓ ★ → get colored.
bool isEmojiPresentation(uint codePoint)
{
    if (codePoint >= 0x1F000 && codePoint <= 0x1FAFF)
        return true;

    static const QVector<QPair<uint, uint>> ranges = {
        {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3},
        {0x25FD, 0x25FE}, {0x2614, 0x2615}, {0x2648, 0x2653}, {0x267F, 0x267F},
        {0x2693, 0x2693}, {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE},
        {0x26C4, 0x26C5}, {0x26CE, 0x26CE}, {0x26D4, 0x26D4}, {0x26EA, 0x26EA},
        {0x26F2, 0x26F3}, {0x26F5, 0x26F5}, {0x26FA, 0x26FA}, {0x26FD, 0x26FD},
        {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C},
        {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797},
        {0x27B0, 0x27B0}, {0x27BF, 0x27BF}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50},
        {0x2B55, 0x2B55}};
    for (const auto &range : ranges) {
        if (codePoint >= range.first && codePoint <= range.second)
            return true;
    }
    return false;
}

// Joiners and modifiers that form one glyph with the preceding emoji: variation selectors, ZWJ, skin tone, keycap, tags
bool isEmojiExtension(uint codePoint)
{
    return codePoint == 0xFE0F || codePoint == 0x200D || codePoint == 0x20E3
        || (codePoint >= 0x1F3FB && codePoint <= 0x1F3FF)
        || (codePoint >= 0xE0020 && codePoint <= 0xE007F);
}

// QFontMetrics::inFontUcs4 walks the fallback chain and is almost always true for color emoji fonts;
// QRawFont queries only that font, so non-emoji code points are filtered out correctly.
bool hasColorGlyph(uint codePoint)
{
    static const QRawFont rawFont = QRawFont::fromFont(QFont{findColorEmojiFamily()});
    static QHash<uint, bool> cache;
    const auto cached = cache.constFind(codePoint);
    if (cached != cache.constEnd())
        return cached.value();
    const bool supported = rawFont.isValid() && rawFont.supportsCharacter(codePoint);
    cache.insert(codePoint, supported);
    return supported;
}

uint codePointAt(const QString &text, int index, int *length)
{
    const QChar high = text.at(index);
    if (high.isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate()) {
        *length = 2;
        return QChar::surrogateToUcs4(high, text.at(index + 1));
    }
    *length = 1;
    return high.unicode();
}

} // namespace

namespace EmojiFont {

QString colorEmojiFamily()
{
    static const QString family = findColorEmojiFamily();
    return family;
}

void forEachRun(const QString &text, const std::function<void(int, int)> &apply)
{
    if (text.isEmpty() || colorEmojiFamily().isEmpty())
        return;

    int index = 0;
    while (index < text.size()) {
        int length = 0;
        const uint codePoint = codePointAt(text, index, &length);

        // Keycap sequence: # * 0-9 + U+FE0F + U+20E3; the base character is not in an emoji block
        if (isKeycapBase(codePoint) && index + length + 1 < text.size()
            && text.at(index + length).unicode() == 0xFE0F
            && text.at(index + length + 1).unicode() == 0x20E3) {
            apply(index, length + 2);
            index += length + 2;
            continue;
        }

        if (!isEmojiCandidate(codePoint)) {
            index += length;
            continue;
        }

        // Followed by U+FE0E (text presentation selector): honor text style, no color font
        if (index + length < text.size() && text.at(index + length).unicode() == 0xFE0E) {
            index += length + 1;
            continue;
        }

        // Default-emoji code points apply directly; text-presentation symbols count only with an explicit U+FE0F
        const bool requestedEmoji = index + length < text.size()
            && text.at(index + length).unicode() == 0xFE0F;
        if ((!isEmojiPresentation(codePoint) && !requestedEmoji) || !hasColorGlyph(codePoint)) {
            index += length;
            continue;
        }

        // Fold variation selectors, ZWJ, skin tones and keycaps into one run so compound emoji stay whole
        int end = index + length;
        while (end < text.size()) {
            int nextLength = 0;
            const uint next = codePointAt(text, end, &nextLength);
            if (isEmojiExtension(next)) {
                end += nextLength;
                continue;
            }
            const bool afterJoiner = text.at(end - 1).unicode() == 0x200D;
            if (afterJoiner && isEmojiCandidate(next) && hasColorGlyph(next)) {
                end += nextLength;
                continue;
            }
            break;
        }

        apply(index, end - index);
        index = end;
    }
}

void applyToDocument(QTextDocument *document, int from, int to)
{
    const QString family = colorEmojiFamily();
    if (!document || family.isEmpty())
        return;

    const int last = document->characterCount() - 1;
    from = qMax(0, from);
    to = to < 0 ? last : qMin(to, last);
    if (from >= to)
        return;

    QTextBlock block = document->findBlock(from);
    while (block.isValid() && block.position() < to) {
        const QString text = block.text();
        const int base = block.position();
        const int localFrom = qMax(0, from - base);
        const int localTo = qMin(text.size(), to - base);
        if (localFrom < localTo) {
            const QString slice = text.mid(localFrom, localTo - localFrom);
            forEachRun(slice, [&](int start, int length) {
                QTextCursor cursor(document);
                cursor.setPosition(base + localFrom + start);
                cursor.setPosition(base + localFrom + start + length, QTextCursor::KeepAnchor);
                QTextCharFormat format;
                format.setFontFamilies(QStringList{family});
                cursor.mergeCharFormat(format);
            });
        }
        block = block.next();
    }
}

} // namespace EmojiFont
