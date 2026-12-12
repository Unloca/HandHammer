// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef LEGACYPATHS_H
#define LEGACYPATHS_H

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>

// Locations of the generated project/application data (index side files, sessions, allow list, ...).
namespace LegacyPaths {

// Project-level data directory: <root>/.handhammer (created by the callers that write into it).
inline QString projectDataDir(const QString &projectRoot)
{
    return QDir(projectRoot).absoluteFilePath(QStringLiteral(".handhammer"));
}

// Path of `subPath` inside the project data directory (empty = the directory itself).
inline QString projectDataPath(const QString &projectRoot, const QString &subPath = QString())
{
    const QString base = projectDataDir(projectRoot);
    return subPath.isEmpty() ? base : base + QLatin1Char('/') + subPath;
}

// Application data directory (AI history, command allow-list).
inline QString appDataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

} // namespace LegacyPaths

#endif // LEGACYPATHS_H
