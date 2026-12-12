// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TextSearchIndex.h"

#include <QAtomicInt>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>

#include <algorithm>

namespace {

constexpr int kSchemaVersion = 1;
constexpr int kMinTrigramNeedle = 3; // A trigram needs at least 3 characters to use the index
constexpr int kMaxCandidates = 50000;
constexpr int kCommitEvery = 32; // Commit every N files, balancing speed against loss on interruption

struct FileBaseline {
    qint64 size = -1;
    qint64 mtimeMs = -1;
};

// Connection names must be unique: search_text may run on the UI thread or on the search thread.
QString nextConnectionName()
{
    static QAtomicInt seq{0};
    return QStringLiteral("handhammer_fts_%1_%2")
        .arg(reinterpret_cast<quintptr>(QThread::currentThreadId()))
        .arg(seq.fetchAndAddRelaxed(1));
}

struct DbConnection {
    QSqlDatabase db;
    QString name;

    ~DbConnection()
    {
        if (db.isValid())
            db.close();
        db = QSqlDatabase();
        if (!name.isEmpty() && QSqlDatabase::contains(name))
            QSqlDatabase::removeDatabase(name);
    }
};

QString databasePathFor(const QString &rootDir)
{
    return QDir(rootDir).filePath(QStringLiteral("handhammer.fts.db"));
}

bool runSql(QSqlDatabase &db, const QString &sql)
{
    QSqlQuery query(db);
    return query.exec(sql);
}

bool createSchema(QSqlDatabase &db)
{
    if (!runSql(db, QStringLiteral(
                        "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)")))
        return false;

    int version = -1;
    {
        QSqlQuery query(db);
        if (query.exec(QStringLiteral("SELECT value FROM meta WHERE key='schema'"))
            && query.next()) {
            version = query.value(0).toInt();
        }
    }
    if (version == kSchemaVersion)
        return true;

    // Old version or first build: rebuild the whole database so no half-stale schema is reused
    const char *drops[] = {"DROP TABLE IF EXISTS fts", "DROP TABLE IF EXISTS lines",
                           "DROP TABLE IF EXISTS files", "DROP TABLE IF EXISTS meta"};
    for (const char *sql : drops) {
        if (!runSql(db, QString::fromLatin1(sql)))
            return false;
    }

    const char *creates[] = {
        "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)",
        "CREATE TABLE files(path TEXT PRIMARY KEY, size INTEGER NOT NULL, mtime INTEGER NOT NULL)",
        "CREATE TABLE lines(id INTEGER PRIMARY KEY AUTOINCREMENT, path TEXT NOT NULL, "
        "line INTEGER NOT NULL, body TEXT NOT NULL)",
        "CREATE INDEX idx_lines_path ON lines(path)",
        "CREATE VIRTUAL TABLE fts USING fts5(body, content='lines', content_rowid='id', "
        "tokenize='trigram')",
        "CREATE TRIGGER lines_ai AFTER INSERT ON lines BEGIN "
        "INSERT INTO fts(rowid, body) VALUES (new.id, new.body); END",
        "CREATE TRIGGER lines_ad AFTER DELETE ON lines BEGIN "
        "INSERT INTO fts(fts, rowid, body) VALUES('delete', old.id, old.body); END",
        "CREATE TRIGGER lines_au AFTER UPDATE ON lines BEGIN "
        "INSERT INTO fts(fts, rowid, body) VALUES('delete', old.id, old.body); "
        "INSERT INTO fts(rowid, body) VALUES (new.id, new.body); END",
        "INSERT INTO meta(key, value) VALUES('schema', '1')",
    };
    for (const char *sql : creates) {
        if (!runSql(db, QString::fromLatin1(sql)))
            return false;
    }
    return true;
}

bool deleteFileRows(QSqlDatabase &db, const QString &relative)
{
    {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("DELETE FROM lines WHERE path=?"));
        query.addBindValue(relative);
        if (!query.exec())
            return false;
    }
    QSqlQuery query(db);
    query.prepare(QStringLiteral("DELETE FROM files WHERE path=?"));
    query.addBindValue(relative);
    return query.exec();
}

// Store one file (the caller owns the transaction). If the content cannot be read, drop the old
// rows so stale hits are not returned.
bool writeFileRows(QSqlDatabase &db, const QString &rootDir, const QString &relative,
                   const QFileInfo &info)
{
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return deleteFileRows(db, relative);

    const QString content = QString::fromUtf8(file.readAll());
    file.close();

    if (!deleteFileRows(db, relative))
        return false;

    const QStringList lines = content.split(QLatin1Char('\n'));
    QSqlQuery insert(db);
    insert.prepare(QStringLiteral("INSERT INTO lines(path, line, body) VALUES(?,?,?)"));
    for (int i = 0; i < lines.size(); ++i) {
        QString body = lines.at(i);
        if (body.endsWith(QLatin1Char('\r')))
            body.chop(1);
        insert.bindValue(0, relative);
        insert.bindValue(1, i + 1);
        insert.bindValue(2, body);
        if (!insert.exec())
            return false;
    }

    QSqlQuery upsert(db);
    upsert.prepare(QStringLiteral("INSERT INTO files(path, size, mtime) VALUES(?,?,?) "
                                  "ON CONFLICT(path) DO UPDATE SET size=excluded.size, "
                                  "mtime=excluded.mtime"));
    upsert.addBindValue(relative);
    upsert.addBindValue(info.size());
    upsert.addBindValue(info.lastModified().toMSecsSinceEpoch());
    return upsert.exec();
}

