// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TokenBudget.h"

#include <QVector>
#include <QtGlobal>

namespace {

// Single check for CJK and fullwidth characters. Covers radicals/punctuation, kana,
// Hangul, unified and compatibility ideographs, fullwidth forms, and Ext-B+ ideographs.
bool isCjk(uint codePoint)
{
    return (codePoint >= 0x2E80 && codePoint <= 0x9FFF)
           || (codePoint >= 0xAC00 && codePoint <= 0xD7AF)
           || (codePoint >= 0xF900 && codePoint <= 0xFAFF)
           || (codePoint >= 0xFE30 && codePoint <= 0xFE4F)
           || (codePoint >= 0xFF00 && codePoint <= 0xFFEF)
           || (codePoint >= 0x20000 && codePoint <= 0x3FFFF);
}

qint64 ceilDiv(qint64 value, qint64 divisor)
{
    return value <= 0 ? 0 : (value + divisor - 1) / divisor;
}

} // namespace

TokenBreakdown TokenEstimator::analyze(const QString &text) const
{
    TokenBreakdown result;
    const QVector<uint> codePoints = text.toUcs4();
    for (uint codePoint : codePoints) {
        if (codePoint < 0x80)
            ++result.asciiChars;
        else if (isCjk(codePoint))
            ++result.cjkChars;
        else
            ++result.otherChars;
    }
    const qint64 base = ceilDiv(result.asciiChars, 4) + result.cjkChars
                        + ceilDiv(result.otherChars, 2);
    result.tokens = base > 0 ? qMax<qint64>(1, qRound64(base * m_scale)) : 0;
    return result;
}

qint64 TokenEstimator::estimateUtf8(const QByteArray &bytes) const
{
    return estimate(QString::fromUtf8(bytes));
}

TokenizerSpec tokenizerSpecFromName(const QString &name)
{
    TokenizerSpec spec;
    const QString trimmed = name.trimmed();
    spec.name = trimmed.isEmpty() ? QStringLiteral("heuristic") : trimmed;
    return spec;
}

qint64 usableInputTokens(int contextTokens, bool aggressive)
{
    const int tokens = contextTokens > 0 ? contextTokens : 128000;
    // Output and input share one window, so reserve room for the output first
    const int reserve = qBound(2048, tokens / 8, 16384);
    const qint64 usable = qMax<qint64>(1024, tokens - reserve);
    return aggressive ? usable / 4 : usable * 85 / 100;
}

double tokenErrorPercent(qint64 estimated, qint64 actual)
{
    if (actual <= 0)
        return 0.0;
    return (static_cast<double>(estimated - actual) / static_cast<double>(actual)) * 100.0;
}
