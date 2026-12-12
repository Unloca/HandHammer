// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "IndexBuilder.h"

#include "ClangIndex.h"
#include "LegacyPaths.h"
#include "TextSearchIndex.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QFuture>
#include <QSaveFile>
#include <QSet>
#include <QStringConverter>
#include <QTextStream>
#include <QThread>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace {

// Directories to skip while scanning
bool shouldSkipDir(const QString &name)
{
    return IndexBuilder::isSkippedDir(name);
}

bool isHeader(const QString &path)
{
    return path.endsWith(QLatin1String(".h"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String(".hpp"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String(".hh"), Qt::CaseInsensitive);
}

// Shared counters for scan statistics: scanDirTree is the single traversal entry point for
// both the file list and the include-directory probe, so counting here covers "how many passes"
// and "how many file headers were read" at once.
// Only used by regression probes (IndexBuilder::scanStats); in normal runs it is just one
// atomic add per directory/file.
struct ScanCounters
{
    QAtomicInteger<qint64> dirsVisited{0};
    QAtomicInteger<qint64> filesMatched{0};
    QAtomicInteger<qint64> binaryProbes{0};
    QAtomicInteger<qint64> probeBytes{0};
};

ScanCounters &scanCounters()
{
    static ScanCounters counters;
    return counters;
}

// Head bytes read by the binary sniff, kept in sync with IndexBuilder::isBinaryFile
constexpr qint64 kBinaryProbeBytes = 8192;

// Suffix looks like source but the content is binary (e.g. an encrypted .h): skip it so
// garbage is not parsed into symbols
bool looksBinaryFile(const QString &path)
{
    return IndexBuilder::isBinaryFile(path);
}

// Suffix set participating in the index: turns "*.cpp" from textFilters() into ".cpp".
// Running a glob match per file is the main CPU cost at millions of files, so replace it with
// a single hash lookup.
const QSet<QString> &textSuffixes()
{
    static const QSet<QString> suffixes = []() {
        QSet<QString> set;
        const QStringList filters = IndexBuilder::textFilters();
        set.reserve(filters.size());
        for (const QString &filter : filters)
            set.insert(filter.mid(1).toLower()); // strip the leading '*'
        return set;
    }();
    return suffixes;
}

bool hasTextSuffix(const QString &fileName)
{
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0)
        return false;
    return textSuffixes().contains(fileName.mid(dot).toLower());
}

// Walk the tree level by level: prune by directory name before entering a subdirectory (hidden
// directories and whole build*/out* trees are skipped), instead of walking the path up for every
// file - that step costs one string split per file in large directories.
// With files empty only include-directory hints (headerDirs) are collected; when probeBinary is
// true, the first 8KB of each candidate file is read to rule out binary content (only the
// index/file-list path needs this; opening a directory does not read files).
void scanDirTree(const QDir &root, const QString &dirPath, bool probeBinary,
                 QStringList *files, QSet<QString> *headerDirs,
                 IndexBuilder::ProgressCounter *counter,
                 IndexBuilder::CancelFlag *cancel)
{
    if (cancel && cancel->isCanceled())
        return;

    scanCounters().dirsVisited.fetchAndAddRelaxed(1);

    QDir dir(dirPath);
    // No name filter on directories (QDir name filtering would filter directories out too)
    dir.setFilter(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    dir.setSorting(QDir::DirsFirst | QDir::Name);

    const QFileInfoList entries = dir.entryInfoList();
    for (const QFileInfo &entry : entries) {
        if (cancel && cancel->isCanceled())
            return;
        const QString name = entry.fileName();
        if (entry.isDir()) {
            if (shouldSkipDir(name))
                continue;
            scanDirTree(root, entry.absoluteFilePath(), probeBinary, files, headerDirs,
                        counter, cancel);
            continue;
        }
        if (files && hasTextSuffix(name)) {
            ScanCounters &counters = scanCounters();
            bool binary = false;
            if (probeBinary) {
                binary = looksBinaryFile(entry.absoluteFilePath());
                counters.binaryProbes.fetchAndAddRelaxed(1);
                counters.probeBytes.fetchAndAddRelaxed(qMin(entry.size(), kBinaryProbeBytes));
            }
            if (!binary) {
                files->append(entry.absoluteFilePath());
                counters.filesMatched.fetchAndAddRelaxed(1);
                if (counter)
                    counter->done.fetchAndAddRelaxed(1);
            }
        }
        if (headerDirs && isHeader(name)) {
            const QString relativeDir = root.relativeFilePath(entry.absolutePath());
            if (!relativeDir.isEmpty() && relativeDir != QLatin1String("."))
                headerDirs->insert(relativeDir);
        }
    }
}

// Collect the text files under startDir that participate in the index (absolute paths),
// skipping hidden and build directories
QStringList scanTextFiles(const QDir &root, const QString &startDir,
                          IndexBuilder::ProgressCounter *counter = nullptr,
                          IndexBuilder::CancelFlag *cancel = nullptr)
{
    QStringList files;
    scanDirTree(root, startDir, /*probeBinary=*/true, &files, nullptr, counter, cancel);
    return files;
}

// Derive include directories from the set of "directories containing headers":
// every ancestor directory (up to 3 levels) is a candidate, plus deeper directories named
// include/inc/includes (those are usually the real -I roots), sorted shallow-to-deep and capped,
// so that styles like mbedtls's `#include "mbedtls/xxx.h"` and lwip's `#include "lwip/opt.h"`
// resolve.
QStringList includeDirsFromSet(const QDir &root, const QSet<QString> &headerDirs)
{
    const int kMaxDepth = 3;
    const int kMaxDirs = 64;

    QSet<QString> relativeDirs;
    for (const QString &dir : headerDirs) {
        if (dir.isEmpty() || dir == QLatin1String("."))
            continue;
        const QStringList parts = dir.split(QLatin1Char('/'), Qt::SkipEmptyParts);

        QString accumulated;
        for (int i = 0; i < parts.size() && i < kMaxDepth; ++i) {
            accumulated = accumulated.isEmpty() ? parts.at(i)
                                                : accumulated + QLatin1Char('/') + parts.at(i);
            relativeDirs.insert(accumulated);
        }

        // Deep include/inc directories count too: taking only the first few levels misses the
        // real -I root, so #include "lwip/opt.h" in headers fails to resolve and the struct
        // definitions inside conditional blocks (such as struct tcp_pcb) are all lost.
        accumulated.clear();
        for (int i = 0; i < parts.size(); ++i) {
            accumulated = accumulated.isEmpty() ? parts.at(i)
                                                : accumulated + QLatin1Char('/') + parts.at(i);
            const QString &name = parts.at(i);
            if (name == QLatin1String("include") || name == QLatin1String("inc")
                || name == QLatin1String("includes")) {
                relativeDirs.insert(accumulated);
            }
        }
    }

    QStringList dirs = relativeDirs.values();
    std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) {
        const int depthA = a.count(QLatin1Char('/'));
        const int depthB = b.count(QLatin1Char('/'));
        if (depthA != depthB)
            return depthA < depthB;
        return a < b;
    });
    if (dirs.size() > kMaxDirs)
        dirs = dirs.mid(0, kMaxDirs);

    // The project root itself is included too
    QStringList result;
    result.append(root.absolutePath());
    for (const QString &dir : dirs)
        result.append(root.absoluteFilePath(dir));
    return result;
}

// Pick the directories containing headers from an existing file list (reused by the build path:
// the list is needed anyway)
QStringList collectIncludeDirs(const QDir &root, const QStringList &files,
                               IndexBuilder::CancelFlag *cancel = nullptr)
{
    QSet<QString> headerDirs;
    int scanned = 0;
    for (const QString &path : files) {
        if (cancel && (++scanned % 256) == 0 && cancel->isCanceled())
            break;
        if (!isHeader(path))
            continue;
        const QString relativeDir = root.relativeFilePath(QFileInfo(path).absolutePath());
        if (!relativeDir.isEmpty() && relativeDir != QLatin1String("."))
            headerDirs.insert(relativeDir);
    }
    return includeDirsFromSet(root, headerDirs);
}

// ---------------------------------------------------------------------------
// Lightweight symbol extractor
//
// libclang only parses the C/C++ family. Other languages use the same suffix split as
// SyntaxHighlighter::setLanguageForFile and extract symbols with line-based regexes, so
// "every language with syntax highlighting can be indexed".
// ---------------------------------------------------------------------------

enum class Language {
    Unknown,
    Cxx,
    Java,
    Scala,
    Groovy,
    Kotlin,
    CSharp,
    Go,
    Rust,
    Swift,
    Php,
    Ruby,
    Perl,
    R,
    JavaScript,
    Python,
    Shell,
    Sql,
    Lua,
    Json,
    Markup,
    Markdown,
    CMake,
    Make,
    Assembly,
    Config,
    Css
};