bool ensureIndexed(QSqlDatabase &db, const QString &rootDir, const QStringList &relativeFiles,
                   const QHash<QString, QString> *overlay, IndexBuilder::CancelFlag *cancel)
{
    QHash<QString, FileBaseline> known;
    {
        QSqlQuery query(db);
        if (!query.exec(QStringLiteral("SELECT path, size, mtime FROM files")))
            return false;
        while (query.next()) {
            known.insert(query.value(0).toString(),
                         FileBaseline{query.value(1).toLongLong(),
                                      query.value(2).toLongLong()});
        }
    }

    QSet<QString> overlayPaths;
    if (overlay) {
        overlayPaths.reserve(overlay->size());
        for (auto it = overlay->cbegin(); it != overlay->cend(); ++it)
            overlayPaths.insert(it.key());
    }

    const QDir root(rootDir);
    bool inTransaction = false;
    int pending = 0;
    int processed = 0;

    auto commitPending = [&]() -> bool {
        if (!inTransaction)
            return true;
        inTransaction = false;
        return db.commit();
    };

    for (const QString &relative : relativeFiles) {
        if (cancel && (++processed % 16) == 0 && cancel->isCanceled()) {
            commitPending();
            return true;
        }
        // Staged content is scanned directly by the caller, so the stale indexed content must not
        // take part in this query
        if (overlayPaths.contains(relative))
            continue;

        const QFileInfo info(root.absoluteFilePath(relative));
        if (!info.exists() || !info.isFile()) {
            if (!known.contains(relative))
                continue;
            if (!inTransaction) {
                if (!db.transaction())
                    return false;
                inTransaction = true;
            }
            if (!deleteFileRows(db, relative)) {
                db.rollback();
                return false;
            }
            known.remove(relative);
            continue;
        }

        const FileBaseline baseline{info.size(), info.lastModified().toMSecsSinceEpoch()};
        const auto it = known.constFind(relative);
        if (it != known.constEnd() && it.value().size == baseline.size
            && it.value().mtimeMs == baseline.mtimeMs) {
            continue;
        }

        if (!inTransaction) {
            if (!db.transaction())
                return false;
            inTransaction = true;
        }
        if (!writeFileRows(db, rootDir, relative, info)) {
            db.rollback();
            return false;
        }
        known.insert(relative, baseline);
        if (++pending >= kCommitEvery) {
            pending = 0;
            if (!commitPending())
                return false;
        }
    }
    return commitPending();
}

QString escapeLike(const QString &text)
{
    QString escaped;
    escaped.reserve(text.size() + 8);
    for (const QChar ch : text) {
        if (ch == QLatin1Char('%') || ch == QLatin1Char('_') || ch == QLatin1Char('\\'))
            escaped += QLatin1Char('\\');
        escaped += ch;
    }
    return escaped;
}

QRegularExpression buildPattern(const QString &text, const SearchOptions &options)
{
    QString pattern = options.regex ? text : QRegularExpression::escape(text);
    if (!options.regex && options.wholeWord)
        pattern = QStringLiteral("\\b%1\\b").arg(pattern);

    QRegularExpression::PatternOptions flags = QRegularExpression::NoPatternOption;
    if (!options.caseSensitive)
        flags |= QRegularExpression::CaseInsensitiveOption;
    return QRegularExpression(pattern, flags);
}

QStringList loadLines(const QString &rootDir, const QString &relative,
                      const QHash<QString, QString> *overlay, bool *ok)
{
    if (overlay) {
        const auto it = overlay->constFind(relative);
        if (it != overlay->constEnd()) {
            *ok = true;
            return it.value().split(QLatin1Char('\n'));
        }
    }
    QFile file(QDir(rootDir).absoluteFilePath(relative));
    if (!file.open(QIODevice::ReadOnly)) {
        *ok = false;
        return {};
    }
    const QString content = QString::fromUtf8(file.readAll());
    *ok = true;
    return content.split(QLatin1Char('\n'));
}

} // namespace

