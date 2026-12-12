// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef REPOMAP_H
#define REPOMAP_H

#include "CodeIndexSnapshot.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVector>

#include <algorithm>

// Builds a compact project map from the code index and injects it into the system prompt.
// Goal: the model first sees which files hold which main symbols and how often they are
// referenced, then decides what to read, cutting down blind first-round searches. Reference
// counts are sampled approximations (plain code corpus, comments/strings not parsed), so the
// output is explicitly labelled approx and must not be read as a precise call graph.
namespace RepoMap {

constexpr int kMaxSymbols = 80;
constexpr int kMaxFiles = 80;
constexpr qint64 kMaxBytesPerFile = 256 * 1024;
constexpr qint64 kMaxTotalBytes = 6 * 1024 * 1024;

inline bool isMapWorthyKind(const QString &kind)
{
    static const QSet<QString> kinds = {
        QStringLiteral("Function"), QStringLiteral("Method"), QStringLiteral("Class"),
        QStringLiteral("Struct"),   QStringLiteral("Enum"),   QStringLiteral("Macro"),
        QStringLiteral("Type"),     QStringLiteral("Interface"), QStringLiteral("Trait"),
        // libclang uses the raw CXCursorKind spellings, which differ from the lightweight extractor
        QStringLiteral("FunctionDecl"), QStringLiteral("CXXMethod"),
        QStringLiteral("CXXConstructor"), QStringLiteral("CXXDestructor"),
        QStringLiteral("CXXConversionFunction"), QStringLiteral("ClassDecl"),
        QStringLiteral("StructDecl"), QStringLiteral("UnionDecl"), QStringLiteral("EnumDecl"),
        QStringLiteral("MacroDefinition"), QStringLiteral("TypedefDecl"),
        QStringLiteral("TypeAliasDecl"), QStringLiteral("ClassTemplate"),
        QStringLiteral("FunctionTemplate"), QStringLiteral("InterfaceDecl"),
    };
    return kinds.contains(kind);
}

inline void countIdentifiers(const QByteArray &data, const QSet<QString> &names,
                             QHash<QString, int> *counts)
{
    const char *bytes = data.constData();
    const int size = data.size();
    int i = 0;
    while (i < size) {
        const char ch = bytes[i];
        const bool start = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
        if (!start) {
            ++i;
            continue;
        }
        const int begin = i;
        while (i < size) {
            const char next = bytes[i];
            if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z')
                || (next >= '0' && next <= '9') || next == '_')
                ++i;
            else
                break;
        }
        const QString token = QString::fromLatin1(bytes + begin, i - begin);
        if (names.contains(token))
            ++counts->operator[](token);
    }
}

inline QString formatSignature(const QString &signature, const QString &name)
{
    // libclang's signature holds only "return type + parameters", not the name; the name must
    // be prepended, otherwise the repo map shows rows of `int (int)` the model cannot use to
    // call search_symbol.
    QString text = name;
    const QString extra = signature.trimmed();
    if (!extra.isEmpty())
        text += QLatin1Char(' ') + extra;
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text = text.simplified();
    if (text.size() > 100)
        text = text.left(99) + QStringLiteral("…");
    return text;
}

} // namespace RepoMap

