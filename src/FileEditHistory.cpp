// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "FileEditHistory.h"

#include "LegacyPaths.h"
#include "SafeFileWriter.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

// Limits on record count and total snapshot size (oldest records are dropped first)
constexpr int kMaxRecords = 200;
constexpr qint64 kMaxTotalBytes = 64LL * 1024 * 1024;
// Above this size a snapshot stores no content, only an "edited" record
constexpr qint64 kMaxSnapshotBytes = 4LL * 1024 * 1024;

} // namespace

FileEditHistory::FileEditHistory()
{
}

void FileEditHistory::setProjectRoot(const QString &root)
{
    const QString dir =
        root.isEmpty()
            ? QString()
            : LegacyPaths::projectDataPath(root, QStringLiteral("edit_history"));
    if (dir == m_dir)
        return;
    m_dir = dir;
    load();
}

QString FileEditHistory::indexFile() const
{
    return m_dir + QStringLiteral("/index.json");
}

QString FileEditHistory::blobFile(const FileEditRecord &record, bool before) const
{
    return m_dir + QLatin1Char('/') + record.id
           + (before ? QStringLiteral(".before") : QStringLiteral(".after"));
}

void FileEditHistory::load()
{
    m_records.clear();
    if (m_dir.isEmpty())
        return;

    QFile file(indexFile());
    if (!file.open(QIODevice::ReadOnly))
        return;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject())
        return;

    const QJsonArray array = doc.object().value(QStringLiteral("records")).toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        FileEditRecord record;
        record.id = object.value(QStringLiteral("id")).toString();
        record.path = object.value(QStringLiteral("path")).toString();
        record.time = object.value(QStringLiteral("time")).toString();
        record.source = object.value(QStringLiteral("source")).toString();
        record.addedLines = object.value(QStringLiteral("addedLines")).toInt();
        record.removedLines = object.value(QStringLiteral("removedLines")).toInt();
        record.hasSnapshot = object.value(QStringLiteral("hasSnapshot")).toBool();
        record.created = object.value(QStringLiteral("created")).toBool();
        record.groupId = object.value(QStringLiteral("groupId")).toString();
        if (!record.id.isEmpty())
            m_records.append(record);
    }
}

bool FileEditHistory::save() const
{
    if (m_dir.isEmpty())
        return false;
    QDir().mkpath(m_dir);

    QJsonArray array;
    for (const FileEditRecord &record : m_records) {
        QJsonObject object;
        object.insert(QStringLiteral("id"), record.id);
        object.insert(QStringLiteral("path"), record.path);
        object.insert(QStringLiteral("time"), record.time);
        object.insert(QStringLiteral("source"), record.source);
        object.insert(QStringLiteral("addedLines"), record.addedLines);
        object.insert(QStringLiteral("removedLines"), record.removedLines);
        object.insert(QStringLiteral("hasSnapshot"), record.hasSnapshot);
        object.insert(QStringLiteral("created"), record.created);
        if (!record.groupId.isEmpty())
            object.insert(QStringLiteral("groupId"), record.groupId);
        array.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("records"), array);

    // The edit-history index must always parse as a whole: atomic write, no half JSON after a crash
    return safeWriteFile(indexFile(), QJsonDocument(root).toJson(QJsonDocument::Indented));
}

FileEditRecord FileEditHistory::recordById(const QString &id) const
{
    for (const FileEditRecord &record : m_records) {
        if (record.id == id)
            return record;
    }
    return FileEditRecord();
}

bool FileEditHistory::add(const QString &path, const QString &source, const QString &beforeText,
                          const QString &afterText, int addedLines, int removedLines, bool created,
                          const QString &groupId)
{
    FileEditRecord record;
    record.id = QString::number(QDateTime::currentMSecsSinceEpoch())
                + QLatin1Char('-') + QString::number(m_seq++);
    record.path = path;
    record.time = QDateTime::currentDateTime().toString(Qt::ISODate);
    record.source = source;
    record.addedLines = addedLines;
    record.removedLines = removedLines;
    record.created = created;
    record.groupId = groupId;

    // No project directory open: records stay in memory, no snapshot and nothing written to disk
    if (m_dir.isEmpty()) {
        m_records.prepend(record);
        prune();
        return true;
    }

    QDir().mkpath(m_dir);

    const QByteArray beforeBytes = beforeText.toUtf8();
    const QByteArray afterBytes = afterText.toUtf8();
    if (beforeBytes.size() <= kMaxSnapshotBytes && afterBytes.size() <= kMaxSnapshotBytes) {
        bool ok = true;
        const QList<QByteArray> payloads{beforeBytes, afterBytes};
        for (int i = 0; i < payloads.size() && ok; ++i)
            ok = safeWriteFile(blobFile(record, i == 0), payloads.at(i));
        record.hasSnapshot = ok;
    }

    m_records.prepend(record);
    prune();
    return save();
}

bool FileEditHistory::remove(const QString &id)
{
    for (int i = 0; i < m_records.size(); ++i) {
        if (m_records.at(i).id != id)
            continue;
        const FileEditRecord record = m_records.takeAt(i);
        if (record.hasSnapshot) {
            QFile::remove(blobFile(record, true));
            QFile::remove(blobFile(record, false));
        }
        return save();
    }
    return true;
}

bool FileEditHistory::removeForPath(const QString &path)
{
    bool changed = false;
    for (int i = m_records.size() - 1; i >= 0; --i) {
        if (m_records.at(i).path != path)
            continue;
        const FileEditRecord record = m_records.takeAt(i);
        if (record.hasSnapshot) {
            QFile::remove(blobFile(record, true));
            QFile::remove(blobFile(record, false));
        }
        changed = true;
    }
    return (!changed || m_dir.isEmpty()) ? true : save();
}

bool FileEditHistory::clear()
{
    for (const FileEditRecord &record : m_records) {
        if (!record.hasSnapshot)
            continue;
        QFile::remove(blobFile(record, true));
        QFile::remove(blobFile(record, false));
    }
    m_records.clear();
    return save();
}

QString FileEditHistory::textBefore(const FileEditRecord &record) const
{
    QFile file(blobFile(record, true));
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

QString FileEditHistory::textAfter(const FileEditRecord &record) const
{
    QFile file(blobFile(record, false));
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

void FileEditHistory::prune()
{
    const auto totalBytes = [this]() {
        qint64 sum = 0;
        for (const FileEditRecord &record : m_records) {
            if (!record.hasSnapshot)
                continue;
            sum += QFileInfo(blobFile(record, true)).size();
            sum += QFileInfo(blobFile(record, false)).size();
        }
        return sum;
    };

    while (m_records.size() > kMaxRecords
           || (m_records.size() > 1 && totalBytes() > kMaxTotalBytes)) {
        const FileEditRecord oldest = m_records.takeLast();
        if (oldest.hasSnapshot) {
            QFile::remove(blobFile(oldest, true));
            QFile::remove(blobFile(oldest, false));
        }
    }
}