// Determine the language by suffix; the suffix set matches syntax highlighting (plus CUDA's
// .cu/.cuh)
Language languageForFile(const QString &fileName)
{
    const QFileInfo info(fileName);
    if (info.fileName().compare(QLatin1String("CMakeLists.txt"), Qt::CaseInsensitive) == 0)
        return Language::CMake;
    // Suffix-less Makefile must be highlighted and indexed too
    if (info.fileName().compare(QLatin1String("Makefile"), Qt::CaseInsensitive) == 0)
        return Language::Make;

    const QString suffix = info.suffix().toLower();
    if (suffix.isEmpty())
        return Language::Unknown;

    static const QHash<QString, Language> map = {
        // C/C++ family (handed to libclang)
        {QStringLiteral("c"), Language::Cxx},
        {QStringLiteral("h"), Language::Cxx},
        {QStringLiteral("cc"), Language::Cxx},
        {QStringLiteral("cpp"), Language::Cxx},
        {QStringLiteral("cxx"), Language::Cxx},
        {QStringLiteral("hpp"), Language::Cxx},
        {QStringLiteral("hh"), Language::Cxx},
        {QStringLiteral("hxx"), Language::Cxx},
        {QStringLiteral("inl"), Language::Cxx},
        {QStringLiteral("ipp"), Language::Cxx},
        {QStringLiteral("m"), Language::Cxx},
        {QStringLiteral("mm"), Language::Cxx},
        {QStringLiteral("cu"), Language::Cxx},
        {QStringLiteral("cuh"), Language::Cxx},
        // JVM languages
        {QStringLiteral("java"), Language::Java},
        {QStringLiteral("kt"), Language::Kotlin},
        {QStringLiteral("kts"), Language::Kotlin},
        {QStringLiteral("scala"), Language::Scala},
        {QStringLiteral("groovy"), Language::Groovy},
        {QStringLiteral("gradle"), Language::Groovy},
        // C# / Go / Rust / Swift
        {QStringLiteral("cs"), Language::CSharp},
        {QStringLiteral("go"), Language::Go},
        {QStringLiteral("rs"), Language::Rust},
        {QStringLiteral("swift"), Language::Swift},
        // Scripting
        {QStringLiteral("php"), Language::Php},
        {QStringLiteral("rb"), Language::Ruby},
        {QStringLiteral("pl"), Language::Perl},
        {QStringLiteral("pm"), Language::Perl},
        {QStringLiteral("r"), Language::R},
        {QStringLiteral("py"), Language::Python},
        {QStringLiteral("pyw"), Language::Python},
        {QStringLiteral("sh"), Language::Shell},
        {QStringLiteral("bash"), Language::Shell},
        {QStringLiteral("zsh"), Language::Shell},
        {QStringLiteral("ksh"), Language::Shell},
        {QStringLiteral("bashrc"), Language::Shell},
        // Front-end
        {QStringLiteral("js"), Language::JavaScript},
        {QStringLiteral("jsx"), Language::JavaScript},
        {QStringLiteral("ts"), Language::JavaScript},
        {QStringLiteral("tsx"), Language::JavaScript},
        {QStringLiteral("mjs"), Language::JavaScript},
        {QStringLiteral("cjs"), Language::JavaScript},
        {QStringLiteral("vue"), Language::JavaScript},
        {QStringLiteral("css"), Language::Css},
        {QStringLiteral("scss"), Language::Css},
        {QStringLiteral("less"), Language::Css},
        // Config and data
        {QStringLiteral("json"), Language::Json},
        {QStringLiteral("sql"), Language::Sql},
        {QStringLiteral("lua"), Language::Lua},
        {QStringLiteral("yaml"), Language::Config},
        {QStringLiteral("yml"), Language::Config},
        {QStringLiteral("toml"), Language::Config},
        {QStringLiteral("ini"), Language::Config},
        {QStringLiteral("cfg"), Language::Config},
        {QStringLiteral("conf"), Language::Config},
        {QStringLiteral("properties"), Language::Config},
        // Markup and docs
        {QStringLiteral("xml"), Language::Markup},
        {QStringLiteral("html"), Language::Markup},
        {QStringLiteral("htm"), Language::Markup},
        {QStringLiteral("xhtml"), Language::Markup},
        {QStringLiteral("svg"), Language::Markup},
        {QStringLiteral("ui"), Language::Markup},
        {QStringLiteral("plist"), Language::Markup},
        {QStringLiteral("xaml"), Language::Markup},
        {QStringLiteral("qrc"), Language::Markup},
        {QStringLiteral("dtd"), Language::Markup},
        {QStringLiteral("xsl"), Language::Markup},
        {QStringLiteral("xslt"), Language::Markup},
        {QStringLiteral("md"), Language::Markdown},
        {QStringLiteral("markdown"), Language::Markdown},
        {QStringLiteral("rst"), Language::Markdown},
        // Build and assembly
        {QStringLiteral("cmake"), Language::CMake},
        {QStringLiteral("mk"), Language::Make},
        {QStringLiteral("mak"), Language::Make},
        {QStringLiteral("s"), Language::Assembly},
        {QStringLiteral("asm"), Language::Assembly}};
    return map.value(suffix, Language::Unknown);
}

// One line-based match rule: on a hit, nameGroup is the symbol name and kindGroup may be the kind
struct SymbolRule {
    QRegularExpression pattern;
    QString kind;
    int nameGroup = 1;
    int kindGroup = 0;
};

struct LanguageRules {
    QVector<SymbolRule> rules;
    QStringList commentPrefixes; // lines starting with these are comments and skipped outright
};

void addRule(QVector<SymbolRule> &rules, const QString &pattern, const QString &kind,
             int nameGroup = 1, int kindGroup = 0,
             QRegularExpression::PatternOptions options = QRegularExpression::NoPatternOption)
{
    SymbolRule rule;
    rule.pattern = QRegularExpression(pattern, options);
    rule.kind = kind;
    rule.nameGroup = nameGroup;
    rule.kindGroup = kindGroup;
    rules.append(rule);
}

