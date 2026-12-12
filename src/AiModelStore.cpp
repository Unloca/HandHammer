// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiModelStore.h"
#include "SafeFileWriter.h"
#include "TlsPolicy.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>
#include <QUuid>

namespace {

const QString kModelsKey = QStringLiteral("ai/models");
const QString kCurrentKey = QStringLiteral("ai/currentModel");

QString newProfileId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// Legacy configs may lack an id: fill it in. Duplicated configs may carry duplicate ids: regenerate
// them so sessions can still locate a profile uniquely.
// Returns whether new ids were generated (they must be persisted right away, or next launch they change).
bool ensureProfileIds(QVector<AiModelProfile> &profiles)
{
    bool assigned = false;
    QSet<QString> seen;
    for (AiModelProfile &profile : profiles) {
        if (profile.id.isEmpty() || seen.contains(profile.id)) {
            profile.id = newProfileId();
            assigned = true;
        }
        seen.insert(profile.id);
    }
    return assigned;
}

} // namespace

void AiModelStore::load()
{
    QSettings settings;

    const QString raw = settings.value(kModelsKey).toString();
    if (!raw.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
        if (doc.isArray()) {
            for (const QJsonValue &value : doc.array()) {
                const QJsonObject object = value.toObject();
                AiModelProfile profile;
                profile.id = object.value(QStringLiteral("id")).toString();
                profile.name = object.value(QStringLiteral("name")).toString();
                profile.baseUrl = object.value(QStringLiteral("baseUrl")).toString();
                profile.apiKey = object.value(QStringLiteral("apiKey")).toString();
                profile.model = object.value(QStringLiteral("model")).toString();
                profile.contextTokens =
                    object.value(QStringLiteral("contextTokens")).toInt(profile.contextTokens);
                profile.tokenizer = object.value(QStringLiteral("tokenizer")).toString();
                profile.maxToolRounds =
                    object.value(QStringLiteral("maxToolRounds")).toInt(profile.maxToolRounds);
                profile.maxPromptTokens =
                    object.value(QStringLiteral("maxPromptTokens")).toInt(profile.maxPromptTokens);
                profile.priceInPerMTok =
                    object.value(QStringLiteral("priceInPerMTok")).toDouble(0.0);
                profile.priceOutPerMTok =
                    object.value(QStringLiteral("priceOutPerMTok")).toDouble(0.0);
                const QJsonObject capsObject =
                    object.value(QStringLiteral("modelCaps")).toObject();
                for (auto it = capsObject.constBegin(); it != capsObject.constEnd(); ++it) {
                    const QString id = it.key().trimmed();
                    if (id.isEmpty() || !it.value().isObject())
                        continue;
                    const QJsonObject capObject = it.value().toObject();
                    AiModelCaps caps;
                    caps.contextTokens =
                        capObject.value(QStringLiteral("contextTokens")).toInt(0);
                    caps.priceInPerMTok =
                        capObject.value(QStringLiteral("priceInPerMTok")).toDouble(-1.0);
                    caps.priceOutPerMTok =
                        capObject.value(QStringLiteral("priceOutPerMTok")).toDouble(-1.0);
                    caps.tokenizer = capObject.value(QStringLiteral("tokenizer")).toString();
                    if (caps.contextTokens <= 0 && caps.priceInPerMTok < 0
                        && caps.priceOutPerMTok < 0 && caps.tokenizer.trimmed().isEmpty())
                        continue;
                    profile.modelCaps.insert(id, caps);
                }
                profile.tlsPinHost = object.value(QStringLiteral("tlsPinHost")).toString();
                for (const QJsonValue &pinValue : object.value(QStringLiteral("tlsPins")).toArray()) {
                    const QString pin = TlsPolicy::normalizePin(pinValue.toString());
                    if (!pin.isEmpty() && !profile.tlsPins.contains(pin))
                        profile.tlsPins.append(pin);
                }
                // Old releases stored a single tlsPinSha256: migrate it to the sole pin in the set
                if (profile.tlsPins.isEmpty()) {
                    const QString legacyPin = TlsPolicy::normalizePin(
                        object.value(QStringLiteral("tlsPinSha256")).toString());
                    if (!legacyPin.isEmpty())
                        profile.tlsPins.append(legacyPin);
                }
                profile.tlsPinIssuer = object.value(QStringLiteral("tlsPinIssuer")).toString();
                profile.tlsPinSubject = object.value(QStringLiteral("tlsPinSubject")).toString();
                profile.tlsPinValidity = object.value(QStringLiteral("tlsPinValidity")).toString();
                for (const QJsonValue &modelValue : object.value(QStringLiteral("models")).toArray()) {
                    const QString id = modelValue.toString();
                    if (!id.isEmpty())
                        profile.models.append(id);
                }
                if (profile.isValid())
                    m_profiles.append(profile);
            }
        }
    }

    const QString legacyApiKey = settings.value(QStringLiteral("ai/openai/apiKey")).toString();
    bool migratedLegacy = false;

    // Old releases had only one ai/openai/* config block; on upgrade it becomes the first list entry
    if (m_profiles.isEmpty()) {
        const QString legacyBase = settings.value(QStringLiteral("ai/openai/baseUrl")).toString();
        const QString legacyModel = settings.value(QStringLiteral("ai/openai/model")).toString();
        if (!legacyBase.isEmpty() && !legacyModel.isEmpty()) {
            AiModelProfile profile;
            profile.name = legacyModel;
            profile.baseUrl = legacyBase;
            profile.apiKey = legacyApiKey;
            profile.model = legacyModel;
            m_profiles.append(profile);
            migratedLegacy = true;
        }
    }

    // Give brand-new users an empty, directly editable starting point
    if (m_profiles.isEmpty()) {
        AiModelProfile profile;
        profile.name = QStringLiteral("OpenAI");
        profile.baseUrl = QStringLiteral("https://api.openai.com/v1");
        profile.model = QStringLiteral("gpt-4o-mini");
        m_profiles.append(profile);
    }

    m_current = settings.value(kCurrentKey, 0).toInt();
    if (m_current < 0 || m_current >= m_profiles.size())
        m_current = 0;

    // Legacy configs have no id, so fill them in here for all entries (migrated and default ones)
    const bool idsAssigned = ensureProfileIds(m_profiles);

    // ai/models exists but no entry has an apiKey while the legacy key is still there: adopt the legacy
    // key into the first entry first, so deleting the old key below does not orphan the secret.
    if (!migratedLegacy && !legacyApiKey.isEmpty()) {
        bool anyKey = false;
        for (const AiModelProfile &profile : m_profiles) {
            if (!profile.apiKey.isEmpty()) {
                anyKey = true;
                break;
            }
        }
        if (!anyKey) {
            m_profiles[0].apiKey = legacyApiKey;
            migratedLegacy = true;
        }
    }

    // Migration must hit disk before the legacy key is deleted. Otherwise an existing user who upgrades
    // and quits without touching models loses the in-memory apiKey with the process, while the old copy
    // in QSettings is already gone.
    // Newly generated ids must also be persisted immediately, or the next launch uses a different set
    // and sessions can no longer locate their profile.
    if ((migratedLegacy || idsAssigned) && !save())
        return; // Persisting failed: keep the legacy key so the next launch can still migrate

    // After migration ai/openai/apiKey is a duplicate copy (or already in the models JSON): remove it.
    // Sync first so the save() above is visible, then delete the old key through the same instance, otherwise two
    // QSettings instances each caching the file would overwrite one another.
    if (!legacyApiKey.isEmpty()) {
        settings.sync();
        settings.remove(QStringLiteral("ai/openai/apiKey"));
        settings.sync();
        // The QSettings rewrite triggered by remove may reset the file mode to umask; tighten once more
        chmodConfigFile(defaultSettingsFilePath(
                            QCoreApplication::organizationName(),
                            QCoreApplication::applicationName()),
                        0600);
    }
}

