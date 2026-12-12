// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "ProjectCommands.h"

#include "LegacyPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

// The template is sent with the prompt on every turn, so there is no fixed prefix; the 32 KB cap
// keeps one accidentally large file from inflating the cost of a single turn.
constexpr qint64 kMaxCommandBytes = 32 * 1024;
constexpr int kMaxNameChars = 64;

bool validName(const QString &name)
{
    // Non-ASCII names (e.g. Chinese) are allowed, but path separators, whitespace and control
    // characters are not: the first keeps reads inside the commands directory, the second keeps /<name>
    // splittable on whitespace.
    if (name.isEmpty() || name.size() > kMaxNameChars || name == QLatin1String(".")
        || name == QLatin1String(".."))
        return false;
    for (const QChar ch : name) {
        if (ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch.isSpace()
            || ch.category() == QChar::Other_Control)
            return false;
    }
    return true;
}

} // namespace

QString ProjectCommands::dir(const QString &projectRoot)
{
    if (projectRoot.trimmed().isEmpty())
        return QString();
    return LegacyPaths::projectDataPath(projectRoot, QStringLiteral("commands"));
}

QStringList ProjectCommands::names(const QString &projectRoot)
{
    const QString path = dir(projectRoot);
    if (path.isEmpty())
        return QStringList();
    QDir directory(path);
    if (!directory.exists())
        return QStringList();
    QStringList out;
    const QFileInfoList entries =
        directory.entryInfoList({QStringLiteral("*.md")}, QDir::Files, QDir::Name);
    for (const QFileInfo &entry : entries) {
        const QString name = entry.completeBaseName();
        if (validName(name))
            out.append(name);
    }
    out.removeDuplicates();
    return out;
}

QString ProjectCommands::load(const QString &projectRoot, const QString &name, QString *error)
{
    if (error)
        error->clear();
    if (!validName(name)) {
        if (error)
            *error = QStringLiteral("invalid command name");
        return QString();
    }
    const QString directory = dir(projectRoot);
    if (directory.isEmpty()) {
        if (error)
            *error = QStringLiteral("no project root");
        return QString();
    }
    const QString path = QDir(directory).filePath(name + QStringLiteral(".md"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("cannot open %1").arg(path);
        return QString();
    }
    QByteArray data = file.read(kMaxCommandBytes + 1);
    const bool truncated = data.size() > kMaxCommandBytes;
    if (truncated)
        data.truncate(kMaxCommandBytes);
    QString text = QString::fromUtf8(data);
    if (text.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("empty command: %1").arg(path);
        return QString();
    }
    if (truncated)
        text += QStringLiteral("\n\n[command truncated at 32 KB]");
    return text;
}

QString ProjectCommands::expand(const QString &projectRoot, const QString &prompt,
                                QString *usedName)
{
    if (usedName)
        usedName->clear();
    const QString trimmed = prompt.trimmed();
    if (!trimmed.startsWith(QLatin1Char('/')))
        return prompt;

    int end = 1;
    while (end < trimmed.size() && !trimmed.at(end).isSpace())
        ++end;
    const QString name = trimmed.mid(1, end - 1);
    if (!validName(name))
        return prompt;
    // Confirm the name is a registered command first, so ordinary text like /usr/bin/foo is not read as a command.
    if (!names(projectRoot).contains(name))
        return prompt;

    const QString tmpl = load(projectRoot, name);
    if (tmpl.isEmpty())
        return prompt;

    const QString args = trimmed.mid(end).trimmed();
    QString expanded = tmpl;
    if (expanded.contains(QStringLiteral("{{args}}"))) {
        expanded.replace(QStringLiteral("{{args}}"), args);
    } else if (!args.isEmpty()) {
        expanded = expanded.trimmed() + QStringLiteral("\n\n") + args;
    }
    expanded = expanded.trimmed();
    if (usedName)
        *usedName = name;
    return expanded;
}
