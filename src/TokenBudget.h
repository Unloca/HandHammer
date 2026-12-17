// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TOKENBUDGET_H
#define TOKENBUDGET_H

#include <QByteArray>
#include <QString>

// Tokenizer selection used for budget estimation.
// Only the built-in weighted heuristic is implemented for now (separate weights for
// ASCII / Chinese / other); name/dataPath is the schema reserved for the future
// "optional exact tokenizer": any unknown name falls back to
// heuristic, so the budget never breaks.
struct TokenizerSpec
{
    QString name = QStringLiteral("heuristic");
    QString dataPath; // reserved: vocab/model path for an exact tokenizer

    bool isHeuristic() const
    {
        return name.isEmpty() || name == QLatin1String("heuristic");
    }
};

// Character makeup of a text, used to explain estimates and trace errors.
struct TokenBreakdown
{
    qint64 asciiChars = 0; // 0x00-0x7F
    qint64 cjkChars = 0;   // Han/kana/Hangul/fullwidth, etc.
    qint64 otherChars = 0; // remaining Unicode characters
    qint64 tokens = 0;     // estimated token count
};

// Token estimator for the context budget.
//
// Weighting rules (rounded conservatively, prefer overestimating):
//   - ASCII: 4 chars / token
//   - CJK (Chinese, etc.): 1 char / token
//   - other Unicode: 2 chars / token
// These weights hold up better on mixed "code + Chinese comments" corpora than the
// old UTF-8 bytes / 3.2: it overestimated ASCII by about 25% and slightly
// underestimated Chinese, so budget decisions now track real usage more closely.
class TokenEstimator
{
public:
    void setSpec(const TokenizerSpec &spec) { m_spec = spec; }
    TokenizerSpec spec() const { return m_spec; }

    // Adaptive calibration factor: actual server prompt_tokens / heuristic estimate. Token
    // density for different models and corpora (JSON, code, chat template overhead) can
    // deviate from the base weights by 25%+, so callers update this after reading usage.
    // The default 1.0 keeps the base estimate.
    double scale() const { return m_scale; }
    void setScale(double scale) { m_scale = scale > 0.0 ? scale : 1.0; }

    TokenBreakdown analyze(const QString &text) const;
    qint64 estimate(const QString &text) const { return analyze(text).tokens; }
    // Estimate after decoding as UTF-8; invalid byte sequences count as "other".
    qint64 estimateUtf8(const QByteArray &bytes) const;

private:
    TokenizerSpec m_spec;
    double m_scale = 1.0;
};

// Convert a configured tokenizer name into a spec. Empty or unknown values fall back to heuristic.
TokenizerSpec tokenizerSpecFromName(const QString &name);

// Derive usable input tokens from the model context window: first reserve room for
// output, then keep an 85% safety margin; on overflow recovery, squeeze to a quarter
// of the window.
qint64 usableInputTokens(int contextTokens, bool aggressive);

// "Measurable budget error": deviation of estimated from actual as a percentage,
// positive meaning overestimation. Returns 0 when actual <= 0 (server returned no
// usage, so nothing to calibrate against).
double tokenErrorPercent(qint64 estimated, qint64 actual);

#endif // TOKENBUDGET_H
