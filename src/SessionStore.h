// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef SESSIONSTORE_H
#define SESSIONSTORE_H

#include <QString>
#include <QVector>

// Persistence of per-directory sessions and recent directories: touches only
// QSettings, with no dependency on windows or tabs.
class SessionStore
{
public:
    // Recently opened directories: first and most recent open time
    struct RecentDirEntry
    {
        QString path;
        QString firstOpened;
        QString lastOpened;
    };

    // Sessions are stored per directory, keyed by the MD5 of the absolute path so that
    // separators in the path cannot affect QSettings nesting
    static QString sessionKey(const QString &dir);

    QVector<RecentDirEntry> loadRecentDirs() const;
    void saveRecentDirs(const QVector<RecentDirEntry> &entries) const;
    // Record/update a recently opened directory; keeps at most 30, most recent first
    void remember(const QString &dir) const;
};

#endif // SESSIONSTORE_H
