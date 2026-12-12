// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIMODELSTORE_H
#define AIMODELSTORE_H

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

// Capability parameters of a single model. When contextTokens is 0, price is below 0 or
// tokenizer is empty, the same-named defaults on AiModelProfile apply (no config migration
// needed).
struct AiModelCaps
{
    int contextTokens = 0;
    double priceInPerMTok = -1.0;
    double priceOutPerMTok = -1.0;
    QString tokenizer;

    bool operator==(const AiModelCaps &other) const
    {
        return contextTokens == other.contextTokens
            && qFuzzyCompare(priceInPerMTok + 1.0, other.priceInPerMTok + 1.0)
            && qFuzzyCompare(priceOutPerMTok + 1.0, other.priceOutPerMTok + 1.0)
            && tokenizer == other.tokenizer;
    }
};

// One usable model configuration. Only stores fields related to service addressing;
// behavior options such as timeout, retries and system prompt still come from the global
// OpenAiCompatProvider::Config.
struct AiModelProfile
{
    // Stable identifier: session records use it to locate the config, so it survives
    // add/remove/reorder/rename
    QString id;
    QString name;    // display name, e.g. "腾讯云 DeepSeek"
    QString baseUrl; // base URL, e.g. https://api.lkeap.cloud.tencent.com/v1
    QString apiKey;  // Bearer token
    QString model;   // current model id, e.g. deepseek-v3
    QStringList models; // discovered models; the AI assistant panel can switch between them directly
    // Model context window (tokens). AgentLoop uses it to estimate system + history + tool
    // results and trims in stages before exceeding it; default 128K, adjust per model.
    int contextTokens = 128000;
    // P2-4: tokenizer used for budget estimation. Empty or "heuristic" means the built-in
    // ASCII/Chinese weighted estimator; the field is already persisted as a hook for a
    // future exact tokenizer, and unknown values fall back automatically.
    QString tokenizer;
    // Hard cap on tool-call rounds. Different models/scenarios need different budgets: at
    // the soft cap (5/8) the model is asked to converge, at the hard cap tools are disabled
    // to force a wrap-up. Default matches OpenAiCompatProvider::Config.
    int maxToolRounds = 128;
    // Input token budget for a single answer: when cumulative input reaches it, a dialog
    // asks whether to extend. 0 means unlimited. Default matches
    // OpenAiCompatProvider::Config; the larger the context, the fewer rounds the same
    // budget covers.
    int maxPromptTokens = 400000;
    // Pricing (CNY per million tokens). 0 means not configured; the UI then shows tokens
    // without estimating cost. Server prices change at any time, so users fill these in
    // against the current tariff.
    double priceInPerMTok = 0.0;
    double priceOutPerMTok = 0.0;
    // Override the capability fields above per model id. When candidate models under one
    // profile differ in window/unit price, the matching value is still available after
    // switching; models without an entry fall back to the defaults above.
    QHash<QString, AiModelCaps> modelCaps;
    // TOFU certificate pinning: record the leaf certificate public-key fingerprint on the
    // first successful connection, then reject any mismatch. A host change (user edited the
    // endpoint) is treated as unpinned and learned again.
    // tlsPins is the fingerprint set for the same host (current + a few spare), so a server
    // certificate rotation or rotation across several CDN nodes passes as long as any entry
    // matches. The latest certificate's issuer/subject/validity is also recorded to grade
    // the risk of "normal renewal" vs "certificate replaced" when the fingerprint changes;
    // for records saved by older versions these fields are empty and tlsPinSha256 is
    // migrated into tlsPins on load.
    QString tlsPinHost;
    QStringList tlsPins;     // lowercase hex, 64 chars each; the first is the current fingerprint
    QString tlsPinIssuer;    // issuer organization name
    QString tlsPinSubject;   // certificate subject (organization + host name)
    QString tlsPinValidity;  // display validity, e.g. "2026-08-04 至 2027-02-19"

    bool isValid() const
    {
        return !baseUrl.trimmed().isEmpty() && !model.trimmed().isEmpty();
    }

    QString displayName() const
    {
        if (!name.trimmed().isEmpty())
            return name;
        return model;
    }

    AiModelCaps capsFor(const QString &id) const { return modelCaps.value(id.trimmed()); }
    int contextTokensFor(const QString &id) const
    {
        const int tokens = capsFor(id).contextTokens;
        return tokens > 0 ? tokens : contextTokens;
    }
    double priceInPerMTokFor(const QString &id) const
    {
        const double price = capsFor(id).priceInPerMTok;
        return price >= 0 ? price : priceInPerMTok;
    }
    double priceOutPerMTokFor(const QString &id) const
    {
        const double price = capsFor(id).priceOutPerMTok;
        return price >= 0 ? price : priceOutPerMTok;
    }
    QString tokenizerFor(const QString &id) const
    {
        const QString spec = capsFor(id).tokenizer;
        return spec.trimmed().isEmpty() ? tokenizer : spec;
    }
};

// Persistence of the model list: one JSON array in QSettings, plus the selected index.
// On first run, an old single-model config (ai/openai/*) is auto-migrated into one record.
class AiModelStore
{
public:
    void load();
    // Returns false when the QSettings write fails. During migration the old keys are
    // removed only after a successful write.
    bool save() const;

    const QVector<AiModelProfile> &profiles() const { return m_profiles; }
    void setProfiles(const QVector<AiModelProfile> &profiles, int currentIndex);

    int currentIndex() const { return m_current; }
    void setCurrentIndex(int index);
    AiModelProfile current() const;

private:
    QVector<AiModelProfile> m_profiles;
    int m_current = 0;
};

#endif // AIMODELSTORE_H
