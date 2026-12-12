// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "PromptLibrary.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringList>

namespace {

QHash<QString, QString> g_cache;

QStringList candidateDirs()
{
    QStringList dirs;
    const QString env = qEnvironmentVariable("HANDHAMMER_PROMPTS_DIR");
    if (!env.trimmed().isEmpty())
        dirs << QDir(env).absolutePath();
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        dirs << QDir(appDir).filePath(QStringLiteral("prompts"));
        dirs << QDir(appDir).filePath(QStringLiteral("../prompts"));
        dirs << QDir(appDir).filePath(QStringLiteral("../share/handhammer/prompts"));
    }
    return dirs;
}

QString findPromptFile(const QString &key)
{
    for (const QString &dir : candidateDirs()) {
        const QString path = QDir(dir).filePath(key + QStringLiteral(".md"));
        if (QFileInfo::exists(path))
            return path;
    }
    return QString();
}

} // namespace

QString PromptLibrary::load(const QString &key, const QString &fallback)
{
    const QString cacheKey = key;
    const auto hit = g_cache.constFind(cacheKey);
    if (hit != g_cache.constEnd())
        return hit.value();

    QString text;
    const QString path = findPromptFile(key);
    if (!path.isEmpty()) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text))
            text = QString::fromUtf8(file.readAll()).trimmed();
    }
    if (text.isEmpty())
        text = fallback;
    g_cache.insert(cacheKey, text);
    return text;
}

QString PromptLibrary::resolvedDir()
{
    const QString path = findPromptFile(QStringLiteral("tool_instruction"));
    return path.isEmpty() ? QString() : QFileInfo(path).absolutePath();
}

void PromptLibrary::reload()
{
    g_cache.clear();
}
