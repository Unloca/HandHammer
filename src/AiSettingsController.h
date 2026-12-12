// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AISETTINGSCONTROLLER_H
#define AISETTINGSCONTROLLER_H

#include "ExternalCommandProvider.h"
#include "OpenAiCompatProvider.h"

// AI settings I/O: touches only QSettings and config file permissions, no widgets or window state.
class AiSettingsController
{
public:
    ExternalCommandProvider::Config loadExternalConfig() const;
    void saveExternalConfig(const ExternalCommandProvider::Config &config) const;
    OpenAiCompatProvider::Config loadHttpConfig() const;
    void saveHttpConfig(const OpenAiCompatProvider::Config &config) const;
};

#endif // AISETTINGSCONTROLLER_H