const LanguageRules &rulesFor(Language language)
{
    static const QHash<int, LanguageRules> table = []() {
        QHash<int, LanguageRules> map;
        const QStringList cLikeComments = {QStringLiteral("//"), QStringLiteral("/*"),
                                           QStringLiteral("*"), QStringLiteral("*/")};
        const QStringList hashComments = {QStringLiteral("#")};

        {
            // Java
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|interface|enum|record)\s+([A-Za-z_$][\w$]*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:(?:public|protected|private|static|final|abstract|synchronized|native|default|strictfp|transient|volatile)\s+)*(?!return\b|throw\b|new\b|if\b|for\b|while\b|switch\b|catch\b)(?:[\w$.<>\[\],?]+\s+)+([A-Za-z_$][\w$]*)\s*\()RE"),
                    QStringLiteral("Method"));
            map.insert(static_cast<int>(Language::Java), rules);
        }
        {
            // Scala
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|trait|object|case\s+class)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules, QStringLiteral(R"RE(\bdef\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:private\s+|protected\s+|override\s+)*(?:val|var)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Property"));
            map.insert(static_cast<int>(Language::Scala), rules);
        }
        {
            // Groovy / Gradle
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|interface|trait|enum)\s+([A-Za-z_$][\w$]*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(\bdef\s+([A-Za-z_$][\w$]*)\s*\()RE"),
                    QStringLiteral("Function"));
            map.insert(static_cast<int>(Language::Groovy), rules);
        }
        {
            // Kotlin
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|interface|object|enum\s+class|data\s+class|sealed\s+class)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(\bfun\s+(?:<[^>]*>\s*)?(?:[\w.]+\.)?([A-Za-z_]\w*)\s*\()RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:@\w+\s+)*(?:val|var)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Property"));
            map.insert(static_cast<int>(Language::Kotlin), rules);
        }
        {
            // C#
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|struct|interface|enum|record|delegate)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:(?:public|private|protected|internal|static|virtual|override|abstract|sealed|async|extern|unsafe|partial|new)\s+)*(?!return\b|throw\b|new\b|if\b|for\b|foreach\b|while\b|switch\b|catch\b|using\b)(?:[\w.<>\[\],?]+\s+)+([A-Za-z_]\w*)\s*\()RE"),
                    QStringLiteral("Method"));
            map.insert(static_cast<int>(Language::CSharp), rules);
        }
        {
            // Go
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*func\s+(?:\([^)]*\)\s*)?([A-Za-z_]\w*)\s*[\(\[])RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*type\s+([A-Za-z_]\w*)\s+(struct|interface)\b)RE"),
                    QStringLiteral("Type"), 1, 2);
            addRule(rules.rules, QStringLiteral(R"RE(^\s*(?:var|const)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Variable"));
            map.insert(static_cast<int>(Language::Go), rules);
        }
        {
            // Rust
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:pub(?:\([^)]*\))?\s+)?(?:async\s+)?(?:unsafe\s+)?(?:extern\s+"[^"]*"\s+)?fn\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:pub(?:\([^)]*\))?\s+)?(struct|enum|trait|union|type)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Type"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:pub\s+)?(?:const|static)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Constant"));
            addRule(rules.rules, QStringLiteral(R"RE(^\s*macro_rules!\s*([A-Za-z_]\w*))RE"),
                    QStringLiteral("Macro"));
            map.insert(static_cast<int>(Language::Rust), rules);
        }
        {
            // Swift
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|struct|enum|protocol|extension|actor)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Type"), 2, 1);
            addRule(rules.rules, QStringLiteral(R"RE(\bfunc\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules, QStringLiteral(R"RE(\b(?:let|var)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Variable"));
            map.insert(static_cast<int>(Language::Swift), rules);
        }
        {
            // PHP
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|interface|trait|enum)\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules, QStringLiteral(R"RE(\bfunction\s+&?\s*([A-Za-z_]\w*)\s*\()RE"),
                    QStringLiteral("Function"));
            map.insert(static_cast<int>(Language::Php), rules);
        }
        {
            // Ruby
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules, QStringLiteral(R"RE(^\s*(class|module)\s+([A-Z]\w*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*def\s+(?:self\.)?([A-Za-z_]\w*[?!]?))RE"),
                    QStringLiteral("Method"));
            map.insert(static_cast<int>(Language::Ruby), rules);
        }
        {
            // Perl
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules, QStringLiteral(R"RE(^\s*sub\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Subroutine"));
            addRule(rules.rules, QStringLiteral(R"RE(^\s*package\s+([\w:]+))RE"),
                    QStringLiteral("Package"));
            map.insert(static_cast<int>(Language::Perl), rules);
        }
        {
            // R
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*([A-Za-z.][\w.]*)\s*(?:<<-|<-)\s*function\b)RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*([A-Za-z.][\w.]*)\s*(?:<<-|<-)\s*(?!function\b))RE"),
                    QStringLiteral("Variable"));
            map.insert(static_cast<int>(Language::R), rules);
        }
        {
            // JavaScript / TypeScript / Vue
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(class|interface|enum)\s+([A-Za-z_$][\w$]*))RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(\bfunction\s*\*?\s*([A-Za-z_$][\w$]*)\s*\()RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:export\s+(?:default\s+)?)?(?:const|let|var)\s+([A-Za-z_$][\w$]*)\s*=\s*(?:async\s*)?(?:function\b|\([^)]*\)\s*=>|[A-Za-z_$][\w$]*\s*=>))RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:export\s+)?(?:const|let|var)\s+([A-Za-z_$][\w$]*)\s*=(?!=))RE"),
                    QStringLiteral("Variable"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(\b(?:type|namespace|module)\s+([A-Za-z_$][\w$]*))RE"),
                    QStringLiteral("Type"));
            // Methods in classes/objects: indented at least two spaces, excluding control keywords
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s{2,}(?:async\s+)?(?:static\s+)?(?:get\s+|set\s+)?(?!if\b|for\b|while\b|switch\b|catch\b|return\b|function\b|else\b|do\b)([A-Za-z_$][\w$]*)\s*\([^)]*\)\s*\{)RE"),
                    QStringLiteral("Method"));
            map.insert(static_cast<int>(Language::JavaScript), rules);
        }
        {
            // Python
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:async\s+)?def\s+([A-Za-z_]\w*)\s*\()RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules, QStringLiteral(R"RE(^\s*class\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Class"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^([A-Za-z_]\w*)\s*(?::[^=\n]+)?=(?!=))RE"),
                    QStringLiteral("Variable"));
            map.insert(static_cast<int>(Language::Python), rules);
        }
        {
            // Shell
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:function\s+)?([A-Za-z_][\w-]*)\s*\(\s*\))RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*function\s+([A-Za-z_][\w-]*))RE"),
                    QStringLiteral("Function"));
            map.insert(static_cast<int>(Language::Shell), rules);
        }
        {
            // SQL
            LanguageRules rules;
            rules.commentPrefixes = QStringList{QStringLiteral("--")};
            addRule(rules.rules,
                    QStringLiteral(R"RE(\bCREATE\s+(?:OR\s+REPLACE\s+)?(TABLE|VIEW|INDEX|PROCEDURE|FUNCTION|TRIGGER|SCHEMA|DATABASE|TYPE)\s+(?:IF\s+NOT\s+EXISTS\s+)?([\w.$"\[\]]+))RE"),
                    QStringLiteral("Object"), 2, 1,
                    QRegularExpression::CaseInsensitiveOption);
            map.insert(static_cast<int>(Language::Sql), rules);
        }
        {
            // Lua
            LanguageRules rules;
            rules.commentPrefixes = QStringList{QStringLiteral("--")};
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:local\s+)?function\s+([\w.:]+))RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:local\s+)?([A-Za-z_]\w*)\s*=\s*function\b)RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:local\s+)?([A-Za-z_]\w*)\s*=(?!=))RE"),
                    QStringLiteral("Variable"));
            map.insert(static_cast<int>(Language::Lua), rules);
        }
        {
            // JSON: take only shallowly indented keys so deep data does not bloat the index
            LanguageRules rules;
            addRule(rules.rules, QStringLiteral(R"RE(^\s{0,8}"([^"]+)"\s*:)RE"),
                    QStringLiteral("Key"));
            map.insert(static_cast<int>(Language::Json), rules);
        }
        {
            // Markup files such as XML / HTML / Qt .ui
            LanguageRules rules;
            rules.commentPrefixes = QStringList{QStringLiteral("<!--")};
            addRule(rules.rules,
                    QStringLiteral(R"RE(\bid\s*=\s*["']([^"']+)["'])RE"), QStringLiteral("ID"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(\bname\s*=\s*["']([^"']+)["'])RE"), QStringLiteral("Name"));
            map.insert(static_cast<int>(Language::Markup), rules);
        }
        {
            // Markdown: headings become jumpable symbols
            LanguageRules rules;
            addRule(rules.rules, QStringLiteral(R"RE(^\s{0,3}#{1,6}\s+(.+?)\s*#*\s*$)RE"),
                    QStringLiteral("Heading"));
            map.insert(static_cast<int>(Language::Markdown), rules);
        }
        {
            // CMake
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(function|macro)\s*\(\s*([A-Za-z_]\w*))RE"),
                    QStringLiteral("Function"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:add_executable|add_library|add_subdirectory|add_custom_target|add_test)\s*\(\s*([^\s)]+))RE"),
                    QStringLiteral("Target"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:set|option)\s*\(\s*([A-Za-z_]\w*))RE"),
                    QStringLiteral("Variable"));
            addRule(rules.rules, QStringLiteral(R"RE(^\s*project\s*\(\s*([^\s)]+))RE"),
                    QStringLiteral("Project"));
            map.insert(static_cast<int>(Language::CMake), rules);
        }
        {
            // Makefile
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules, QStringLiteral(R"RE(^([A-Za-z0-9_.$()/-]+)\s*:(?!=))RE"),
                    QStringLiteral("Target"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^([A-Za-z_]\w*)\s*(?::=|\+=|\?=|=))RE"),
                    QStringLiteral("Variable"));
            map.insert(static_cast<int>(Language::Make), rules);
        }
        {
            // Assembly
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules, QStringLiteral(R"RE(^([A-Za-z_.$][\w.$]*)\s*:)RE"),
                    QStringLiteral("Label"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*\.(?:globl|global|extern)\s+([\w.$]+))RE"),
                    QStringLiteral("Symbol"));
            map.insert(static_cast<int>(Language::Assembly), rules);
        }
        {
            // YAML / TOML / INI / properties
            LanguageRules rules;
            rules.commentPrefixes = hashComments;
            addRule(rules.rules, QStringLiteral(R"RE(^\s*\[([^\]]+)\])RE"),
                    QStringLiteral("Section"));
            addRule(rules.rules, QStringLiteral(R"RE(^([A-Za-z_][\w.-]*)\s*[:=])RE"),
                    QStringLiteral("Key"));
            map.insert(static_cast<int>(Language::Config), rules);
        }
        {
            // CSS / SCSS / LESS
            LanguageRules rules;
            rules.commentPrefixes = QStringList{QStringLiteral("/*"), QStringLiteral("*"),
                                               QStringLiteral("//")};
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*@(?:-webkit-)?keyframes\s+([\w-]+))RE"),
                    QStringLiteral("Keyframes"));
            addRule(rules.rules, QStringLiteral(R"RE(^\s*@mixin\s+([\w-]+))RE"),
                    QStringLiteral("Mixin"));
            addRule(rules.rules, QStringLiteral(R"RE(^\s*\$([\w-]+)\s*:)RE"),
                    QStringLiteral("Variable"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^([.#][\w-]+(?:[\s,:>+~.#\[\]="'\w-]*)?)\s*\{)RE"),
                    QStringLiteral("Selector"));
            map.insert(static_cast<int>(Language::Css), rules);
        }
        {
            // C/C++ fallback rules: with system/Qt headers missing, libclang stops early at the
            // error limit, and a large file may yield only 1-2 symbols; line-based rules fill in
            // classes, functions and macros.
            LanguageRules rules;
            rules.commentPrefixes = cLikeComments;
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:template\s*<[^>]*>\s*)?(class|struct|union)\s+(?:[A-Z_][A-Z_0-9]*\s+)?([A-Za-z_]\w*)\s*(?:final\s*)?(?:[:][^;{]*)?(?:\{.*)?$)RE"),
                    QStringLiteral("Class"), 2, 1);
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?:typedef\s+)?enum(?:\s+class)?\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Enum"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*#\s*define\s+([A-Za-z_]\w*))RE"),
                    QStringLiteral("Macro"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?![,:])(?:template\s*<[^>]*>\s*)?(?:[\w:<>,\*&]+\s+)+(?!if\b|for\b|while\b|switch\b|catch\b|return\b|sizeof\b|else\b|do\b|new\b|delete\b|throw\b)([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)\s*\([^;{}\[\]"]*\)\s*(?:const\s*)?(?:noexcept(?:\s*\([^)]*\))?\s*)?(?:->\s*[^{;]+)?(?:[:][^{;]*)?(?:\{|\s*$))RE"),
                    QStringLiteral("Function"));
            // Constructors/destructors have no return type; recognize them by the matching
            // qualified name, so calls like QObject::connect are not taken for definitions
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?![,:])(?:template\s*<[^>]*>\s*)?([A-Za-z_]\w*)::~?\1\s*\([^;{}\[\]"]*\)\s*(?:[:][^{;]*)?(?:\{|\s*$))RE"),
                    QStringLiteral("Function"));
            // When the parameter list spans lines, at least record the function/constructor name
            // (no closing paren on the first line)
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?![,:])(?:[\w:<>,\*&]+\s+)+([A-Za-z_]\w*::[A-Za-z_]\w*)\s*\([^;{}]*$)RE"),
                    QStringLiteral("Function"));
            addRule(rules.rules,
                    QStringLiteral(R"RE(^\s*(?![,:])([A-Za-z_]\w*)::~?\1\s*\([^;{}]*$)RE"),
                    QStringLiteral("Function"));
            map.insert(static_cast<int>(Language::Cxx), rules);
        }

        return map;
    }();

    static const LanguageRules empty;
    const auto it = table.constFind(static_cast<int>(language));
    return it == table.constEnd() ? empty : it.value();
}

// Apply the language rules line by line, returning the file's symbols (line is 1-based)
QVector<ClangSymbol> parseTextSymbols(const QString &path, Language language)
{
    QVector<ClangSymbol> symbols;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return symbols;
    const QString content = QString::fromUtf8(file.readAll());
    file.close();

    const LanguageRules &rules = rulesFor(language);
    const QString fileName = QFileInfo(path).fileName();
    const QStringList lines = content.split(QLatin1Char('\n'));

    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;

        bool comment = false;
        for (const QString &prefix : rules.commentPrefixes) {
            if (trimmed.startsWith(prefix)) {
                comment = true;
                break;
            }
        }
        if (comment)
            continue;

        // Take only the first hit per line, so one line does not yield several duplicate symbols
        for (const SymbolRule &rule : rules.rules) {
            const QRegularExpressionMatch match = rule.pattern.match(line);
            if (!match.hasMatch())
                continue;

            const QString name = match.captured(rule.nameGroup).trimmed();
            if (name.isEmpty())
                continue;

            ClangSymbol symbol;
            symbol.name = name;
            symbol.kind = rule.kind;
            if (rule.kindGroup > 0) {
                QString kind = match.captured(rule.kindGroup).simplified().toLower();
                if (!kind.isEmpty()) {
                    kind[0] = kind.at(0).toUpper();
                    symbol.kind = kind;
                }
            }
            symbol.file = fileName;
            symbol.line = static_cast<unsigned>(i + 1);
            symbols.append(symbol);
            break;
        }
    }

    return symbols;
}

