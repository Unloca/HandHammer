// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "IndexTools.h"

#include "ToolArgs.h"
#include "ToolSupport.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

IndexTools::IndexTools(Context context)
    : m_context(std::move(context))
{
}

void IndexTools::registerTools(ToolRegistry &registry) const
{
    const CodeIndexSnapshotPtr index = m_context.index;
    if (!index || index->root.isEmpty())
        return;

    // While staged patches are not yet on disk, pure index results all come from the old code: every
    // index-only tool carries the index_stale marker so the model knows to cross-check the staged
    // content via read_file / search_text before concluding.
    const std::function<bool()> stale = m_context.indexStale ? m_context.indexStale
                                                             : []() { return false; };
    const auto *overlay = m_context.stagedOverlay;

    registry.addTool(
        ToolSpec{QStringLiteral("index_summary"),
                 QStringLiteral("Summarize the project code index: root, indexed file count and "
                                "symbol count. Call once when you need to check whether index "
                                "tools have data."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"), QJsonObject()}},
                 true},
        [index, stale](const QJsonObject &) {
            return QJsonObject{{QStringLiteral("root"), index->root},
                               {QStringLiteral("files"), index->files.size()},
                               {QStringLiteral("symbols"), index->records.size()},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("search_symbol"),
                 QStringLiteral("Search indexed symbols by name substring (functions, classes, "
                                "structs, enums, macros, globals) across all indexed files. "
                                "Arguments: {\"query\": \"<text>\", \"kind\": \"<optional filter, "
                                "e.g. Function>\", \"limit\": <optional, default 20, max 100>}. "
                                "Results are ordered: exact match, prefix match, then substring "
                                "match."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{
                                  {QStringLiteral("query"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("kind"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("limit"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("integer")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("query")}}},
                 true},
        [index, stale](const QJsonObject &args) {
            const QString query = argString(args, "query");
            if (query.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing query")}};

            const QString kind = argString(args, "kind");
            const int limit = argLimit(args, 20, 100);
            QVector<int> matches;
            for (int i = 0; i < index->records.size(); ++i) {
                const KeywordRecord &record = index->records.at(i);
                if (!kind.isEmpty() && !record.kind.contains(kind, Qt::CaseInsensitive))
                    continue;
                if (record.name.contains(query, Qt::CaseInsensitive))
                    matches.append(i);
            }

            // Exact > prefix > substring, ties sorted by name, so short queries do not float irrelevant symbols to the top
            std::sort(matches.begin(), matches.end(), [index, query](int left, int right) {
                const auto rank = [index, query](int row) {
                    const QString &name = index->records.at(row).name;
                    if (name.compare(query, Qt::CaseInsensitive) == 0)
                        return 0;
                    if (name.startsWith(query, Qt::CaseInsensitive))
                        return 1;
                    return 2;
                };
                const int leftRank = rank(left);
                const int rightRank = rank(right);
                if (leftRank != rightRank)
                    return leftRank < rightRank;
                // Not localeAwareCompare: tie-breaking must not drift with the process locale
                // (under C/C.UTF-8 uppercase sorts before lowercase). Compare case-insensitively
                // first, then use a case-sensitive comparison as a deterministic tie-break.
                const int insensitive = QString::compare(index->records.at(left).name,
                                                         index->records.at(right).name,
                                                         Qt::CaseInsensitive);
                if (insensitive != 0)
                    return insensitive < 0;
                return QString::compare(index->records.at(left).name,
                                        index->records.at(right).name,
                                        Qt::CaseSensitive) < 0;
            });

            QJsonArray symbols;
            for (int i = 0; i < matches.size() && i < limit; ++i)
                symbols.append(symbolJson(index->records.at(matches.at(i))));
            return QJsonObject{{QStringLiteral("symbols"), symbols},
                               {QStringLiteral("total"), matches.size()},
                               {QStringLiteral("truncated"), matches.size() > limit},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("find_definition"),
                 QStringLiteral("Find the definition/declaration of an exact symbol name in the "
                                "index. Arguments: {\"name\": \"<symbol>\", \"limit\": "
                                "<optional, default 10, max 50>}. Implementations (non-header "
                                "files) are listed before declarations in headers."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{
                                  {QStringLiteral("name"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("limit"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("integer")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("name")}}},
                 true},
        [index, stale](const QJsonObject &args) {
            const QString name = argString(args, "name");
            if (name.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing name")}};

            QVector<int> rows = index->rowsByName.value(name);
            if (rows.isEmpty()) {
                // Fall back to a case-insensitive exact match when the name casing differs from the index
                for (int i = 0; i < index->records.size(); ++i) {
                    if (index->records.at(i).name.compare(name, Qt::CaseInsensitive) == 0)
                        rows.append(i);
                }
            }
            if (rows.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("symbol not found in index")},
                                   {QStringLiteral("name"), name}};

            std::sort(rows.begin(), rows.end(), [index](int left, int right) {
                return !isHeaderPath(index->records.at(left).file)
                    && isHeaderPath(index->records.at(right).file);
            });

            const int limit = argLimit(args, 10, 50);
            QJsonArray symbols;
            for (int i = 0; i < rows.size() && i < limit; ++i)
                symbols.append(symbolJson(index->records.at(rows.at(i))));
            return QJsonObject{{QStringLiteral("symbols"), symbols},
                               {QStringLiteral("total"), rows.size()},
                               {QStringLiteral("truncated"), rows.size() > limit},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("find_references"),
                 QStringLiteral("Find whole-word textual occurrences of a name in all indexed "
                                "files. Arguments: {\"name\": \"<symbol>\", \"limit\": "
                                "<optional, default 50, max 200>}. Includes declarations, "
                                "definitions and comments; use callers_of for call sites only."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{
                                  {QStringLiteral("name"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("limit"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("integer")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("name")}}},
                 true},
        [index, stale](const QJsonObject &args) {
            const QString name = argString(args, "name");
            if (name.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing name")}};
            if (index->files.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("index is empty; no files to search")}};

            const int limit = argLimit(args, 50, 200);
            const QVector<SearchHit> hits = scanReferences(*index, name, limit);
            QJsonArray references;
            for (const SearchHit &hit : hits)
                references.append(referenceJson(hit));
            return QJsonObject{{QStringLiteral("name"), name},
                               {QStringLiteral("references"), references},
                               {QStringLiteral("truncated"), hits.size() >= limit},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("callers_of"),
                 QStringLiteral("List call sites of a function/method, based on whole-word text "
                                "search minus the symbol's own declaration/definition lines. "
                                "Arguments: {\"name\": \"<function>\", \"limit\": <optional, "
                                "default 30, max 100>}. Each hit reports the enclosing symbol as "
                                "the caller when known."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{
                                  {QStringLiteral("name"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("limit"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("integer")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("name")}}},
                 true},
        [index, stale](const QJsonObject &args) {
            const QString name = argString(args, "name");
            if (name.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing name")}};
            if (index->files.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("index is empty; no files to search")}};
            // Return early when the symbol is not in the index, avoiding a scan of the whole project for a typo
            if (index->rowsByName.value(name).isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("symbol not found in index")},
                                   {QStringLiteral("name"), name}};

            const int limit = argLimit(args, 30, 100);
            const QSet<QString> definitions = definitionKeys(*index, name);
            const QVector<SearchHit> hits = scanReferences(*index, name, limit * 2 + 20);

            QJsonArray callers;
            for (const SearchHit &hit : hits) {
                if (definitions.contains(locationKey(hit.file, hit.line)))
                    continue;
                const KeywordRecord *owner = enclosingSymbol(*index, hit.file, hit.line);
                QJsonObject item = referenceJson(hit);
                if (owner) {
                    item.insert(QStringLiteral("caller"), owner->name);
                    item.insert(QStringLiteral("caller_kind"), owner->kind);
                }
                callers.append(item);
                if (callers.size() >= limit)
                    break;
            }
            return QJsonObject{{QStringLiteral("name"), name},
                               {QStringLiteral("callers"), callers},
                               {QStringLiteral("truncated"), callers.size() >= limit},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("callees_of"),
                 QStringLiteral("List symbols called by a function/method. Reads the function "
                                "body from the definition file and matches identifiers against "
                                "the index. Arguments: {\"name\": \"<function>\", \"limit\": "
                                "<optional, default 30, max 100>}. Heuristic: comments and local "
                                "variables may cause noise."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{
                                  {QStringLiteral("name"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("limit"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("integer")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("name")}}},
                 true},
        [index, stale, overlay](const QJsonObject &args) {
            const QString name = argString(args, "name");
            if (name.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing name")}};

            const KeywordRecord *definition =
                preferredDefinition(*index, index->rowsByName.value(name));
            if (!definition)
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("symbol not found in index")},
                                   {QStringLiteral("name"), name}};

            QStringList lines;
            QString error;
            if (!readProjectLines(*index, definition->file, &lines, &error, overlay))
                return QJsonObject{{QStringLiteral("error"), error},
                                   {QStringLiteral("file"), definition->file}};

            const QString body =
                bodyFromDefinition(lines, definition->line, 400, definition->endLine)
                    .join(QLatin1Char('\n'));
            const QRegularExpression identifier(
                QStringLiteral("\\b[A-Za-z_][A-Za-z0-9_]*\\b"));
            const int limit = argLimit(args, 30, 100);

            QSet<QString> seen;
            QJsonArray callees;
            auto matches = identifier.globalMatch(body);
            while (matches.hasNext() && callees.size() < limit) {
                const QString token = matches.next().captured(0);
                if (token == name || seen.contains(token))
                    continue;
                seen.insert(token);

                const KeywordRecord *callee =
                    preferredDefinition(*index, index->rowsByName.value(token));
                if (!callee || !looksCallable(callee->kind))
                    continue;
                callees.append(symbolJson(*callee));
            }
            return QJsonObject{{QStringLiteral("name"), name},
                               {QStringLiteral("definition"), symbolJson(*definition)},
                               {QStringLiteral("callees"), callees},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("file_outline"),
                 QStringLiteral("List all indexed symbols of one file, ordered by line. "
                                "Arguments: {\"path\": \"<path relative to the project root>\"}."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{{QStringLiteral("path"),
                                           QJsonObject{{QStringLiteral("type"),
                                                        QStringLiteral("string")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("path")}}},
                 true},
        [index, stale](const QJsonObject &args) {
            const QString path = QDir::fromNativeSeparators(
                QDir::cleanPath(argString(args, "path")));
            if (path.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing path")}};

            QVector<int> rows = index->rowsByFile.value(path);
            if (rows.isEmpty()) {
                // "Empty index" and "this file has no symbols" are different things: in the former
                // case no index has been built at all, so other index tools would just return empty
                // results too and the caller should be pointed at read_file instead.
                if (index->records.isEmpty()) {
                    return QJsonObject{
                        {QStringLiteral("error"),
                         QStringLiteral("the project symbol index is empty; no index has been "
                                        "built yet")},
                        {QStringLiteral("path"), path},
                        {QStringLiteral("hint"),
                         QStringLiteral("use read_file to read this file, and ask the user to "
                                        "build the code index before using index-based tools")}};
                }
                return QJsonObject{
                    {QStringLiteral("error"),
                     QStringLiteral("file is not in the index (no indexed symbols for this file)")},
                    {QStringLiteral("path"), path},
                    {QStringLiteral("hint"),
                     QStringLiteral("the file may not be a symbol-indexed source file; use "
                                    "read_file or search_text instead")}};
            }

            std::sort(rows.begin(), rows.end(), [index](int left, int right) {
                return index->records.at(left).line < index->records.at(right).line;
            });
            QJsonArray symbols;
            for (int row : rows)
                symbols.append(symbolJson(index->records.at(row)));
            return QJsonObject{{QStringLiteral("file"), path},
                               {QStringLiteral("symbols"), symbols},
                               {QStringLiteral("index_stale"), stale()}};
        });

    registry.addTool(
        ToolSpec{QStringLiteral("symbol_context"),
                 QStringLiteral("One-call context for a symbol: its definition location, the "
                                "source body (brace-balanced, truncated) and its call sites. "
                                "Arguments: {\"name\": \"<symbol>\", \"max_lines\": "
                                "<optional, default 80, max 300>}. Prefer this over read_file "
                                "when you need to understand or modify one function."),
                 QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                             {QStringLiteral("properties"),
                              QJsonObject{
                                  {QStringLiteral("name"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("string")}}},
                                  {QStringLiteral("max_lines"),
                                   QJsonObject{{QStringLiteral("type"),
                                                QStringLiteral("integer")}}}}},
                             {QStringLiteral("required"),
                              QJsonArray{QStringLiteral("name")}}},
                 true},
        [index, stale, overlay](const QJsonObject &args) {
            const QString name = argString(args, "name");
            if (name.isEmpty())
                return QJsonObject{{QStringLiteral("error"), QStringLiteral("missing name")}};

            const KeywordRecord *definition =
                preferredDefinition(*index, index->rowsByName.value(name));
            if (!definition)
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("symbol not found in index")},
                                   {QStringLiteral("name"), name}};

            QStringList lines;
            QString error;
            if (!readProjectLines(*index, definition->file, &lines, &error, overlay))
                return QJsonObject{{QStringLiteral("error"), error},
                                   {QStringLiteral("file"), definition->file}};

            const int maxLines = qBound(10, argInt(args, "max_lines", 80), 300);
            QString code =
                bodyFromDefinition(lines, definition->line, maxLines, definition->endLine)
                    .join(QLatin1Char('\n'));
            const bool truncated = code.size() > 40000;
            if (truncated)
                code = code.left(40000) + QStringLiteral("\n...(truncated)");

            // Include call sites so the model need not send another callers_of to size up the impact
            const QSet<QString> definitions = definitionKeys(*index, name);
            QJsonArray callers;
            for (const SearchHit &hit : scanReferences(*index, name, 80)) {
                if (definitions.contains(locationKey(hit.file, hit.line)))
                    continue;
                callers.append(referenceJson(hit));
                if (callers.size() >= 15)
                    break;
            }

            return QJsonObject{{QStringLiteral("symbol"), name},
                               {QStringLiteral("definition"), symbolJson(*definition)},
                               {QStringLiteral("code"), code},
                               {QStringLiteral("callers"), callers},
                               {QStringLiteral("truncated"), truncated},
                               {QStringLiteral("index_stale"), stale()}};
        });
}