// maxChars caps the characters finally injected into the prompt; 0 means do not build one.
inline QString buildRepoMap(const CodeIndexSnapshot &index, int maxChars = 4000)
{
    if (maxChars <= 0 || index.records.isEmpty() || index.root.isEmpty())
        return QString();

    // 1. Pick candidate symbols: only navigable declaration kinds, ordered by how many files
    // declare/define them.
    struct Candidate
    {
        QString name;
        QString kind;
        QString file;
        int line = 0;
        QString signature;
        int weight = 0;
    };
    QHash<QString, Candidate> best;
    for (const KeywordRecord &record : index.records) {
        if (record.name.isEmpty() || !RepoMap::isMapWorthyKind(record.kind))
            continue;
        if (!IndexBuilder::isSymbolIndexableFile(record.file))
            continue;
        Candidate candidate;
        candidate.name = record.name;
        candidate.kind = record.kind;
        candidate.file = record.file;
        candidate.line = record.line;
        candidate.signature = record.signature;
        candidate.weight = index.rowsByName.value(record.name).size();
        const auto existing = best.constFind(record.name);
        // Keep one entry per name: prefer a definition with a signature, then the earlier line
        if (existing == best.constEnd()
            || (existing->signature.isEmpty() && !candidate.signature.isEmpty())
            || (existing->signature.isEmpty() == candidate.signature.isEmpty()
                && candidate.line < existing->line))
            best.insert(record.name, candidate);
    }
    if (best.isEmpty())
        return QString();

    QVector<Candidate> candidates;
    candidates.reserve(best.size());
    for (auto it = best.cbegin(); it != best.cend(); ++it)
        candidates.append(it.value());
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate &a, const Candidate &b) {
                  if (a.weight != b.weight)
                      return a.weight > b.weight;
                  if (a.file != b.file)
                      return a.file < b.file;
                  return a.name < b.name;
              });
    if (candidates.size() > RepoMap::kMaxSymbols)
        candidates.resize(RepoMap::kMaxSymbols);

    QSet<QString> names;
    names.reserve(candidates.size());
    for (const Candidate &candidate : candidates)
        names.insert(candidate.name);

    // 2. Pick files to sample: files defining a candidate symbol first, then topped up by
    // symbol count per file.
    QStringList scanFiles;
    QSet<QString> seenFiles;
    const auto addFile = [&](const QString &file) {
        if (seenFiles.contains(file) || !IndexBuilder::isSymbolIndexableFile(file))
            return;
        seenFiles.insert(file);
        scanFiles.append(file);
    };
    for (const Candidate &candidate : candidates)
        addFile(candidate.file);

    QVector<QPair<int, QString>> byWeight;
    byWeight.reserve(index.rowsByFile.size());
    for (auto it = index.rowsByFile.cbegin(); it != index.rowsByFile.cend(); ++it) {
        if (IndexBuilder::isSymbolIndexableFile(it.key()))
            byWeight.append(qMakePair(it.value().size(), it.key()));
    }
    std::sort(byWeight.begin(), byWeight.end(),
              [](const QPair<int, QString> &a, const QPair<int, QString> &b) {
                  if (a.first != b.first)
                      return a.first > b.first;
                  return a.second < b.second;
              });
    for (const auto &entry : byWeight) {
        if (scanFiles.size() >= RepoMap::kMaxFiles)
            break;
        addFile(entry.second);
    }

    // 3. Single pass over the code files, counting occurrences of the candidate names.
    QHash<QString, int> counts;
    qint64 totalBytes = 0;
    const QDir root(index.root);
    for (const QString &file : scanFiles) {
        if (totalBytes >= RepoMap::kMaxTotalBytes)
            break;
        QFile handle(root.absoluteFilePath(file));
        if (!handle.open(QIODevice::ReadOnly))
            continue;
        const QByteArray data = handle.read(RepoMap::kMaxBytesPerFile);
        totalBytes += data.size();
        RepoMap::countIdentifiers(data, names, &counts);
    }

    // 4. Assemble the text. Subtract the indexed declarations from the occurrence count so the
    // definition itself is not counted as a reference.
    QHash<QString, QVector<const Candidate *>> byFile;
    for (const Candidate &candidate : candidates)
        byFile[candidate.file].append(&candidate);

    QStringList files = byFile.keys();
    std::sort(files.begin(), files.end());

    QString output = QStringLiteral(
        "Repo map (sampled from the code index; refs = approximate identifier occurrences, "
        "not a call graph):\n");
    bool truncated = false;
    for (const QString &file : files) {
        QString block = file + QLatin1Char('\n');
        QVector<const Candidate *> symbols = byFile.value(file);
        std::sort(symbols.begin(), symbols.end(),
                  [](const Candidate *a, const Candidate *b) {
                      if (a->weight != b->weight)
                          return a->weight > b->weight;
                      return a->name < b->name;
                  });
        for (const Candidate *candidate : symbols) {
            const int declarations = qMax(1, candidate->weight);
            const int refs = qMax(0, counts.value(candidate->name) - declarations);
            QString line = QStringLiteral("  %1 %2").arg(
                candidate->kind,
                RepoMap::formatSignature(candidate->signature, candidate->name));
            if (refs > 0)
                line += QStringLiteral(" [refs=%1]").arg(refs);
            block += line + QLatin1Char('\n');
        }
        if (output.size() + block.size() > maxChars) {
            truncated = true;
            break;
        }
        output += block;
    }
    if (truncated)
        output += QStringLiteral("… (repo map truncated)\n");
    return output.trimmed();
}

#endif // REPOMAP_H
