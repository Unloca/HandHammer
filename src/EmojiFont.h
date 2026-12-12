// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef EMOJIFONT_H
#define EMOJIFONT_H

#include <QString>

#include <functional>

class QTextDocument;

// Color emoji font detection and application.
// The code highlighter and the AI session view share this logic so the two never diverge:
// a monochrome symbol glyph (e.g. ✅) supplied by the monospace/body font must be given an
// explicit color font family, otherwise Qt's font fallback stays on the monochrome glyph.
namespace EmojiFont {

// System color emoji font family; empty when not installed, in which case callers should skip
QString colorEmojiFamily();

// Walk the runs of text that should use the color emoji font, calling apply(start, length) per run.
// Composite sequences (surrogate pairs, ZWJ families, skin tone modifiers, keycaps, tag chars) stay intact.
void forEachRun(const QString &text, const std::function<void(int start, int length)> &apply);

// Merge the font family into every emoji run within [from, to) of document.
// Only FontFamilies is set, never the foreground color, so Markdown quote/code colors survive.
// to < 0 means up to the end of the document.
void applyToDocument(QTextDocument *document, int from = 0, int to = -1);

} // namespace EmojiFont

#endif // EMOJIFONT_H