// Single entry point: C/C++ goes to libclang, other supported languages use the lightweight
// extractor.
// With headers missing, libclang may resolve only a few symbols (even 1-2); judging by "very few
// symbols" alone would miss files like AiPanel.cpp that keep only a few dozen of their hundreds of
// definitions, so C/C++ always runs the line-based rules too and keeps whichever set is larger.
QVector<ClangSymbol> collectSymbols(const QString &path, ClangIndex *clang,
                                    const QStringList &includeDirs, QString *error)
{
    const Language language = languageForFile(path);
    if (language == Language::Cxx) {
        QVector<ClangSymbol> symbols;
        if (clang) {
            symbols = clang->parseFile(path, includeDirs, error);
        } else {
            ClangIndex local;
            symbols = local.parseFile(path, includeDirs, error);
        }
        // With system/Qt headers missing, libclang stops early at the error limit and leaves only
        // part of the symbols. The line-based rules are coarser (they may duplicate declarations
        // and definitions), but if they recognize more than libclang, libclang missed some:
        // coarser is acceptable, letting symbols vanish from the index is not, since
        // file_outline / find_definition would then return empty results for these files.
        const QVector<ClangSymbol> fallback = parseTextSymbols(path, Language::Cxx);
        if (fallback.size() > symbols.size())
            symbols = fallback;
        return symbols;
    }
    if (language == Language::Unknown)
        return QVector<ClangSymbol>();
    return parseTextSymbols(path, language);
}

} // namespace

bool IndexBuilder::isSkippedDir(const QString &name)
{
    if (name.startsWith(QLatin1Char('.')))
        return true;
    // Build output directories: build, build-verify, out, out-debug, etc. all have to be skipped.
    // Previously only a directory named exactly "build" was skipped, so build-* went into the
    // index and the two paths behaved differently.
    const auto isFamily = [&name](const QString &base) {
        return name.compare(base, Qt::CaseInsensitive) == 0
            || name.startsWith(base + QLatin1Char('-'), Qt::CaseInsensitive)
            || name.startsWith(base + QLatin1Char('_'), Qt::CaseInsensitive);
    };
    return isFamily(QStringLiteral("build")) || isFamily(QStringLiteral("out"));
}

QStringList IndexBuilder::textFilters()
{
    return {
        // C/C++ family
        QStringLiteral("*.c"), QStringLiteral("*.h"), QStringLiteral("*.cc"),
        QStringLiteral("*.cpp"), QStringLiteral("*.cxx"), QStringLiteral("*.hpp"),
        QStringLiteral("*.hh"), QStringLiteral("*.hxx"), QStringLiteral("*.inl"),
        QStringLiteral("*.ipp"), QStringLiteral("*.m"), QStringLiteral("*.mm"),
        QStringLiteral("*.cu"), QStringLiteral("*.cuh"),
        // JVM languages
        QStringLiteral("*.java"), QStringLiteral("*.kt"), QStringLiteral("*.kts"),
        QStringLiteral("*.scala"), QStringLiteral("*.groovy"), QStringLiteral("*.gradle"),
        // C# / Go / Rust / Swift
        QStringLiteral("*.cs"), QStringLiteral("*.go"), QStringLiteral("*.rs"),
        QStringLiteral("*.swift"),
        // Scripting
        QStringLiteral("*.py"), QStringLiteral("*.pyw"), QStringLiteral("*.rb"),
        QStringLiteral("*.pl"), QStringLiteral("*.pm"), QStringLiteral("*.php"),
        QStringLiteral("*.lua"), QStringLiteral("*.r"), QStringLiteral("*.R"),
        QStringLiteral("*.sh"), QStringLiteral("*.bash"), QStringLiteral("*.zsh"),
        QStringLiteral("*.ksh"),
        // Front-end
        QStringLiteral("*.js"), QStringLiteral("*.jsx"), QStringLiteral("*.ts"),
        QStringLiteral("*.tsx"), QStringLiteral("*.mjs"), QStringLiteral("*.cjs"),
        QStringLiteral("*.vue"), QStringLiteral("*.css"), QStringLiteral("*.scss"),
        QStringLiteral("*.less"),
        // Config and data
        QStringLiteral("*.json"), QStringLiteral("*.yaml"), QStringLiteral("*.yml"),
        QStringLiteral("*.toml"), QStringLiteral("*.ini"), QStringLiteral("*.cfg"),
        QStringLiteral("*.conf"), QStringLiteral("*.properties"), QStringLiteral("*.sql"),
        // Markup and docs
        QStringLiteral("*.xml"), QStringLiteral("*.html"), QStringLiteral("*.htm"),
        QStringLiteral("*.xhtml"), QStringLiteral("*.svg"), QStringLiteral("*.ui"),
        QStringLiteral("*.plist"), QStringLiteral("*.xaml"), QStringLiteral("*.qrc"),
        QStringLiteral("*.dtd"), QStringLiteral("*.xsl"), QStringLiteral("*.xslt"),
        QStringLiteral("*.md"), QStringLiteral("*.markdown"), QStringLiteral("*.rst"),
        QStringLiteral("*.txt"),
        // Build and assembly
        QStringLiteral("CMakeLists.txt"), QStringLiteral("*.cmake"),
        QStringLiteral("Makefile"), QStringLiteral("makefile"),
        QStringLiteral("*.mk"), QStringLiteral("*.mak"),
        QStringLiteral("*.s"), QStringLiteral("*.S"), QStringLiteral("*.asm"),
        // EDA / hardware description: KiCad S-expression files are plain text too, and leaving
        // them out of the index makes search_text's directory+glob search silently return 0.
        QStringLiteral("*.kicad_pcb"), QStringLiteral("*.kicad_sch"),
        QStringLiteral("*.kicad_sym"), QStringLiteral("*.kicad_mod"),
        QStringLiteral("*.kicad_pro"), QStringLiteral("*.kicad_wks")};
}

QStringList IndexBuilder::symbolFilters()
{
    return {
        // C/C++ family (including CUDA and Objective-C)
        QStringLiteral("*.c"), QStringLiteral("*.h"), QStringLiteral("*.cc"),
        QStringLiteral("*.cpp"), QStringLiteral("*.cxx"), QStringLiteral("*.hpp"),
        QStringLiteral("*.hh"), QStringLiteral("*.hxx"), QStringLiteral("*.inl"),
        QStringLiteral("*.ipp"), QStringLiteral("*.m"), QStringLiteral("*.mm"),
        QStringLiteral("*.cu"), QStringLiteral("*.cuh"),
        // JVM languages
        QStringLiteral("*.java"), QStringLiteral("*.kt"), QStringLiteral("*.kts"),
        QStringLiteral("*.scala"), QStringLiteral("*.groovy"), QStringLiteral("*.gradle"),
        // C# / Go / Rust / Swift
        QStringLiteral("*.cs"), QStringLiteral("*.go"), QStringLiteral("*.rs"),
        QStringLiteral("*.swift"),
        // Scripting
        QStringLiteral("*.py"), QStringLiteral("*.pyw"), QStringLiteral("*.rb"),
        QStringLiteral("*.pl"), QStringLiteral("*.pm"), QStringLiteral("*.php"),
        QStringLiteral("*.lua"), QStringLiteral("*.r"), QStringLiteral("*.R"),
        QStringLiteral("*.sh"), QStringLiteral("*.bash"), QStringLiteral("*.zsh"),
        QStringLiteral("*.ksh"),
        // Front-end (code files only; style sheets are not symbol material)
        QStringLiteral("*.js"), QStringLiteral("*.jsx"), QStringLiteral("*.ts"),
        QStringLiteral("*.tsx"), QStringLiteral("*.mjs"), QStringLiteral("*.cjs"),
        QStringLiteral("*.vue"),
        // Assembly
        QStringLiteral("*.s"), QStringLiteral("*.S"), QStringLiteral("*.asm")};
}

bool IndexBuilder::isSymbolIndexableFile(const QString &fileName)
{
    if (languageForFile(fileName) == Language::Unknown)
        return false;
    return QDir::match(symbolFilters(), QFileInfo(fileName).fileName());
}

bool IndexBuilder::isIndexableFile(const QString &fileName)
{
    return isSymbolIndexableFile(fileName);
}

bool IndexBuilder::isClangParseableFile(const QString &fileName)
{
    return languageForFile(fileName) == Language::Cxx;
}

// Decide whether the content is binary: read the first 8KB and treat any NUL byte or a control
// character ratio above 5% as binary
bool IndexBuilder::isBinaryFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false; // leave unopenable files to the later stages

    const QByteArray head = file.read(8192);
    if (head.isEmpty())
        return false;

    if (head.contains('\0'))
        return true;

    int control = 0;
    for (char ch : head) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte == '\t' || byte == '\n' || byte == '\r' || byte == '\f' || byte == '\v')
            continue;
        if (byte < 0x20 || byte == 0x7f)
            ++control;
    }
    return control * 100 > head.size() * 5; // more than 5% control characters
}

QString IndexBuilder::indexFileName()
{
    return QStringLiteral("handhammer.idx");
}

QString IndexBuilder::indexPathFor(const QString &rootDir)
{
    return QDir(rootDir).filePath(indexFileName());
}

void IndexBuilder::sortRecords(QVector<KeywordRecord> &records)
{
    std::sort(records.begin(), records.end(),
              [](const KeywordRecord &a, const KeywordRecord &b) {
                  const int byName = QString::compare(a.name, b.name, Qt::CaseInsensitive);
                  if (byName != 0)
                      return byName < 0;
                  const int byFile = QString::compare(a.file, b.file);
                  if (byFile != 0)
                      return byFile < 0;
                  return a.line < b.line;
              });
}

