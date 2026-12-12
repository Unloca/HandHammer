// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "SessionStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QSettings>

#include <algorithm>

QString SessionStore::sessionKey(const QString &dir)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(QDir(dir).absolutePath().toUtf8(), QCryptographicHash::Md5)
            .toHex());
}

QVector<SessionStore::RecentDirEntry> SessionStore::loadRecentDirs() const
{
    QVector<RecentDirEntry> entries;
    QSettings settings;
    const int count = settings.beginReadArray(QStringLiteral("recentDirs"));
    entries.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        RecentDirEntry entry;
        entry.path = settings.value(QStringLiteral("path")).toString();
        entry.firstOpened = settings.value(QStringLiteral("first")).toString();
        entry.lastOpened = settings.value(QStringLiteral("last")).toString();
        if (!entry.path.isEmpty())
            entries.append(entry);
    }
    settings.endArray();
    return entries;
}

void SessionStore::saveRecentDirs(const QVector<RecentDirEntry> &entries) const
{
    QSettings settings;
    settings.beginWriteArray(QStringLiteral("recentDirs"), entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("path"), entries.at(i).path);
        settings.setValue(QStringLiteral("first"), entries.at(i).firstOpened);
        settings.setValue(QStringLiteral("last"), entries.at(i).lastOpened);
    }
    settings.endArray();
}

void SessionStore::remember(const QString &dir) const
{
    if (dir.isEmpty())
        return;

    const QString normalized = QDir(dir).absolutePath();
    const QString now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));

    QVector<RecentDirEntry> entries = loadRecentDirs();
    bool found = false;
    for (RecentDirEntry &entry : entries) {
        if (entry.path == normalized) {
            entry.lastOpened = now; // first-opened time keeps its original value
            found = true;
            break;
        }
    }
    if (!found)
        entries.prepend({normalized, now, now});

    // Most recently opened first; keep at most 30 entries so the list cannot grow forever
    std::sort(entries.begin(), entries.end(),
              [](const RecentDirEntry &a, const RecentDirEntry &b) {
                  return a.lastOpened > b.lastOpened;
              });
    if (entries.size() > 30)
        entries.resize(30);

    saveRecentDirs(entries);
}
