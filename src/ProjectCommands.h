// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef PROJECTCOMMANDS_H
#define PROJECTCOMMANDS_H

#include <QString>
#include <QStringList>

// Project-level custom commands: <project root>/.handhammer/commands/<name>.md.
// Only plain text template expansion: no command is executed and no permission changes, so the
// model still receives an ordinary prompt.
// Usage: send a message starting with /<name>; the rest becomes the arguments.
class ProjectCommands
{
public:
    // Command directory; empty when the project root is empty
    static QString dir(const QString &projectRoot);
    // Available command names (file name without .md, sorted); empty when the directory is missing
    static QStringList names(const QString &projectRoot);
    // Load the template body; empty when missing or blank, with *error giving the reason
    static QString load(const QString &projectRoot, const QString &name, QString *error = nullptr);
    // Expand the template when prompt starts with /<name> and that command exists; usedName returns
    // the matched name.
    // {{args}} in the template is replaced with the remaining arguments; without a placeholder the
    // arguments are appended.
    // Returns prompt unchanged when nothing matches (not a command, invalid name, missing command).
    static QString expand(const QString &projectRoot, const QString &prompt,
                          QString *usedName = nullptr);
};

#endif // PROJECTCOMMANDS_H
