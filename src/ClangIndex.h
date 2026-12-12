// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef CLANGINDEX_H
#define CLANGINDEX_H

#include <QMutex>
#include <QString>
#include <QStringList>
#include <QVector>

// A single indexed symbol
struct ClangSymbol {
    QString kind;       // symbol kind (function/struct/variable...)
    QString name;       // symbol name
    QString file;       // file the symbol lives in
    unsigned line = 0;  // line number
    unsigned endLine = 0;  // end line of the declaration (function body or type definition fallback)
    QString container;  // qualified prefix of the enclosing namespace/class, e.g. "ns::Foo"
    QString qualifier;  // qualifiers (static/const/virtual...), space separated
    QString signature;  // type/function signature, e.g. "int (int, char *)"
};

// Lightweight libclang-based indexing service
class ClangIndex
{
public:
    ClangIndex();
    ~ClangIndex();

    // Parse a single source file and return its top-level symbols; on failure, error
    // carries the reason. includeDirs are passed as -I; without them some includes may
    // fail to resolve
    QVector<ClangSymbol> parseFile(const QString &path, const QStringList &includeDirs = {},
                                   QString *error = nullptr);

    // libclang version string, shown in the status bar
    static QString clangVersion();

private:
    void *m_index = nullptr; // CXIndex, kept opaque here to avoid exposing clang-c in the header
    // A CXIndex does not support concurrent parsing, so calls are serialized per instance.
    // Multiple ClangIndex instances (e.g. one per worker thread) can run in parallel.
    QMutex m_mutex;
};

#endif // CLANGINDEX_H