// Section markers of the index file:
//   #!dirs     indexed directories
//   #!stream  streaming record area (one F/R/E block per file, for live writes and resumption)
//   #!records full record area (name/kind/file/line)
//   #!files   file list
//   #!complete completion marker: missing means the last index run did not finish
//   #!full    full-directory index marker: written by build() after covering every file under rootDir
static const QLatin1String kDirsSection("#!dirs");
static const QLatin1String kStreamSection("#!stream");
static const QLatin1String kRecordsSection("#!records");
static const QLatin1String kFilesSection("#!files");
static const QLatin1String kStatSection("#!stat");
static const QLatin1String kCompleteMarker("#!complete");
static const QLatin1String kFullMarker("#!full");

// Version line of the index header; v5 is the current streaming format.
static const QLatin1String kIndexVersionPrefix("# handhammer index v");

namespace {

// Index file (the main index and the "add index" continuation file share one parser)
struct ParsedIndexFile {
    bool exists = false;
    bool complete = false; // the #!complete marker means complete; old v2 counts as complete
    bool full = false;     // the #!full marker denotes a full-directory index
    int version = 0;       // format version from the file header; 0 when unreadable
    QStringList dirs;
    QStringList files;
    QVector<KeywordRecord> records;
    QStringList completedFiles;
    qint64 validBytes = 0;
    QHash<QString, FileStat> stats; // the v5 #!stat section; empty for old indexes
};

// Field layout of record lines (the two sections differ but match from line onward):
//   stream  R\tname\tkind\tline\tendLine\tcontainer\tqualifier\tsignature
//   full    name\tkind\tfile\tline\tendLine\tcontainer\tqualifier\tsignature
// Older versions had only 4 fields, so the field count decides how to read them.
void fillRecordFields(const QStringList &fields, int nameIndex, int kindIndex,
                      KeywordRecord *record)
{
    record->name = fields.at(nameIndex);
    record->kind = fields.at(kindIndex);
    record->line = fields.at(3).toInt();
    if (fields.size() >= 8) {
        record->endLine = fields.at(4).toInt();
        record->container = fields.at(5);
        record->qualifier = fields.at(6);
        record->signature = fields.at(7);
    }
}

// Replace characters that would break the line structure with spaces on write; signatures may
// contain newlines, so they must be sanitized
QString sanitizeField(const QString &value)
{
    QString text = value;
    text.replace(QLatin1Char('\t'), QLatin1Char(' '));
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return text;
}

void appendRecordLine(QByteArray *block, const KeywordRecord &record)
{
    block->append(record.name.toUtf8());
    block->append('\t');
    block->append(record.kind.toUtf8());
    block->append('\t');
    block->append(QByteArray::number(record.line));
    block->append('\t');
    block->append(QByteArray::number(record.endLine));
    block->append('\t');
    block->append(sanitizeField(record.container).toUtf8());
    block->append('\t');
    block->append(sanitizeField(record.qualifier).toUtf8());
    block->append('\t');
    block->append(sanitizeField(record.signature).toUtf8());
}

ParsedIndexFile parseIndexFile(const QString &path, QString *error)
{
    ParsedIndexFile parsed;

    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QCoreApplication::translate("IndexBuilder","Cannot read index file: ") + path;
        return parsed;
    }
    parsed.exists = true;

    // Read everything once and split by bytes: both the line content and the byte position of the
    // "last complete file block" are needed, so an interrupted write can truncate to that point and
    // continue.
    const QByteArray data = in.readAll();
    in.close();

    bool legacyComplete = false; // v2 and earlier lack the marker but were always written whole
    bool sawCompleteMarker = false;

    enum Section { Records, Stream, Files, Dirs, Stat };
    Section section = Records;

    QString blockFile;
    QVector<KeywordRecord> blockRecords;
    bool inBlock = false;

    int pos = 0;
    while (pos < data.size()) {
        const int newline = data.indexOf('\n', pos);
        if (newline < 0)
            break; // drop a trailing incomplete line (fragment left by a hard kill)
        const qint64 lineEnd = newline + 1;

        QString line = QString::fromUtf8(data.mid(pos, newline - pos));
        pos = newline + 1;
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);

        if (line.isEmpty())
            continue;

        if (line.startsWith(QLatin1Char('#'))) {
            if (line == kDirsSection) {
                section = Dirs;
            } else if (line == kFilesSection) {
                section = Files;
            } else if (line == kStatSection) {
                section = Stat;
            } else if (line == kRecordsSection) {
                section = Records;
            } else if (line == kStreamSection) {
                section = Stream;
            } else if (line == kCompleteMarker) {
                sawCompleteMarker = true;
            } else if (line == kFullMarker) {
                parsed.full = true;
            } else if (line.startsWith(kIndexVersionPrefix)) {
                // Record the format version: since v4 record lines carry enriched fields, and older
                // versions are read degraded by field count
                const QString digits = line.mid(kIndexVersionPrefix.size());
                QString number;
                for (const QChar ch : digits) {
                    if (!ch.isDigit())
                        break;
                    number += ch;
                }
                parsed.version = number.toInt();
                // Since v3 the file ends with a #!complete marker; only earlier formats lack it.
                // The v5 streaming header also starts with the version prefix, so it cannot be
                // used to judge completeness.
                legacyComplete = parsed.version <= 2;
            }
            continue;
        }

        if (section == Dirs) {
            parsed.dirs.append(line);
            continue;
        }
        if (section == Files) {
            parsed.files.append(line);
            continue;
        }
        if (section == Stat) {
            // mtimeMs\tsize\trelative path
            const QStringList fields = line.split(QLatin1Char('\t'));
            if (fields.size() >= 3) {
                FileStat stat;
                stat.mtimeMs = fields.at(0).toLongLong();
                stat.size = fields.at(1).toLongLong();
                parsed.stats.insert(fields.at(2), stat);
            }
            continue;
        }
        if (section == Stream) {
            if (line.startsWith(QLatin1String("F\t"))) {
                // A new file block starts; if the previous one had no matching E line (half
                // written), drop it
                blockFile = line.mid(2);
                blockRecords.clear();
                inBlock = true;
            } else if (line.startsWith(QLatin1String("R\t"))) {
                if (!inBlock)
                    continue;
                const QStringList fields = line.split(QLatin1Char('\t'));
                if (fields.size() < 4)
                    continue;

                KeywordRecord record;
                record.file = blockFile;
                fillRecordFields(fields, 1, 2, &record);
                blockRecords.append(record);
            } else if (line.startsWith(QLatin1String("E\t"))) {
                if (inBlock && line.mid(2) == blockFile) {
                    parsed.records += blockRecords;
                    parsed.completedFiles.append(blockFile);
                    parsed.validBytes = lineEnd;
                }
                blockFile.clear();
                blockRecords.clear();
                inBlock = false;
            }
            continue;
        }

        // Record area of a full index: name\tkind\tfile\tline[+\tendLine\tcontainer\tqualifier\tsignature]
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 4)
            continue;

        KeywordRecord record;
        record.file = fields.at(2);
        fillRecordFields(fields, 0, 1, &record);
        parsed.records.append(record);
    }

    parsed.complete = legacyComplete || sawCompleteMarker;
    return parsed;
}

KeywordRecord keywordRecordOf(const ClangSymbol &symbol, const QString &relativePath)
{
    KeywordRecord record;
    record.name = symbol.name;
    record.kind = symbol.kind;
    record.file = relativePath;
    record.line = static_cast<int>(symbol.line);
    record.endLine = static_cast<int>(symbol.endLine);
    record.container = symbol.container;
    record.qualifier = symbol.qualifier;
    record.signature = symbol.signature;
    return record;
}

// Write one file's symbols as an F/R/E block and flush immediately; keep only one symbol per
// kind at a given position (typedef may produce duplicate cursors). Returns false on write failure.
bool writeFileBlock(QFile &out, const QString &relativePath,
                    const QVector<ClangSymbol> &symbols, QVector<KeywordRecord> &records)
{
    QByteArray block;
    block += "F\t";
    block += relativePath.toUtf8();
    block += '\n';

    QSet<QString> fileSeen;
    for (const ClangSymbol &symbol : symbols) {
        const QString key =
            QStringLiteral("%1|%2|%3").arg(symbol.name, symbol.kind).arg(symbol.line);
        if (fileSeen.contains(key))
            continue;
        fileSeen.insert(key);

        const KeywordRecord record = keywordRecordOf(symbol, relativePath);
        records.append(record);
        block += "R\t";
        appendRecordLine(&block, record);
        block += '\n';
    }
    block += "E\t";
    block += relativePath.toUtf8();
    block += '\n';

    if (out.write(block) != block.size())
        return false;
    return out.flush();
}

// Each worker thread owns its own ClangIndex: CXIndex does not support concurrent parsing across
// threads, but different CXIndex instances can work in parallel on different threads.
ClangIndex &threadLocalClangIndex()
{
    thread_local ClangIndex index;
    return index;
}

// Parse a batch of files in parallel; the result pairs one-to-one with relativeFiles, in order.
// The caller owns the pool and reuses the same threads across batches, avoiding thread churn.
QVector<QVector<ClangSymbol>> parseSymbolsParallel(const QDir &root,
                                                   const QStringList &relativeFiles,
                                                   const QStringList &includeDirs,
                                                   QThreadPool &pool)
{
    QVector<QVector<ClangSymbol>> parsed(relativeFiles.size());
    QVector<QFuture<void>> futures;
    futures.reserve(relativeFiles.size());
    for (int i = 0; i < relativeFiles.size(); ++i) {
        const QString path = root.absoluteFilePath(relativeFiles.at(i));
        futures.append(QtConcurrent::run(&pool, [&parsed, &includeDirs, path, i]() {
            parsed[i] = collectSymbols(path, &threadLocalClangIndex(), includeDirs, nullptr);
        }));
    }
    for (QFuture<void> &future : futures)
        future.waitForFinished();
    return parsed;
}

} // namespace

