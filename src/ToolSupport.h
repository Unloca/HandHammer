// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TOOLSUPPORT_H
#define TOOLSUPPORT_H

#include "CodeIndexSnapshot.h"
#include "IndexBuilder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QVector>

// Read-only helpers shared by tool implementations: symbol ordering/lookup, line-based reading,
// reference scanning.
// All header-only inline functions, so tool modules that avoid QtNetwork can include them directly.

// Models often use "*" / "**" for "match all" or "the root directory"; normalize before QDir::match
inline QString normalizeGlob(const QString &value)
{
    const QString glob = value.trimmed();
    if (glob.isEmpty() || glob == QLatin1String("*") || glob == QLatin1String("**"))
        return QStringLiteral("*");
    return glob;
}

// Resolve a model-supplied relative path inside the project: an existing file has its symlinks
// resolved, and escaping the project fails immediately.
// A staged new file does not exist yet, so the normalized absolute path is returned, keeping later
// writes inside the project.
inline bool resolveInsideProject(const QString &root, const QString &relative, QString *absolute,
                                 QString *relativeOut)
{
    const QString cleaned = QDir::cleanPath(relative.trimmed());
    if (cleaned.isEmpty() || cleaned == QLatin1String(".") || cleaned == QLatin1String("..")
        || cleaned.startsWith(QStringLiteral("../")))
        return false;
    const QString joined = QDir::cleanPath(QDir(root).absoluteFilePath(cleaned));
    const QString canonical = QFileInfo(joined).canonicalFilePath();
    const QString real = canonical.isEmpty() ? joined : canonical;
    if (real != root && !real.startsWith(root + QLatin1Char('/')))
        return false;
    *absolute = real;
    *relativeOut = QDir(root).relativeFilePath(real);
    return true;
}

inline bool isHeaderPath(const QString &file)
{
    return file.endsWith(QLatin1String(".h"), Qt::CaseInsensitive)
        || file.endsWith(QLatin1String(".hpp"), Qt::CaseInsensitive)
        || file.endsWith(QLatin1String(".hh"), Qt::CaseInsensitive);
}

// Only function/method level symbols can be call targets, so classes, variables and macros are filtered out
inline bool looksCallable(const QString &kind)
{
    return kind.contains(QLatin1String("Function"), Qt::CaseInsensitive)
        || kind.contains(QLatin1String("Method"), Qt::CaseInsensitive)
        || kind.contains(QLatin1String("Constructor"), Qt::CaseInsensitive);
}

inline QJsonObject symbolJson(const KeywordRecord &record)
{
    QJsonObject object{{QStringLiteral("name"), record.name},
                       {QStringLiteral("kind"), record.kind},
                       {QStringLiteral("file"), record.file},
                       {QStringLiteral("line"), record.line},
                       {QStringLiteral("role"),
                        isHeaderPath(record.file) ? QStringLiteral("declaration")
                                                  : QStringLiteral("definition")}};
    // These fields exist only in v4+ indexes; empty for older indexes, which keeps the object compact
    if (record.endLine > 0)
        object.insert(QStringLiteral("end_line"), record.endLine);
    if (!record.container.isEmpty())
        object.insert(QStringLiteral("container"), record.container);
    if (!record.qualifier.isEmpty())
        object.insert(QStringLiteral("qualifier"), record.qualifier);
    if (!record.signature.isEmpty())
        object.insert(QStringLiteral("signature"), record.signature);
    return object;
}

// Unique key of a definition/declaration line, for filtering a symbol's own declaration out of text hits
inline QString locationKey(const QString &file, int line)
{
    return file + QLatin1Char('\n') + QString::number(line);
}

inline QSet<QString> definitionKeys(const CodeIndexSnapshot &index, const QString &name)
{
    QSet<QString> keys;
    for (int row : index.rowsByName.value(name)) {
        const KeywordRecord &record = index.records.at(row);
        keys.insert(locationKey(record.file, record.line));
    }
    return keys;
}

// Among same-named symbols prefer the definition in an implementation file, else the declaration
inline const KeywordRecord *preferredDefinition(const CodeIndexSnapshot &index,
                                                const QVector<int> &rows)
{
    const KeywordRecord *fallback = nullptr;
    for (int row : rows) {
        const KeywordRecord &record = index.records.at(row);
        if (!isHeaderPath(record.file))
            return &record;
        if (!fallback)
            fallback = &record;
    }
    return fallback;
}

