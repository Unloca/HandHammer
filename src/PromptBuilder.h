// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef PROMPTBUILDER_H
#define PROMPTBUILDER_H

#include <QByteArray>
#include <QJsonArray>
#include <QString>

struct AiRequest;

// Assembles one AiRequest into the messages and body of a /chat/completions call.
// Pure data assembly: holds no network, tool or session state; the caller passes the
// current state in via Options each turn, so volatile content (e.g. the evidence summary)
// is never cached across answers.
class PromptBuilder
{
public:
    struct Options
    {
        QString model;
        QString systemPrompt;
        bool stream = true;
        bool enableTools = false;
        bool allowCommands = false;
        bool includeEditInstructions = false; // Mirrors provider canEdit()
        bool hasIndex = false;
        QString evidenceLedger; // Appended only when enableTools is set
        // Repo map: top symbols in the code index plus approximate reference counts,
        // helping the model locate files before reading them.
        QString repoMap;        // Appended only when enableTools and hasIndex are set
        bool hasGit = false;    // Adds the git_status / git_diff conventions when the project is a git repo
        // Project conventions from the repo root (AGENTS.md). Stable within a session,
        // so putting it in the system prompt keeps the prefix cache; a file change costs one cache miss.
        QString projectRules;
    };

    PromptBuilder();
    explicit PromptBuilder(const Options &options);

    QJsonArray buildMessages(const AiRequest &request) const;
    QByteArray buildRequestBody(const AiRequest &request) const;

    // Whole-file rewrite protocol description (for the model).
    static QString editInstruction();
    // Tool usage conventions; hasIndex / allowCommands decide which sections are appended.
    static QString toolInstruction(bool hasIndex, bool allowCommands);
    // Usage conventions for the structured git tools.
    static QString gitInstruction();
    // Read the project conventions from the repo root: AGENTS.md only, 8 KB limit.
    // Text reading only, the content is never executed; returns an empty string when missing or empty.
    static QString loadProjectRules(const QString &projectRoot);
    // Stable prefix: base system + tool conventions + edit protocol + repo map (the first 4 do not vary per request).
    // Volatile content such as the evidence summary, project root, current file, selection and machine info
    // always follows it, which helps server-side prefix caching; callers can use it to measure the byte size
    // and hash of the stable prefix.
    QString stablePrefix() const;

private:
    // The system prompt holds only the stable prefix; volatile facts (project root/selection/machine/
    // evidence summary) all go into the last user message, keeping system bytes identical for the whole session.
    QString buildSystemPrompt(const AiRequest &request) const;
    QString buildContextPreamble(const AiRequest &request) const;

    Options m_options;
};

#endif // PROMPTBUILDER_H