int IndexBuilder::indexThreadCount()
{
    bool ok = false;
    const int override = qEnvironmentVariableIntValue("HANDHAMMER_INDEX_THREADS", &ok);
    if (ok && override > 0)
        return qBound(1, override, 32);
    return qBound(1, QThread::idealThreadCount(), 8);
}

DirectoryIndexResult IndexBuilder::build(const QString &rootDir, const ProgressFn &progress,
                                         CancelFlag *cancel, bool resume)
{
    DirectoryIndexResult result;
    result.indexPath = indexPathFor(rootDir);

    QElapsedTimer timer;
    timer.start();

    const QDir root(rootDir);

    // Collect text files (Java/Python/Markdown/XML, etc.), skipping hidden and build directories
    QStringList files = scanTextFiles(root, rootDir);
    files.sort();
    result.fileCount = files.size();

    // Record the list of files participating in the index (used by the file list on the right)
    QStringList relativeFiles;
    relativeFiles.reserve(files.size());
    for (const QString &path : files)
        relativeFiles.append(root.relativeFilePath(path));
    result.files = relativeFiles;

    // Probe include directories so `#include "xxx/yyy.h"` resolves
    const QStringList includeDirs = collectIncludeDirs(root, files);
    result.includeDirs = includeDirs;

    // Read the old index: keep the recorded "indexed directories" markers; on resume, also bring
    // back records for already completed files
    const ProjectIndex previous = readProjectIndex(rootDir);
    result.indexedDirs = previous.indexedDirs;

    QSet<QString> currentFiles;
    currentFiles.reserve(relativeFiles.size());
    for (const QString &file : relativeFiles)
        currentFiles.insert(file);

    QVector<KeywordRecord> records;
    QSet<QString> completed;
    qint64 appendOffset = 0;
    // Old formats (v3 and earlier) lack the enriched fields, so continuing would produce a mixed
    // index; rebuilding is more consistent
    const bool canResume = resume && previous.exists && !previous.complete
                           && previous.validBytes > 0 && previous.version >= 4;
    if (canResume) {
        // Only keep files still present in this scan; old records for deleted files are dropped
        for (const KeywordRecord &record : previous.records) {
            if (currentFiles.contains(record.file))
                records.append(record);
        }
        for (const QString &file : previous.completedFiles) {
            if (currentFiles.contains(file))
                completed.insert(file);
        }
        appendOffset = previous.validBytes;
    }

    QFile out(result.indexPath);
    if (canResume) {
        if (!out.open(QIODevice::ReadWrite)) {
            result.error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ")
                           + result.indexPath;
            return result;
        }
        // Drop the half-written file block from the interrupted run and append after the last
        // complete block
        if (!out.resize(appendOffset) || !out.seek(appendOffset)) {
            result.error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ")
                           + result.indexPath;
            out.close();
            return result;
        }
    } else {
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            result.error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ")
                           + result.indexPath;
            return result;
        }

        // Streaming index: header + indexed directories + record area, then one F/R/E block per
        // completed file. Without the trailing completion marker the file counts as an "unfinished
        // index" that the next open can continue.
        QString head = QStringLiteral("# handhammer index v5, streaming=1, dirs=%1\n")
                           .arg(result.indexedDirs.size());
        head += kDirsSection;
        head += QLatin1Char('\n');
        for (const QString &dir : result.indexedDirs)
            head += dir + QLatin1Char('\n');
        head += kStreamSection;
        head += QLatin1Char('\n');

        const QByteArray headBytes = head.toUtf8();
        if (out.write(headBytes) != headBytes.size()) {
            result.error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ")
                           + result.indexPath;
            out.close();
            return result;
        }
        out.flush();
    }

    // Progress counts parseable files; on resume, already completed files count first
    int total = 0;
    for (const QString &relativePath : relativeFiles) {
        if (isIndexableFile(relativePath))
            ++total;
    }
    int done = 0;
    QStringList pending;
    pending.reserve(relativeFiles.size());
    for (const QString &relativePath : relativeFiles) {
        if (!isIndexableFile(relativePath))
            continue;
        if (completed.contains(relativePath)) {
            ++done;
            continue;
        }
        pending.append(relativePath);
    }
    if (progress)
        progress(done, total);

    const int threads = indexThreadCount();
    QThreadPool pool;
    if (threads > 1)
        pool.setMaxThreadCount(threads);
    // Re-parsing one file does not justify a thread pool: stay serial, avoiding thread creation cost
    const bool useParallel = threads > 1 && pending.size() > 1;

    bool canceled = false;
    bool writeFailed = false;

    if (!useParallel) {
        // Single-instance fallback: one CXIndex at a time, keeping the original serial semantics
        ClangIndex serialClang;
        for (const QString &relativePath : std::as_const(pending)) {
            if (cancel && cancel->isCanceled()) {
                canceled = true;
                break;
            }
            const QVector<ClangSymbol> symbols = collectSymbols(
                root.absoluteFilePath(relativePath), &serialClang, includeDirs, nullptr);
            if (!writeFileBlock(out, relativePath, symbols, records)) {
                writeFailed = true;
                break;
            }
            ++done;
            if (progress)
                progress(done, total);
        }
    } else {
        // Parallel parsing but writing in original order: file blocks are still written one by one,
        // so resume semantics stay unchanged
        const int batchSize = qMax(threads * 2, 8);
        for (int start = 0; start < pending.size(); start += batchSize) {
            if (cancel && cancel->isCanceled()) {
                canceled = true;
                break;
            }
            const QStringList chunk = pending.mid(start, batchSize);
            const QVector<QVector<ClangSymbol>> parsed =
                parseSymbolsParallel(root, chunk, includeDirs, pool);
            for (int i = 0; i < chunk.size(); ++i) {
                if (!writeFileBlock(out, chunk.at(i), parsed.at(i), records)) {
                    writeFailed = true;
                    break;
                }
                ++done;
                if (progress)
                    progress(done, total);
            }
            if (writeFailed)
                break;
        }
        pool.waitForDone();
    }

    if (writeFailed) {
        result.error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ")
                       + result.indexPath;
        out.close();
        result.records = records;
        return result;
    }

    result.records = records;
    sortRecords(result.records);
    result.symbolCount = result.records.size();
    result.canceled = canceled;

    if (canceled) {
        // On cancel, skip the file list and completion marker so the index stays "unfinished" and
        // the next open can continue
        out.flush();
        out.close();
        result.elapsedMs = timer.elapsed();
        return result;
    }

    // Everything parsed: append the file list, file baseline and completion marker
    QString tail = kFilesSection;
    tail += QLatin1Char('\n');
    for (const QString &file : relativeFiles)
        tail += file + QLatin1Char('\n');

    // v5: record each file's mtime/size so later runs can detect changes made outside the app
    tail += kStatSection;
    tail += QLatin1Char('\n');
    for (const QString &file : relativeFiles) {
        const QFileInfo info(root.absoluteFilePath(file));
        if (!info.exists())
            continue;
        const FileStat stat{info.lastModified().toMSecsSinceEpoch(), info.size()};
        result.fileStats.insert(file, stat);
        tail += QString::number(stat.mtimeMs);
        tail += QLatin1Char('\t');
        tail += QString::number(stat.size);
        tail += QLatin1Char('\t');
        tail += file;
        tail += QLatin1Char('\n');
    }

    tail += kCompleteMarker;
    tail += QLatin1Char('\n');
    // Reaching here means the whole rootDir tree was parsed, so mark it as a full-directory index
    tail += kFullMarker;
    tail += QLatin1Char('\n');

    const QByteArray tailBytes = tail.toUtf8();
    if (out.write(tailBytes) != tailBytes.size() || !out.flush()) {
        result.error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ")
                       + result.indexPath;
        out.close();
        return result;
    }
    out.close();

    result.elapsedMs = timer.elapsed();
    return result;
}