// Find the innermost symbol containing the given line: the line must fall within [line, endLine].
// Without endLine (older indexes) fall back to "the nearest preceding symbol", so the feature does not
// break after an upgrade.
inline const KeywordRecord *enclosingSymbol(const CodeIndexSnapshot &index, const QString &file,
                                            int line)
{
    const QVector<int> rows = index.rowsByFile.value(file);
    int best = -1;
    for (int row : rows) {
        const KeywordRecord &record = index.records.at(row);
        if (record.line > line)
            continue;
        if (record.endLine > 0 && line > record.endLine)
            continue;
        if (best < 0) {
            best = row;
            continue;
        }
        const KeywordRecord &current = index.records.at(best);
        if (record.line > current.line) {
            best = row;
        } else if (record.line == current.line && record.endLine > 0
                   && (current.endLine == 0 || record.endLine < current.endLine)) {
            // Two symbols starting on the same line: the one ending earlier is the inner one
            best = row;
        }
    }
    return best >= 0 ? &index.records.at(best) : nullptr;
}

// Read a text file inside the project and split it into lines; out of range, binary or unreadable
// returns false.
// overlay maps relative paths to staged content: unsaved new content wins, so index tools never read
// stale code (and staged files absent from disk can still be read).
inline bool readProjectLines(const CodeIndexSnapshot &index, const QString &relative,
                             QStringList *lines, QString *error,
                             const QHash<QString, QString> *overlay = nullptr)
{
    const QString root = QFileInfo(index.root).canonicalFilePath();
    if (root.isEmpty()) {
        *error = QStringLiteral("path is outside the project");
        return false;
    }
    if (overlay) {
        const auto staged = overlay->constFind(relative);
        if (staged != overlay->constEnd()) {
            *lines = staged.value().split(QLatin1Char('\n'));
            return true;
        }
    }
    const QString canonical = QFileInfo(QDir(root).absoluteFilePath(relative)).canonicalFilePath();
    if (root.isEmpty() || canonical.isEmpty()
        || !(canonical == root || canonical.startsWith(root + QLatin1Char('/')))) {
        *error = QStringLiteral("path is outside the project");
        return false;
    }

    QFile file(canonical);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open file");
        return false;
    }
    const QByteArray data = file.read(1024 * 1024);
    if (data.contains('\0')) {
        *error = QStringLiteral("binary file");
        return false;
    }
    *lines = QString::fromUtf8(data).split(QLatin1Char('\n'));
    return true;
}

// Slice the function body downwards from the definition line: strictly bounded when endLine is known,
// otherwise brace matching; without an opening brace only a fixed number of lines is returned.
inline QStringList bodyFromDefinition(const QStringList &lines, int startLine, int maxLines,
                                      int endLine = 0)
{
    const int begin = qBound(1, startLine, lines.size());
    int hardEnd = qMin(lines.size(), begin - 1 + maxLines);
    if (endLine >= begin)
        hardEnd = qMin(hardEnd, qMin(endLine, lines.size()));
    int balance = 0;
    bool opened = false;
    int end = hardEnd;
    for (int i = begin - 1; i < hardEnd; ++i) {
        const QString &line = lines.at(i);
        for (int j = 0; j < line.size(); ++j) {
            const QChar ch = line.at(j);
            if (ch == QLatin1Char('{')) {
                ++balance;
                opened = true;
            } else if (ch == QLatin1Char('}')) {
                --balance;
            }
        }
        if (opened && balance <= 0) {
            end = i + 1;
            break;
        }
    }

    QStringList body;
    for (int i = begin - 1; i < end; ++i)
        body.append(lines.at(i));
    return body;
}

// Whole-word scan of a name across indexed files, returning the matching lines.
// References count code corpora only: index.files is textFilters' full text list (documents included),
// so narrow it by symbolFilters to avoid counting function names mentioned in md/html as references.
inline QVector<SearchHit> scanReferences(const CodeIndexSnapshot &index, const QString &name,
                                         int limit)
{
    if (name.isEmpty() || index.files.isEmpty() || index.root.isEmpty())
        return QVector<SearchHit>();
    QStringList codeFiles;
    codeFiles.reserve(index.files.size());
    for (const QString &file : index.files) {
        if (IndexBuilder::isSymbolIndexableFile(file))
            codeFiles.append(file);
    }
    if (codeFiles.isEmpty())
        return QVector<SearchHit>();
    return IndexBuilder::searchWord(index.root, codeFiles, name, limit);
}

inline QJsonObject referenceJson(const SearchHit &hit)
{
    QJsonObject object{{QStringLiteral("file"), hit.file},
                       {QStringLiteral("line"), hit.line},
                       {QStringLiteral("text"), hit.text.left(300)}};
    if (!hit.before.isEmpty() || !hit.after.isEmpty()) {
        QJsonArray before;
        for (const QString &line : hit.before)
            before.append(line);
        QJsonArray after;
        for (const QString &line : hit.after)
            after.append(line);
        object.insert(QStringLiteral("before"), before);
        object.insert(QStringLiteral("after"), after);
    }
    return object;
}

#endif // TOOLSUPPORT_H
