// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "SafeFileWriter.h"

#include <QFile>
#include <QFileDevice>
#include <QSaveFile>
#include <QSettings>

#include <sys/stat.h>

namespace {

QString fileError(const QFileDevice &file, const QString &path)
{
    return QObject::tr("Cannot write file: %1 (%2)").arg(path).arg(file.errorString());
}

} // namespace

bool safeWriteFile(const QString &path, const QByteArray &bytes, QString *error, int fallbackMode)
{
    // QSaveFile replaces the inode through a temp-file rename, and how the old permissions are
    // inherited differs between Qt versions. Record the target's original mode explicitly: restore
    // it when the target already exists (editing a 0755 script must not lose the executable bit, and
    // a private 0600 file must not be widened); apply fallbackMode only to new files (0644 by
    // default, pass 0600 explicitly for credential paths).
    struct stat originalStat;
    const bool existed = (::stat(QFile::encodeName(path).constData(), &originalStat) == 0);
    const mode_t originalMode = existed ? (originalStat.st_mode & 07777) : 0;

    QSaveFile out(path);
    out.setDirectWriteFallback(false); // never fall back to truncating the file in place
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = fileError(out, path);
        return false;
    }
    if (out.write(bytes) != bytes.size()) {
        out.cancelWriting();
        if (error)
            *error = QObject::tr("Failed to write file: %1").arg(path);
        return false;
    }
    if (!out.commit()) {
        if (error)
            *error = fileError(out, path);
        return false;
    }

    if (existed) {
        ::chmod(QFile::encodeName(path).constData(), originalMode);
    } else if (fallbackMode != -1) {
        ::chmod(QFile::encodeName(path).constData(), static_cast<mode_t>(fallbackMode));
    }
    return true;
}

bool chmodConfigFile(const QString &path, int mode, QString *error)
{
    if (path.isEmpty())
        return true;
    if (::chmod(QFile::encodeName(path).constData(), static_cast<mode_t>(mode)) != 0) {
        if (error)
            *error = QObject::tr("Cannot set the permissions of the configuration file: %1").arg(path);
        return false;
    }
    return true;
}

QString defaultSettingsFilePath(const QString &organization, const QString &application)
{
    QSettings settings(organization, application);
    return settings.fileName();
}