namespace TextSearchIndex {

bool search(const QString &rootDir, const QStringList &relativeFiles, const QString &text,
            const SearchOptions &options, IndexBuilder::CancelFlag *cancel,
            const QHash<QString, QString> *overlay, QVector<SearchHit> *hits)
{
    if (!hits)
        return false;
    hits->clear();

    // Regex needs a real regex engine; a too-short literal cannot use trigrams.
    if (text.isEmpty() || options.limit <= 0)
        return true;
    if (options.regex || text.size() < kMinTrigramNeedle)
        return false;
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")))
        return false;

    const QFileInfo rootInfo(rootDir);
    if (!rootInfo.exists() || !rootInfo.isDir())
        return false;

    {
        QFileInfo dbInfo(databasePathFor(rootDir));
        if (dbInfo.exists() && !dbInfo.isWritable())
            return false;
    }

    DbConnection connection;
    connection.name = nextConnectionName();
    connection.db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection.name);
    if (!connection.db.isValid())
        return false;
    connection.db.setDatabaseName(databasePathFor(rootDir));
    if (!connection.db.open())
        return false;

    runSql(connection.db, QStringLiteral("PRAGMA busy_timeout=5000"));
    runSql(connection.db, QStringLiteral("PRAGMA journal_mode=WAL"));
    runSql(connection.db, QStringLiteral("PRAGMA synchronous=NORMAL"));
    if (!createSchema(connection.db))
        return false;

    if (!ensureIndexed(connection.db, rootDir, relativeFiles, overlay, cancel))
        return false;

    if (cancel && cancel->isCanceled())
        return true;

    QHash<QString, int> order;
    order.reserve(relativeFiles.size());
    for (int i = 0; i < relativeFiles.size(); ++i) {
        if (!order.contains(relativeFiles.at(i)))
            order.insert(relativeFiles.at(i), i);
    }

    QSet<QString> overlayPaths;
    if (overlay) {
        overlayPaths.reserve(overlay->size());
        for (auto it = overlay->cbegin(); it != overlay->cend(); ++it)
            overlayPaths.insert(it.key());
    }

    const QRegularExpression pattern = buildPattern(text, options);
    if (!pattern.isValid())
        return false;
    const int contextLines = qBound(0, options.contextLines, 10);

    QVector<SearchHit> collected;

    // Staged content is not in the on-disk index: scan the raw text so results appear right after
    // apply_patch.
    if (overlay) {
        for (auto it = overlay->cbegin(); it != overlay->cend(); ++it) {
            const QString &relative = it.key();
            if (!order.contains(relative))
                continue;
            const QStringList lines = it.value().split(QLatin1Char('\n'));
            for (int i = 0; i < lines.size(); ++i) {
                if (!lines.at(i).contains(pattern))
                    continue;
                SearchHit hit;
                hit.file = relative;
                hit.line = i + 1;
                hit.text = lines.at(i).trimmed();
                collected.append(hit);
            }
        }
    }

    {
        QSqlQuery query(connection.db);
        query.setForwardOnly(true);
        query.prepare(QStringLiteral(
            "SELECT l.path, l.line, l.body FROM fts f JOIN lines l ON l.id = f.rowid "
            "WHERE f.body LIKE ? ESCAPE '\\' ORDER BY l.path, l.line LIMIT ?"));
        query.addBindValue(QStringLiteral("%%%1%%").arg(escapeLike(text)));
        query.addBindValue(kMaxCandidates);
        if (!query.exec())
            return false;

        while (query.next()) {
            const QString relative = query.value(0).toString();
            if (!order.contains(relative) || overlayPaths.contains(relative))
                continue;
            const int line = query.value(1).toInt();
            const QString body = query.value(2).toString();
            if (!body.contains(pattern))
                continue;
            SearchHit hit;
            hit.file = relative;
            hit.line = line;
            hit.text = body.trimmed();
            collected.append(hit);
        }
    }

    std::stable_sort(collected.begin(), collected.end(),
                     [&order](const SearchHit &a, const SearchHit &b) {
                         const int rankA = order.value(a.file, INT_MAX);
                         const int rankB = order.value(b.file, INT_MAX);
                         if (rankA != rankB)
                             return rankA < rankB;
                         return a.line < b.line;
                     });
    if (collected.size() > options.limit)
        collected.resize(options.limit);

    if (contextLines > 0) {
        QHash<QString, QStringList> lineCache;
        for (SearchHit &hit : collected) {
            auto cached = lineCache.constFind(hit.file);
            if (cached == lineCache.constEnd()) {
                bool ok = false;
                const QStringList lines = loadLines(rootDir, hit.file, overlay, &ok);
                cached = lineCache.insert(hit.file, ok ? lines : QStringList());
            }
            const QStringList &lines = cached.value();
            const int index = hit.line - 1;
            if (index < 0 || index >= lines.size())
                continue;
            for (int j = qMax(0, index - contextLines); j < index; ++j)
                hit.before.append(lines.at(j).left(300));
            for (int j = index + 1; j <= index + contextLines && j < lines.size(); ++j)
                hit.after.append(lines.at(j).left(300));
        }
    }

    *hits = collected;
    return true;
}

} // namespace TextSearchIndex