DirectoryIndexResult IndexBuilder::indexFilesToPending(const QString &rootDir,
                                                       const QStringList &relativeFiles,
                                                       const QStringList &includeDirs,
                                                       const QStringList &dirs,
                                                       const ProgressFn &progress,
                                                       CancelFlag *cancel, bool resume)
{
    DirectoryIndexResult result;
    result.indexPath = pendingIndexPathFor(rootDir);
    result.files = relativeFiles;
    result.indexedDirs = dirs;

    QElapsedTimer timer;
    timer.start();

    const QDir root(rootDir);

    QVector<KeywordRecord> records;
    QSet<QString> completed;
    qint64 appendOffset = 0;

    if (resume) {
        const ParsedIndexFile previous = parseIndexFile(result.indexPath, nullptr);
        if (previous.exists && !previous.complete && previous.validBytes > 0) {
            // Only accept completed records listed in this task's file list
            QSet<QString> current;
            current.reserve(relativeFiles.size());
            for (const QString &file : relativeFiles)
                current.insert(file);

            for (const KeywordRecord &record : previous.records) {
                if (current.contains(record.file))
                    records.append(record);
            }
            for (const QString &file : previous.completedFiles) {
                if (current.contains(file))
                    completed.insert(file);
            }
            appendOffset = previous.validBytes;
        }
    }

    QFile out(result.indexPath);
    if (appendOffset > 0) {
        if (!out.open(QIODevice::ReadWrite)) {
            result.error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ")
                           + result.indexPath;
            return result;
        }
        // Drop the half-written file block from the interrupted run and append after the last
        // complete block
        if (!out.resize(appendOffset) || !out.seek(appendOffset)) {
            result.error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ")
                           + result.indexPath;
            out.close();
            return result;
        }
    } else {
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            result.error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ")
                           + result.indexPath;
            return result;
        }

        // The task list is written in the file header, so a resume knows which files to process
        // without rescanning
        QString head = QStringLiteral("# handhammer pending v1, dirs=%1, files=%2\n")
                           .arg(dirs.size())
                           .arg(relativeFiles.size());
        head += kDirsSection;
        head += QLatin1Char('\n');
        for (const QString &dir : dirs)
            head += dir + QLatin1Char('\n');
        head += kFilesSection;
        head += QLatin1Char('\n');
        for (const QString &file : relativeFiles)
            head += file + QLatin1Char('\n');
        head += kStreamSection;
        head += QLatin1Char('\n');

        const QByteArray headBytes = head.toUtf8();
        if (out.write(headBytes) != headBytes.size()) {
            result.error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ")
                           + result.indexPath;
            out.close();
            return result;
        }
        out.flush();
    }

    int total = 0;
    for (const QString &relativePath : relativeFiles) {
        if (isIndexableFile(relativePath))
            ++total;
    }
    int done = 0;
    QStringList pending;
    pending.reserve(relativeFiles.size());
    for (const QString &relativePath : relativeFiles) {
        if (!isIndexableFile(relativePath))
            continue;
        if (completed.contains(relativePath)) {
            ++done;
            continue;
        }
        pending.append(relativePath);
    }
    if (progress)
        progress(done, total);

    const int threads = indexThreadCount();
    QThreadPool pool;
    if (threads > 1)
        pool.setMaxThreadCount(threads);
    // Re-parsing one file does not justify a thread pool: stay serial, avoiding thread creation cost
    const bool useParallel = threads > 1 && pending.size() > 1;

    bool canceled = false;
    bool writeFailed = false;

    if (!useParallel) {
        // Single-instance fallback: one CXIndex at a time, keeping the original serial semantics
        ClangIndex serialClang;
        for (const QString &relativePath : std::as_const(pending)) {
            if (cancel && cancel->isCanceled()) {
                canceled = true;
                break;
            }
            const QVector<ClangSymbol> symbols = collectSymbols(
                root.absoluteFilePath(relativePath), &serialClang, includeDirs, nullptr);
            if (!writeFileBlock(out, relativePath, symbols, records)) {
                writeFailed = true;
                break;
            }
            ++done;
            if (progress)
                progress(done, total);
        }
    } else {
        // Parallel parsing but writing in original order: file blocks are still written one by one,
        // so resume semantics stay unchanged
        const int batchSize = qMax(threads * 2, 8);
        for (int start = 0; start < pending.size(); start += batchSize) {
            if (cancel && cancel->isCanceled()) {
                canceled = true;
                break;
            }
            const QStringList chunk = pending.mid(start, batchSize);
            const QVector<QVector<ClangSymbol>> parsed =
                parseSymbolsParallel(root, chunk, includeDirs, pool);
            for (int i = 0; i < chunk.size(); ++i) {
                if (!writeFileBlock(out, chunk.at(i), parsed.at(i), records)) {
                    writeFailed = true;
                    break;
                }
                ++done;
                if (progress)
                    progress(done, total);
            }
            if (writeFailed)
                break;
        }
        pool.waitForDone();
    }

    if (writeFailed) {
        result.error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ")
                       + result.indexPath;
        out.close();
        result.records = records;
        return result;
    }

    result.records = records;
    sortRecords(result.records);
    result.symbolCount = result.records.size();
    result.canceled = canceled;

    if (canceled) {
        // On cancel, skip the completion marker so the continuation file stays "unfinished" and the
        // next open can continue
        out.flush();
        out.close();
        result.elapsedMs = timer.elapsed();
        return result;
    }

    const QByteArray doneMarker = QStringLiteral("#!complete\n").toUtf8();
    if (out.write(doneMarker) != doneMarker.size() || !out.flush()) {
        result.error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ")
                       + result.indexPath;
        out.close();
        return result;
    }
    out.close();

    result.elapsedMs = timer.elapsed();
    return result;
}

QStringList IndexBuilder::sourceFilesUnder(const QString &rootDir, const QString &subDir,
                                           ProgressCounter *counter, CancelFlag *cancel)
{
    const QDir root(rootDir);
    if (counter) {
        // No pre-count: on large directories an extra full-tree walk (about 6 s / 3.7M nodes) costs
        // far more than the "unknown total" impression. total stays -1 and the UI shows the scanned
        // count as "scanning file N" (「正在扫描文件 N」).
        counter->total.storeRelease(-1);
        counter->done.storeRelease(0);
    }

    QStringList result;
    const QStringList files = scanTextFiles(root, subDir, counter, cancel);
    result.reserve(files.size());
    for (const QString &path : files)
        result.append(root.relativeFilePath(path));
    result.sort();
    return result;
}

// Single-pass scan when opening a directory: one traversal yields both the file list and the
// include directories.
// Unlike sourceFilesUnder it reads no file content - reading the first 8KB of every file would be
// tens of GB on large directories, so the binary check is left to the actual index parsing step.
IndexBuilder::ProjectScan IndexBuilder::scanProject(const QString &rootDir, bool collectFiles,
                                                    ProgressCounter *counter, CancelFlag *cancel)
{
    ProjectScan scan;
    const QDir root(rootDir);
    if (counter) {
        counter->total.storeRelease(-1);
        counter->done.storeRelease(0);
    }

    QStringList absoluteFiles;
    QSet<QString> headerDirs;
    scanDirTree(root, rootDir, /*probeBinary=*/false,
                collectFiles ? &absoluteFiles : nullptr, &headerDirs, counter, cancel);

    scan.includeDirs = includeDirsFromSet(root, headerDirs);
    if (collectFiles) {
        scan.files.reserve(absoluteFiles.size());
        for (const QString &path : absoluteFiles)
            scan.files.append(root.relativeFilePath(path));
        scan.files.sort();
    }
    return scan;
}

void IndexBuilder::resetScanStats()
{
    ScanCounters &counters = scanCounters();
    counters.dirsVisited.storeRelease(0);
    counters.filesMatched.storeRelease(0);
    counters.binaryProbes.storeRelease(0);
    counters.probeBytes.storeRelease(0);
}

IndexBuilder::ScanStats IndexBuilder::scanStats()
{
    const ScanCounters &counters = scanCounters();
    ScanStats stats;
    stats.dirsVisited = counters.dirsVisited.loadAcquire();
    stats.filesMatched = counters.filesMatched.loadAcquire();
    stats.binaryProbes = counters.binaryProbes.loadAcquire();
    stats.probeBytes = counters.probeBytes.loadAcquire();
    return stats;
}

QStringList IndexBuilder::detectIncludeDirs(const QString &rootDir, CancelFlag *cancel)
{
    const QDir root(rootDir);
    // Collect only header directory hints, without building a full file list: this avoids
    // allocating and sorting hundreds of thousands of absolute path strings
    QSet<QString> headerDirs;
    scanDirTree(root, rootDir, /*probeBinary=*/false, nullptr, &headerDirs, nullptr, cancel);
    return includeDirsFromSet(root, headerDirs);
}

QVector<KeywordRecord> IndexBuilder::indexFiles(const QString &rootDir,
                                                const QStringList &relativeFiles,
                                                const QStringList &includeDirs,
                                                const ProgressFn &progress, CancelFlag *cancel)
{
    const QDir root(rootDir);
    QVector<KeywordRecord> records;
    QSet<QString> seen;

    // Every language with highlighting support gets parsed, so progress counts parseable files
    int total = 0;
    for (const QString &relativePath : relativeFiles) {
        if (isIndexableFile(relativePath))
            ++total;
    }
    int done = 0;
    if (progress)
        progress(done, total);

    QStringList pending;
    pending.reserve(relativeFiles.size());
    for (const QString &relativePath : relativeFiles) {
        if (isIndexableFile(relativePath))
            pending.append(relativePath);
    }

    const auto appendSymbols = [&records, &seen](const QString &relativePath,
                                                 const QVector<ClangSymbol> &symbols) {
        for (const ClangSymbol &symbol : symbols) {
            // Keep only one symbol per kind and position (typedef may produce duplicate cursors)
            const QString key = QStringLiteral("%1|%2|%3|%4")
                                    .arg(symbol.name, symbol.kind)
                                    .arg(relativePath)
                                    .arg(symbol.line);
            if (seen.contains(key))
                continue;
            seen.insert(key);

            KeywordRecord record;
            record.name = symbol.name;
            record.kind = symbol.kind;
            record.file = relativePath;
            record.line = static_cast<int>(symbol.line);
            records.append(record);
        }
    };

    const int threads = indexThreadCount();
    QThreadPool pool;
    if (threads > 1)
        pool.setMaxThreadCount(threads);
    // Re-parsing one file does not justify a thread pool: stay serial, avoiding thread creation cost
    const bool useParallel = threads > 1 && pending.size() > 1;

    if (!useParallel) {
        ClangIndex serialClang;
        for (const QString &relativePath : std::as_const(pending)) {
            if (cancel && cancel->isCanceled())
                break;
            const QVector<ClangSymbol> symbols = collectSymbols(
                root.absoluteFilePath(relativePath), &serialClang, includeDirs, nullptr);
            appendSymbols(relativePath, symbols);
            if (progress)
                progress(++done, total);
        }
    } else {
        const int batchSize = qMax(threads * 2, 8);
        for (int start = 0; start < pending.size(); start += batchSize) {
            if (cancel && cancel->isCanceled())
                break;
            const QStringList chunk = pending.mid(start, batchSize);
            const QVector<QVector<ClangSymbol>> parsed =
                parseSymbolsParallel(root, chunk, includeDirs, pool);
            for (int i = 0; i < chunk.size(); ++i) {
                appendSymbols(chunk.at(i), parsed.at(i));
                if (progress)
                    progress(++done, total);
            }
        }
        pool.waitForDone();
    }

    sortRecords(records);
    return records;
}

QVector<KeywordRecord> IndexBuilder::indexOneFile(const QString &rootDir,
                                                  const QString &relativeFile,
                                                  const QStringList &includeDirs, QString *error)
{
    const QDir root(rootDir);
    const QString path = QFileInfo(relativeFile).isAbsolute()
                             ? relativeFile
                             : root.absoluteFilePath(relativeFile);

    // Files whose content is actually binary (e.g. an encrypted .h) are not parsed, so garbage is
    // not taken for symbols
    if (isBinaryFile(path))
        return {};

    const QVector<ClangSymbol> symbols = collectSymbols(path, nullptr, includeDirs, error);

    QVector<KeywordRecord> records;
    records.reserve(symbols.size());
    QSet<QString> seen;
    for (const ClangSymbol &symbol : symbols) {
        const QString key =
            QStringLiteral("%1|%2|%3").arg(symbol.name, symbol.kind).arg(symbol.line);
        if (seen.contains(key))
            continue;
        seen.insert(key);

        KeywordRecord record;
        record.name = symbol.name;
        record.kind = symbol.kind;
        record.file = relativeFile;
        record.line = static_cast<int>(symbol.line);
        records.append(record);
    }

    sortRecords(records);
    return records;
}

