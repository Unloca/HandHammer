// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef SAFE_FILE_WRITER_H
#define SAFE_FILE_WRITER_H

#include <QByteArray>
#include <QString>

// Atomic write: QSaveFile writes a temp file then renames it, so a crash leaves the
// target untouched. When the target exists, restore its permissions explicitly (Qt
// versions behave differently once QSaveFile swaps the inode, so inheritance cannot be
// relied on); when it does not, use fallbackMode (0644 by default, 0600 for private
// files such as credentials).
bool safeWriteFile(const QString &path, const QByteArray &bytes, QString *error = nullptr,
                   int fallbackMode = 0644);

// Tighten permissions after a config write: QSettings is not atomic and cannot set a
// umask, so explicitly chmod the config file to 0600 (if it holds credentials) or to
// the given mode after each write.
bool chmodConfigFile(const QString &path, int mode, QString *error = nullptr);

// On-disk path of the default QSettings file (QSettings::defaultFormat / IniFormat).
// On platforms other than Windows / macOS, returns ~/.config/<org>/<app>.conf; elsewhere
// returns the QSettings fileName as is.
QString defaultSettingsFilePath(const QString &organization, const QString &application);

#endif // SAFE_FILE_WRITER_H