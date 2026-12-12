// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "ClangIndex.h"

#include <clang-c/Index.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <QtGlobal>

// Overridable by the build system (HANDHAMMER_INDEX_CXX_STANDARD in CMakeLists.txt); fallback for standalone builds.
#ifndef HANDHAMMER_INDEX_CXX_STANDARD
#define HANDHAMMER_INDEX_CXX_STANDARD 17
#endif

namespace {

// Keep in sync with HANDHAMMER_MIN_LLVM_VERSION in CMakeLists.txt.
constexpr int kMinLibclangMajor = 14;

// CXString -> QString, releasing the underlying memory
QString cxToString(CXString value)
{
    const char *text = clang_getCString(value);
    const QString result = QString::fromUtf8(text ? text : "");
    clang_disposeString(value);
    return result;
}

// libclang major version; 0 when it cannot be parsed
int clangMajorVersion(const QString &versionText)
{
    static const QRegularExpression re(QStringLiteral("(\\d+)\\."));
    const QRegularExpressionMatch match = re.match(versionText);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

// Context used while visiting cursors
struct CollectContext {
    QVector<ClangSymbol> *symbols = nullptr;
    QString targetFileName;
    QStringList lines; // current file content, used to recover function body end lines
};

// Cursor kinds that declare a record type (struct/union/enum/class)
bool isRecordKind(CXCursorKind kind)
{
    return kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl
        || kind == CXCursor_EnumDecl || kind == CXCursor_ClassDecl;
}

// Walks semantic parents to collect namespace/class names, yielding the "ns::Foo" container
QString containerOf(CXCursor cursor)
{
    QStringList parts;
    CXCursor parent = clang_getCursorSemanticParent(cursor);
    while (!clang_Cursor_isNull(parent)) {
        const CXCursorKind kind = clang_getCursorKind(parent);
        if (kind == CXCursor_TranslationUnit || kind == CXCursor_InvalidFile)
            break;
        if (kind == CXCursor_Namespace || isRecordKind(kind)) {
            const QString name = cxToString(clang_getCursorSpelling(parent));
            // Anonymous namespaces have no usable name: skip, but keep walking up
            if (!name.isEmpty())
                parts.prepend(name);
        }
        parent = clang_getCursorSemanticParent(parent);
    }
    return parts.join(QStringLiteral("::"));
}

// End line of a declaration: macros/forward declarations may equal the start line
unsigned endLineOf(CXCursor cursor, unsigned startLine)
{
    CXFile endFile = nullptr;
    unsigned endLine = 0;
    unsigned column = 0;
    unsigned offset = 0;
    clang_getSpellingLocation(clang_getRangeEnd(clang_getCursorExtent(cursor)), &endFile,
                             &endLine, &column, &offset);
    return endLine > startLine ? endLine : startLine;
}

// Function body end line. For speed the index uses CXTranslationUnit_SkipFunctionBodies, so a
// function cursor's extent stops at the signature and gives no body boundary; recover it from source:
// scan down from the signature line for the first code-level '{', then balance to the matching '}'.
// Strings, chars and comments are skipped; returns 0 when there is no body (plain declaration).
int functionBodyEndLine(const QStringList &lines, int startLine)
{
    if (lines.isEmpty())
        return 0;
    const int begin = qBound(1, startLine, lines.size());
    int depth = 0;
    bool opened = false;
    bool inBlockComment = false;

    for (int i = begin - 1; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        bool inLineComment = false;
        bool inString = false;
        bool inChar = false;
        for (int j = 0; j < line.size(); ++j) {
            const QChar ch = line.at(j);
            const QChar next = j + 1 < line.size() ? line.at(j + 1) : QChar();
            if (inBlockComment) {
                if (ch == QLatin1Char('*') && next == QLatin1Char('/')) {
                    inBlockComment = false;
                    ++j;
                }
                continue;
            }
            if (inLineComment)
                break;
            if (inString) {
                if (ch == QLatin1Char('\\'))
                    ++j;
                else if (ch == QLatin1Char('"'))
                    inString = false;
                continue;
            }
            if (inChar) {
                if (ch == QLatin1Char('\\'))
                    ++j;
                else if (ch == QLatin1Char('\''))
                    inChar = false;
                continue;
            }
            if (ch == QLatin1Char('/') && next == QLatin1Char('/')) {
                inLineComment = true;
                continue;
            }
            if (ch == QLatin1Char('/') && next == QLatin1Char('*')) {
                inBlockComment = true;
                ++j;
                continue;
            }
            if (ch == QLatin1Char('"')) {
                inString = true;
                continue;
            }
            if (ch == QLatin1Char('\'')) {
                inChar = true;
                continue;
            }
            if (ch == QLatin1Char('{')) {
                ++depth;
                opened = true;
            } else if (ch == QLatin1Char('}') && opened) {
                if (--depth <= 0)
                    return i + 1;
            }
        }
        // Hit a semicolon before any body: this is a declaration, not a definition
        if (!opened && !inBlockComment && line.trimmed().endsWith(QLatin1Char(';')))
            return 0;
    }
    return 0;
}

// Qualifiers: storage class, const, virtual, static members, etc., space separated
QString qualifierOf(CXCursor cursor, CXCursorKind kind)
{
    QStringList parts;
    switch (clang_Cursor_getStorageClass(cursor)) {
    case CX_SC_Static:
        parts << QStringLiteral("static");
        break;
    case CX_SC_Extern:
        parts << QStringLiteral("extern");
        break;
    default:
        break;
    }
    if (kind == CXCursor_CXXMethod) {
        if (clang_CXXMethod_isStatic(cursor))
            parts << QStringLiteral("static");
        if (clang_CXXMethod_isConst(cursor))
            parts << QStringLiteral("const");
        if (clang_CXXMethod_isVirtual(cursor))
            parts << QStringLiteral("virtual");
    } else if (clang_isConstQualifiedType(clang_getCursorType(cursor))) {
        parts << QStringLiteral("const");
    }
    if (clang_getCursorLinkage(cursor) == CXLinkage_Internal)
        parts << QStringLiteral("internal");
    parts.removeDuplicates();
    return parts.join(QLatin1Char(' '));
}

CXChildVisitResult collectSymbols(CXCursor cursor, CXCursor /*parent*/, CXClientData clientData)
{
    auto *context = static_cast<CollectContext *>(clientData);
    const CXCursorKind kind = clang_getCursorKind(cursor);

    // Only real definitions are recorded for record types. A use such as `struct foo *p;` produces an
    // implicit incomplete StructDecl, and forward declarations are not definitions either; recording
    // them would make "go to definition" land on the use site instead of the type definition.
    if (isRecordKind(kind) && !clang_isCursorDefinition(cursor))
        return CXChildVisit_Recurse;

    switch (kind) {
    case CXCursor_FunctionDecl:
    case CXCursor_CXXMethod:
    case CXCursor_ClassDecl:
    case CXCursor_StructDecl:
    case CXCursor_UnionDecl:
    case CXCursor_EnumDecl:
    case CXCursor_TypedefDecl:
    case CXCursor_MacroDefinition:
    case CXCursor_VarDecl:
    case CXCursor_FieldDecl:
    case CXCursor_EnumConstantDecl: {
        CXFile file = nullptr;
        unsigned line = 0;
        unsigned column = 0;
        unsigned offset = 0;
        clang_getSpellingLocation(clang_getCursorLocation(cursor), &file, &line, &column, &offset);

        // Collect only symbols defined in the current file, skipping declarations from headers
        const QString fileName = file ? QFileInfo(cxToString(clang_getFileName(file))).fileName() : QString();
        if (fileName == context->targetFileName) {
            const QString name = cxToString(clang_getCursorSpelling(cursor));
            if (!name.isEmpty()) {
                ClangSymbol symbol;
                symbol.kind = cxToString(clang_getCursorKindSpelling(kind));
                symbol.name = name;
                symbol.file = context->targetFileName;
                symbol.line = line;
                if (kind == CXCursor_FunctionDecl || kind == CXCursor_CXXMethod) {
                    // Function body was skipped: the cursor extent is the signature only, so recover the end line
                    const int bodyEnd =
                        functionBodyEndLine(context->lines, static_cast<int>(line));
                    symbol.endLine = static_cast<unsigned>(bodyEnd > 0 ? bodyEnd : line);
                } else {
                    symbol.endLine = endLineOf(cursor, line);
                }
                symbol.container = containerOf(cursor);
                symbol.qualifier = qualifierOf(cursor, kind);
                if (kind == CXCursor_FunctionDecl || kind == CXCursor_CXXMethod)
                    symbol.signature =
                        cxToString(clang_getTypeSpelling(clang_getCursorType(cursor)))
                            .trimmed()
                            .left(300);
                context->symbols->append(symbol);
            }
        }
        break;
    }
    default:
        break;
    }

    return CXChildVisit_Recurse;
}

} // namespace

ClangIndex::ClangIndex()
    : m_index(clang_createIndex(/*excludeDeclarationsFromPCH=*/0, /*displayDiagnostics=*/0))
{
    // Warn once below the minimum version: the index still works, but newer C++ silently loses symbols.
    static const bool checked = [] {
        const int major = clangMajorVersion(cxToString(clang_getClangVersion()));
        if (major > 0 && major < kMinLibclangMajor) {
            const QString message =
                QCoreApplication::translate("ClangIndex","libclang major version %1 is lower than the required %2; the symbol index may"
                                                         " be incomplete")
                    .arg(major)
                    .arg(kMinLibclangMajor);
            qWarning("%s", qPrintable(message));
        }
        return true;
    }();
    Q_UNUSED(checked);
}

ClangIndex::~ClangIndex()
{
    if (m_index)
        clang_disposeIndex(static_cast<CXIndex>(m_index));
}

QVector<ClangSymbol> ClangIndex::parseFile(const QString &path, const QStringList &includeDirs,
                                           QString *error)
{
    QMutexLocker locker(&m_mutex);

    QVector<ClangSymbol> symbols;

    if (!m_index) {
        if (error)
            *error = QCoreApplication::translate("ClangIndex","libclang index is not initialized");
        return symbols;
    }

    // Parse C++ sources as C++, everything else as C
    const bool isCpp = path.endsWith(QLatin1String(".cpp"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String(".cc"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String(".cxx"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String(".hpp"), Qt::CaseInsensitive);

    // The arguments must outlive the call: keep them in QByteArray and hand out raw pointers
    QVector<QByteArray> args;
    args.append(isCpp ? QByteArray("-std=c++" QT_STRINGIFY(HANDHAMMER_INDEX_CXX_STANDARD))
                      : QByteArrayLiteral("-std=c11"));
    for (const QString &dir : includeDirs)
        args.append("-I" + QFile::encodeName(dir));

    QVector<const char *> argv;
    argv.reserve(args.size());
    for (const QByteArray &arg : args)
        argv.append(arg.constData());

    const QByteArray nativePath = QFile::encodeName(path);
    CXTranslationUnit unit = clang_parseTranslationUnit(
        static_cast<CXIndex>(m_index), nativePath.constData(),
        argv.data(), argv.size(), nullptr, 0,
        CXTranslationUnit_SkipFunctionBodies | CXTranslationUnit_KeepGoing
            | CXTranslationUnit_DetailedPreprocessingRecord);

    if (!unit) {
        if (error)
            *error = QCoreApplication::translate("ClangIndex","Parse failed: ") + path;
        return symbols;
    }

    CollectContext context;
    context.symbols = &symbols;
    context.targetFileName = QFileInfo(path).fileName();
    // Recovering function body end lines needs the source text; read it once and reuse it for all functions here
    QFile source(path);
    if (source.open(QIODevice::ReadOnly))
        context.lines = QString::fromUtf8(source.readAll()).split(QLatin1Char('\n'));
    clang_visitChildren(clang_getTranslationUnitCursor(unit), collectSymbols, &context);

    clang_disposeTranslationUnit(unit);
    return symbols;
}

QString ClangIndex::clangVersion()
{
    return cxToString(clang_getClangVersion());
}