ProjectIndex IndexBuilder::readProjectIndex(const QString &rootDir, QString *error)
{
    const ParsedIndexFile parsed = parseIndexFile(indexPathFor(rootDir), error);

    ProjectIndex index;
    index.exists = parsed.exists;
    index.complete = parsed.exists ? parsed.complete : true;
    // Old index files have no #!full marker: with no separate "add index" subdirectory and more
    // than one file in the list, treat it as a full-directory index
    index.full = parsed.full
                 || (parsed.complete && parsed.dirs.isEmpty() && parsed.files.size() > 1);
    index.indexedDirs = parsed.dirs;
    index.files = parsed.files;
    index.records = parsed.records;
    index.completedFiles = parsed.completedFiles;
    index.validBytes = parsed.validBytes;
    index.fileStats = parsed.stats;
    return index;
}

QHash<QString, FileStat> IndexBuilder::captureFileStats(const QString &rootDir,
                                                        const QStringList &relativeFiles)
{
    QHash<QString, FileStat> stats;
    stats.reserve(relativeFiles.size());
    const QDir root(rootDir);
    for (const QString &file : relativeFiles) {
        const QFileInfo info(root.absoluteFilePath(file));
        if (!info.exists())
            continue;
        stats.insert(file, {info.lastModified().toMSecsSinceEpoch(), info.size()});
    }
    return stats;
}

IndexChanges IndexBuilder::detectChanges(const QString &rootDir, const QStringList &relativeFiles,
                                         const QHash<QString, FileStat> &stats,
                                         const QStringList &onlyDirs, CancelFlag *cancel)
{
    IndexChanges changes;
    if (relativeFiles.isEmpty())
        return changes;
    if (stats.isEmpty()) {
        changes.baselineMissing = true;
        return changes;
    }

    const QDir root(rootDir);
    for (const QString &file : relativeFiles) {
        if (cancel && cancel->isCanceled())
            break;
        if (!onlyDirs.isEmpty()) {
            bool under = false;
            for (const QString &dir : onlyDirs) {
                if (dir.isEmpty() || file == dir
                    || file.startsWith(dir + QLatin1Char('/'))) {
                    under = true;
                    break;
                }
            }
            if (!under)
                continue;
        }

        const auto it = stats.constFind(file);
        if (it == stats.constEnd())
            continue; // no baseline for this file (old index or newly added), cannot tell

        const QFileInfo info(root.absoluteFilePath(file));
        if (!info.exists()) {
            changes.deleted.append(file);
            continue;
        }
        if (info.size() != it.value().size
            || info.lastModified().toMSecsSinceEpoch() != it.value().mtimeMs) {
            changes.modified.append(file);
        }
    }
    return changes;
}

QStringList IndexBuilder::findNewFiles(const QString &rootDir, const QStringList &knownFiles,
                                       const QStringList &dirs, CancelFlag *cancel)
{
    const QDir root(rootDir);
    QSet<QString> known;
    known.reserve(knownFiles.size());
    for (const QString &file : knownFiles)
        known.insert(file);

    QStringList scanned;
    if (dirs.isEmpty()) {
        scanned = sourceFilesUnder(rootDir, rootDir, nullptr, cancel);
    } else {
        QSet<QString> seen;
        for (const QString &dir : dirs) {
            const QString subDir = dir.isEmpty() ? rootDir : root.absoluteFilePath(dir);
            const QStringList files = sourceFilesUnder(rootDir, subDir, nullptr, cancel);
            for (const QString &file : files) {
                if (seen.contains(file))
                    continue;
                seen.insert(file);
                scanned.append(file);
            }
        }
        scanned.sort();
    }

    QStringList added;
    for (const QString &file : scanned) {
        if (!known.contains(file))
            added.append(file);
    }
    return added;
}

QString IndexBuilder::pendingIndexPathFor(const QString &rootDir)
{
    return QDir(rootDir).filePath(QStringLiteral("handhammer.idx.pending"));
}

PendingIndex IndexBuilder::readPendingIndex(const QString &rootDir, QString *error)
{
    const ParsedIndexFile parsed = parseIndexFile(pendingIndexPathFor(rootDir), error);

    PendingIndex pending;
    pending.exists = parsed.exists;
    pending.complete = parsed.exists ? parsed.complete : false;
    pending.dirs = parsed.dirs;
    pending.files = parsed.files;
    pending.records = parsed.records;
    pending.completedFiles = parsed.completedFiles;
    pending.validBytes = parsed.validBytes;
    return pending;
}

bool IndexBuilder::removePendingIndex(const QString &rootDir)
{
    return QFile::remove(pendingIndexPathFor(rootDir));
}

bool IndexBuilder::writeProjectIndex(const QString &rootDir, const ProjectIndex &index,
                                    QString *error)
{
    const QString indexPath = indexPathFor(rootDir);

    // Write to a temporary file and replace atomically: even a hard kill mid-write leaves no
    // half-written full index
    QSaveFile out(indexPath);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QCoreApplication::translate("IndexBuilder","Cannot write index file: ") + indexPath;
        return false;
    }

    QTextStream stream(&out);
    stream.setEncoding(QStringConverter::Utf8);
    stream << "# handhammer index v5, records=" << index.records.size()
           << ", files=" << index.files.size()
           << ", dirs=" << index.indexedDirs.size() << '\n';
    stream << kRecordsSection << '\n';
    stream << "# name\tkind\tfile\tline\tendLine\tcontainer\tqualifier\tsignature\n";
    for (const KeywordRecord &record : index.records)
        stream << sanitizeField(record.name) << '\t' << sanitizeField(record.kind) << '\t'
               << sanitizeField(record.file) << '\t' << record.line << '\t' << record.endLine
               << '\t' << sanitizeField(record.container) << '\t'
               << sanitizeField(record.qualifier) << '\t' << sanitizeField(record.signature)
               << '\n';
    stream << kFilesSection << '\n';
    for (const QString &file : index.files)
        stream << file << '\n';
    stream << kStatSection << '\n';
    for (const QString &file : index.files) {
        const auto it = index.fileStats.constFind(file);
        if (it == index.fileStats.constEnd())
            continue;
        stream << it.value().mtimeMs << '\t' << it.value().size << '\t'
               << sanitizeField(file) << '\n';
    }
    stream << kDirsSection << '\n';
    for (const QString &dir : index.indexedDirs)
        stream << dir << '\n';
    stream << kCompleteMarker << '\n';
    if (index.full)
        stream << kFullMarker << '\n';
    stream.flush();

    if (stream.status() != QTextStream::Ok || !out.commit()) {
        if (error)
            *error = QCoreApplication::translate("IndexBuilder","Failed to write index file: ") + indexPath;
        return false;
    }
    return true;
}

QVector<SearchHit> IndexBuilder::searchText(const QString &rootDir,
                                            const QStringList &relativeFiles, const QString &text,
                                            const SearchOptions &options, CancelFlag *cancel,
                                            const QHash<QString, QString> *overlay)
{
    QVector<SearchHit> hits;
    if (text.isEmpty() || options.limit <= 0)
        return hits;

    // Prefer FTS5: usable for literals and non-regex searches; on failure (no driver, write
    // failure, short string) fall back to scanning.
    if (TextSearchIndex::search(rootDir, relativeFiles, text, options, cancel, overlay, &hits))
        return hits;

    // In regex mode the pattern is used as is; otherwise escape it as a literal and wrap it in \b
    // for whole-word matching
    QString patternText = options.regex ? text : QRegularExpression::escape(text);
    if (!options.regex && options.wholeWord)
        patternText = QStringLiteral("\\b%1\\b").arg(patternText);

    QRegularExpression::PatternOptions patternOptions = QRegularExpression::NoPatternOption;
    if (!options.caseSensitive)
        patternOptions |= QRegularExpression::CaseInsensitiveOption;
    const QRegularExpression pattern(patternText, patternOptions);
    if (!pattern.isValid())
        return hits; // invalid regexes are checked by the caller; here we only avoid crashing

    const int contextLines = qBound(0, options.contextLines, 10);

    const QDir root(rootDir);
    int scanned = 0;
    for (const QString &relative : relativeFiles) {
        // Check the cancel flag every 32 files, so closing the window need not wait for a whole batch
        if (cancel && (++scanned % 32) == 0 && cancel->isCanceled())
            return hits;
        // Staged content wins: edits the model just wrote are searchable before the patch is applied
        bool haveStaged = false;
        QString content;
        if (overlay) {
            const auto staged = overlay->constFind(relative);
            if (staged != overlay->constEnd()) {
                content = staged.value();
                haveStaged = true;
            }
        }
        if (!haveStaged) {
            QFile file(root.absoluteFilePath(relative));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            content = QString::fromUtf8(file.readAll());
            file.close();
        }

        const QStringList lines = content.split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size(); ++i) {
            if (!lines.at(i).contains(pattern))
                continue;

            SearchHit hit;
            hit.file = relative;
            hit.line = i + 1;
            hit.text = lines.at(i).trimmed();
            if (contextLines > 0) {
                for (int j = qMax(0, i - contextLines); j < i; ++j)
                    hit.before.append(lines.at(j).left(300));
                for (int j = i + 1; j <= i + contextLines && j < lines.size(); ++j)
                    hit.after.append(lines.at(j).left(300));
            }
            hits.append(hit);

            if (hits.size() >= options.limit)
                return hits;
        }
    }
    return hits;
}

QVector<SearchHit> IndexBuilder::searchWord(const QString &rootDir, const QStringList &relativeFiles,
                                            const QString &word, int limit, CancelFlag *cancel)
{
    SearchOptions options;
    options.wholeWord = true;
    options.caseSensitive = false;
    options.limit = limit;
    return searchText(rootDir, relativeFiles, word, options, cancel);
}
