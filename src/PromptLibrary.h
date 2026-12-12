// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef PROMPTLIBRARY_H
#define PROMPTLIBRARY_H

#include <QString>

// Prompt externalization: fixed model-facing text (tool conventions, edit protocol, etc.) is read
// from disk first, so wording can be adjusted or A/B tested without rebuilding; when the file is
// missing, the built-in text is used.
//
// Lookup order (all <key>.md):
//   1. $HANDHAMMER_PROMPTS_DIR
//   2. <app dir>/prompts
//   3. <app dir>/../prompts (hit when running from build/ in a source tree)
//   4. <app dir>/../share/handhammer/prompts (installed layout)
class PromptLibrary
{
public:
    static QString load(const QString &key, const QString &fallback);
    // Directory the prompts actually came from; empty string when all are built-in
    static QString resolvedDir();
    // Force a reload after tests or when switching between configurations
    static void reload();
};

#endif // PROMPTLIBRARY_H