bool AiModelStore::save() const
{
    QJsonArray array;
    for (const AiModelProfile &profile : m_profiles) {
        QJsonObject object;
        if (!profile.id.isEmpty())
            object.insert(QStringLiteral("id"), profile.id);
        object.insert(QStringLiteral("name"), profile.name);
        object.insert(QStringLiteral("baseUrl"), profile.baseUrl);
        object.insert(QStringLiteral("apiKey"), profile.apiKey);
        object.insert(QStringLiteral("model"), profile.model);
        object.insert(QStringLiteral("contextTokens"), profile.contextTokens);
        if (!profile.tokenizer.trimmed().isEmpty())
            object.insert(QStringLiteral("tokenizer"), profile.tokenizer.trimmed());
        object.insert(QStringLiteral("maxToolRounds"), profile.maxToolRounds);
        object.insert(QStringLiteral("maxPromptTokens"), profile.maxPromptTokens);
        if (profile.priceInPerMTok > 0)
            object.insert(QStringLiteral("priceInPerMTok"), profile.priceInPerMTok);
        if (profile.priceOutPerMTok > 0)
            object.insert(QStringLiteral("priceOutPerMTok"), profile.priceOutPerMTok);
        if (!profile.modelCaps.isEmpty()) {
            QJsonObject capsObject;
            for (auto it = profile.modelCaps.constBegin(); it != profile.modelCaps.constEnd();
                 ++it) {
                const QString id = it.key().trimmed();
                if (id.isEmpty())
                    continue;
                const AiModelCaps &caps = it.value();
                QJsonObject capObject;
                if (caps.contextTokens > 0)
                    capObject.insert(QStringLiteral("contextTokens"), caps.contextTokens);
                if (caps.priceInPerMTok >= 0)
                    capObject.insert(QStringLiteral("priceInPerMTok"), caps.priceInPerMTok);
                if (caps.priceOutPerMTok >= 0)
                    capObject.insert(QStringLiteral("priceOutPerMTok"), caps.priceOutPerMTok);
                if (!caps.tokenizer.trimmed().isEmpty())
                    capObject.insert(QStringLiteral("tokenizer"), caps.tokenizer.trimmed());
                if (!capObject.isEmpty())
                    capsObject.insert(id, capObject);
            }
            if (!capsObject.isEmpty())
                object.insert(QStringLiteral("modelCaps"), capsObject);
        }
        if (!profile.tlsPins.isEmpty()) {
            object.insert(QStringLiteral("tlsPinHost"), profile.tlsPinHost);
            QJsonArray pins;
            for (const QString &pin : profile.tlsPins)
                pins.append(pin);
            object.insert(QStringLiteral("tlsPins"), pins);
            if (!profile.tlsPinIssuer.isEmpty())
                object.insert(QStringLiteral("tlsPinIssuer"), profile.tlsPinIssuer);
            if (!profile.tlsPinSubject.isEmpty())
                object.insert(QStringLiteral("tlsPinSubject"), profile.tlsPinSubject);
            if (!profile.tlsPinValidity.isEmpty())
                object.insert(QStringLiteral("tlsPinValidity"), profile.tlsPinValidity);
        }
        if (!profile.models.isEmpty()) {
            QJsonArray models;
            for (const QString &model : profile.models)
                models.append(model);
            object.insert(QStringLiteral("models"), models);
        }
        array.append(object);
    }

    QSettings settings;
    settings.setValue(kModelsKey,
                      QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
    settings.setValue(kCurrentKey, m_current);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;

    // Credential fields still live in the models JSON, so tighten config file permissions right after writing
    // (QSettings does not use QSaveFile).
    chmodConfigFile(defaultSettingsFilePath(
                        QCoreApplication::organizationName(), QCoreApplication::applicationName()),
                    0600);
    return true;
}

void AiModelStore::setProfiles(const QVector<AiModelProfile> &profiles, int currentIndex)
{
    m_profiles = profiles;
    if (m_profiles.isEmpty()) {
        AiModelProfile profile;
        profile.name = QStringLiteral("OpenAI");
        profile.baseUrl = QStringLiteral("https://api.openai.com/v1");
        profile.model = QStringLiteral("gpt-4o-mini");
        m_profiles.append(profile);
    }
    ensureProfileIds(m_profiles);
    m_current = currentIndex;
    if (m_current < 0 || m_current >= m_profiles.size())
        m_current = 0;
}

void AiModelStore::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_profiles.size())
        return;
    m_current = index;
}

AiModelProfile AiModelStore::current() const
{
    if (m_current < 0 || m_current >= m_profiles.size())
        return {};
    return m_profiles.at(m_current);
}
