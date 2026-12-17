// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiSettingsController.h"

#include "AiSettingsDialog.h"
#include "SafeFileWriter.h"

#include <QCoreApplication>
#include <QSettings>

ExternalCommandProvider::Config AiSettingsController::loadExternalConfig() const
{
    QSettings settings;
    ExternalCommandProvider::Config config;
    config.command = settings.value(QStringLiteral("ai/external/command")).toString();
    config.workingDir = settings.value(QStringLiteral("ai/external/workingDir")).toString();
    config.env = settings.value(QStringLiteral("ai/external/env")).toStringList();
    config.encoding =
        settings.value(QStringLiteral("ai/external/encoding"), QStringLiteral("utf-8")).toString();
    config.idleTimeoutSec =
        settings.value(QStringLiteral("ai/external/idleTimeout"), 600).toInt();
    config.timeoutSec = settings.value(QStringLiteral("ai/external/timeout"), 1800).toInt();
    config.requestMode =
        settings.value(QStringLiteral("ai/external/requestMode"), QStringLiteral("jsonl")).toString();
    // Only used with the traecli event stream; empty means keep the CLI default model
    config.model = settings.value(QStringLiteral("ai/external/model")).toString();
    // Older releases shipped a placeholder "trae-cn" preset (no chat endpoint); silently upgrade it to traecli
    const QString legacyPreset = QStringLiteral("trae-cn");
    // Even older traecli presets lacked --json and emitted plain text, so streaming was impossible
    const QString legacyTraeCommand = QStringLiteral("traecli exec --color never -");
    if (config.command.isEmpty() || config.command == legacyPreset
        || config.command == legacyTraeCommand) {
        config.command = AiSettingsDialog::traePresetCommand();
        config.requestMode = AiSettingsDialog::traePresetRequestMode();
    } else if (config.command == AiSettingsDialog::traePresetCommand()) {
        // When the command is the preset, the output format is fixed to the event stream so stale
        // config cannot select an unparsable mode
        config.requestMode = AiSettingsDialog::traePresetRequestMode();
    }
    // The old default timeouts (120 / 600 s) are now only a fallback cap and kill long tasks too easily;
    // the idle timeout already detects a stall, so raise them to the new default
    if (config.timeoutSec == 120 || config.timeoutSec == 600)
        config.timeoutSec = 1800;
    // The old idle-timeout defaults of 120/300 s are too short for agent tasks: first token/prefill
    // for million-token contexts can exceed 5 minutes; raise both to 600 s and keep requiring
    // continuous silence to call it stuck
    if (config.idleTimeoutSec == 120 || config.idleTimeoutSec == 300)
        config.idleTimeoutSec = 600;
    const QString sandboxMode = settings.value(QStringLiteral("ai/external/sandboxMode")).toString();
    if (!sandboxMode.isEmpty()) {
        config.sandboxMode = ExternalCommandProvider::Config::sandboxModeFromName(sandboxMode);
    } else {
        // Old releases had only a "disable sandbox" boolean: on = full access, off = workspace write
        config.sandboxMode =
            settings.value(QStringLiteral("ai/external/disableSandbox"), false).toBool()
                ? ExternalCommandProvider::Config::SandboxMode::DangerFullAccess
                : ExternalCommandProvider::Config::SandboxMode::WorkspaceWrite;
    }
    return config;
}

void AiSettingsController::saveExternalConfig(const ExternalCommandProvider::Config &config) const
{
    QSettings settings;
    settings.setValue(QStringLiteral("ai/external/command"), config.command);
    settings.setValue(QStringLiteral("ai/external/workingDir"), config.workingDir);
    settings.setValue(QStringLiteral("ai/external/env"), config.env);
    settings.setValue(QStringLiteral("ai/external/encoding"), config.encoding);
    settings.setValue(QStringLiteral("ai/external/timeout"), config.timeoutSec);
    settings.setValue(QStringLiteral("ai/external/idleTimeout"), config.idleTimeoutSec);
    settings.setValue(QStringLiteral("ai/external/requestMode"), config.requestMode);
    settings.setValue(QStringLiteral("ai/external/model"), config.model);
    settings.setValue(QStringLiteral("ai/external/sandboxMode"),
                      ExternalCommandProvider::Config::sandboxModeName(config.sandboxMode));
}

OpenAiCompatProvider::Config AiSettingsController::loadHttpConfig() const
{
    QSettings settings;
    OpenAiCompatProvider::Config config;
    config.baseUrl = settings.value(QStringLiteral("ai/openai/baseUrl"), config.baseUrl).toString();
    // apiKey is read only from the selected AiModelProfile (overridden by applyAiModel);
    // the legacy ai/openai/apiKey is no longer read back, so a stale copy cannot be used by mistake.
    config.model = settings.value(QStringLiteral("ai/openai/model"), config.model).toString();
    config.systemPrompt = settings.value(QStringLiteral("ai/openai/systemPrompt")).toString();
    config.timeoutSec = settings.value(QStringLiteral("ai/openai/timeout"), 120).toInt();
    config.maxRetries = settings.value(QStringLiteral("ai/openai/maxRetries"), 2).toInt();
    config.stream = settings.value(QStringLiteral("ai/openai/stream"), true).toBool();
    config.allowEdits = settings.value(QStringLiteral("ai/openai/allowEdits"), false).toBool();
    config.patchVerify = settings.value(QStringLiteral("ai/openai/patchVerify"), true).toBool();
    config.enableTools = settings.value(QStringLiteral("ai/openai/enableTools"), false).toBool();
    config.allowCommands = settings.value(QStringLiteral("ai/openai/allowCommands"), false).toBool();
    if (config.model.isEmpty())
        config.model = QStringLiteral("gpt-4o-mini");
    return config;
}

void AiSettingsController::saveHttpConfig(const OpenAiCompatProvider::Config &config) const
{
    QSettings settings;
    settings.setValue(QStringLiteral("ai/openai/baseUrl"), config.baseUrl);
    // The legacy ai/openai/apiKey is no longer written: keys live only in the ai/models JSON,
    // so there are not two write paths leaving duplicate plaintext (P0-3).
    settings.setValue(QStringLiteral("ai/openai/model"), config.model);
    settings.setValue(QStringLiteral("ai/openai/systemPrompt"), config.systemPrompt);
    settings.setValue(QStringLiteral("ai/openai/timeout"), config.timeoutSec);
    settings.setValue(QStringLiteral("ai/openai/maxRetries"), config.maxRetries);
    settings.setValue(QStringLiteral("ai/openai/stream"), config.stream);
    settings.setValue(QStringLiteral("ai/openai/allowEdits"), config.allowEdits);
    settings.setValue(QStringLiteral("ai/openai/patchVerify"), config.patchVerify);
    settings.setValue(QStringLiteral("ai/openai/enableTools"), config.enableTools);
    settings.setValue(QStringLiteral("ai/openai/allowCommands"), config.allowCommands);
    settings.sync();

    // Global options still go through this path, so tighten to 0600 afterwards
    // (QSettings recreates the file on every write).
    chmodConfigFile(defaultSettingsFilePath(
                        QCoreApplication::organizationName(), QCoreApplication::applicationName()),
                    0600);
}
