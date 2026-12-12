// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef INDEXBUILDER_H
#define INDEXBUILDER_H

#include <QAtomicInt>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

// One keyword record (one line in the index file)
struct KeywordRecord {
    QString name;
    QString kind;
    QString file; // path relative to rootDir
    int line = 0;
    // Extra fields added in v4; empty when an older index file is read
    int endLine = 0;        // declaration end line
    QString container;      // enclosing namespace/class ("ns::Foo")
    QString qualifier;      // qualifiers such as static/const/virtual
    QString signature;      // type/function signature
};

// File baseline recorded at index time (mtime in ms + size), for detecting changes made outside the app
struct FileStat {
    qint64 mtimeMs = 0;
    qint64 size = -1;
};

// Result of building a directory index
struct DirectoryIndexResult {
    int fileCount = 0;               // source files scanned
    int symbolCount = 0;             // keyword entries indexed
    qint64 elapsedMs = 0;            // build time in milliseconds
    QString indexPath;               // index file path
    QString error;                   // failure reason, empty means success
    bool canceled = false;           // cancelled (files already done are on disk, so the task can resume)
    QStringList includeDirs;         // auto-detected header include dirs (reused for single-file reparse)
    QStringList files;               // source files in the index (relative to rootDir)
    QStringList indexedDirs;         // subdirs the user explicitly 「添加索引」 (relative to rootDir)
    QVector<KeywordRecord> records;  // keywords produced (sorted by name)
    QHash<QString, FileStat> fileStats; // mtime/size baseline per file (since v5)
};

// Project index persisted to disk: keywords + file list + indexed directories
struct ProjectIndex {
    QVector<KeywordRecord> records;  // keywords (sorted by name)
    QStringList files;               // text files in the index (relative to rootDir)
    QStringList indexedDirs;         // subdirectories already 「添加索引」 (relative to rootDir)
    bool exists = false;             // whether the index file exists
    bool complete = true;            // complete index? an incomplete one can be resumed
    bool full = false;               // built from a whole-directory index (covers all files under rootDir)
    QStringList completedFiles;      // files fully written in an incomplete index (relative to rootDir)
    qint64 validBytes = 0;           // offset in an incomplete index that is safe to append to
    int version = 0;                 // index file format version (2/3/4/5; 0 means no version header read)
    QHash<QString, FileStat> fileStats; // mtime/size baseline per indexed file (since v5; empty for old indexes)
};

// Result of the index freshness check
struct IndexChanges {
    QStringList added;      // new files (relative to rootDir; filled by a separate findNewFiles scan)
    QStringList modified;   // indexed files modified on disk (relative to rootDir)
    QStringList deleted;    // indexed files deleted on disk (relative to rootDir)
    bool baselineMissing = false; // the old index has no #!stat section, nothing to compare

    bool hasChanges() const
    {
        return !added.isEmpty() || !modified.isEmpty() || !deleted.isEmpty();
    }
    int count() const { return added.size() + modified.size() + deleted.size(); }
};

// Mid-flight state of an 「添加索引」 task: the target directories/file list and the files already
// done, so an interrupted task (window closed, process killed) can continue next time the directory
// is opened.
struct PendingIndex {
    bool exists = false;             // whether the resumable task file exists
    bool complete = true;            // whether the task finished parsing (just not merged into the main index)
    QStringList dirs;                // target directories (relative to rootDir)
    QStringList files;               // files this task has to process (relative to rootDir)
    QStringList completedFiles;      // files fully written (relative to rootDir)
    QVector<KeywordRecord> records;  // records of the completed files
    qint64 validBytes = 0;           // offset safe to append to (after the last complete file block)
};

// One full-text search hit
struct SearchHit {
    QString file;   // path relative to rootDir
    int line = 0;   // line number (1-based)
    QString text;   // matched line content (trimmed)
    // context around the hit line (filled when context_lines > 0), excluding the hit line itself
    QStringList before;
    QStringList after;
};

// Text search options
struct SearchOptions {
    bool caseSensitive = false; // match case
    bool wholeWord = false;     // match whole words only
    bool regex = false;         // treat text as a regex (wholeWord is ignored then)
    int contextLines = 0;       // lines of context around a hit (0 returns the hit line only)
    int limit = 2000;           // maximum number of hits
};

namespace IndexBuilder {

// Progress report: done is the number of files processed, total the overall count; total 0 means no
// estimate yet (e.g. still scanning directories). Work runs on a background thread, so callbacks
// must be thread-safe.
using ProgressFn = std::function<void(int done, int total)>;

// Thread-safe progress counters: written by the background task, polled by the UI on a timer
struct ProgressCounter {
    QAtomicInt done{0};
    QAtomicInt total{0};
};

// Cooperative cancel flag: the background index thread checks it once per file, so setting it on the
// UI side lets the task wrap up quickly instead of parsing the whole project.
struct CancelFlag {
    QAtomicInt flag{0};

    bool isCanceled() const { return flag.loadAcquire() != 0; }
    void cancel() { flag.storeRelease(1); }
};

// Scan statistics: only for regression probes, to assert invariants such as 「打开目录」 walking the tree
// once without reading file content (see Part D large-directory performance plan §6). All scan paths
// share one set of atomic counters, incremented once per directory/file, negligible next to per-file
// stat and disk reads.
struct ScanStats {
    qint64 dirsVisited = 0;  // directories entered (including rootDir; each counted once)
    qint64 filesMatched = 0; // files matching a text suffix and entering the list
    qint64 binaryProbes = 0; // header reads performed to exclude binary content
    qint64 probeBytes = 0;   // bytes read by those probes (at most 8 KB each)
};

// Reset the scan statistics (probes call this before each scenario)
void resetScanStats();

// Read the current scan statistics; during a background scan these are in-progress values
ScanStats scanStats();

// Parse concurrency: min(CPU cores, 8) by default. Each worker thread keeps its own ClangIndex so no
// CXIndex is shared; set HANDHAMMER_INDEX_THREADS=1 to go back to serial parsing with a single
// instance (for troubleshooting and baseline comparison).
int indexThreadCount();

// Text file suffixes shown in the directory tree and file list (C/C++, Java, Python, Markdown, XML/HTML, etc.)
QStringList textFilters();

// The symbol index and repo map consume code languages only: documents (md/html/rst/txt), markup,
// config and style files still feed search_text's text corpus but yield no symbols and no reference
// counts. The two lists are kept apart so trimming textFilters for less symbol noise does not make
// search_text lose document search.
QStringList symbolFilters();

// Directories skipped while scanning: hidden dirs, build output (build / build-* / out / out-* etc.).
// Search tools must reuse this check, otherwise the index skips build-verify while search silently
// reports 0 hits.
bool isSkippedDir(const QString &name);

// Whether the file enters the keyword index (code only: C/C++ via libclang, the rest lightweight).
bool isIndexableFile(const QString &fileName);

// Whether the file belongs to the code corpus (synonym of isIndexableFile; names the corpus split).
bool isSymbolIndexableFile(const QString &fileName);

// Whether the file is in the C/C++ family (only these need libclang and header include dirs)
bool isClangParseableFile(const QString &fileName);

// Whether the content is binary (first 8 KB: contains NUL, or more than 5% control characters).
// Files whose extension looks like source but whose content is encrypted/packed must be skipped by
// both scanning and indexing.
bool isBinaryFile(const QString &path);

// Index file name
QString indexFileName();

// Full path of the index file (at the root of the opened directory)
QString indexPathFor(const QString &rootDir);

// Full path of the resumable file for an 「添加索引」 task (at the root of the opened directory)
QString pendingIndexPathFor(const QString &rootDir);

// Read the mid-flight state of an 「添加索引」 task
PendingIndex readPendingIndex(const QString &rootDir, QString *error = nullptr);

// Delete the resumable file of an 「添加索引」 task (called once the task is merged into the main index)
bool removePendingIndex(const QString &rootDir);

// Scan the source files under rootDir, extract keywords and write the index file.
// The index is written per file as it goes; resume continues from the last unfinished position, and
// once cancel is set the task wraps up as soon as possible.
DirectoryIndexResult build(const QString &rootDir,
                           const ProgressFn &progress = ProgressFn(),
                           CancelFlag *cancel = nullptr, bool resume = false);

// Project hints from a single pass: the file list taking part in the index + the auto-detected include dirs
struct ProjectScan {
    QStringList files;       // text files (relative to rootDir, sorted)
    QStringList includeDirs; // header include dirs (relative to rootDir, shallow to deep)
};

// List the source files under subDir (relative to rootDir), reusing build's skip rules.
// Single pass with directory pruning (hidden and build dirs are never entered), no pre-count:
// counter->total stays -1, done accumulates during the scan, and the UI shows 「正在扫描文件 N」.
// Each candidate file's first 8 KB is still read to exclude binary content - this path feeds the
// index/file list, which must stay clean; 「打开目录」 goes through scanProject and skips that read.
QStringList sourceFilesUnder(const QString &rootDir, const QString &subDir,
                             ProgressCounter *counter = nullptr,
                             CancelFlag *cancel = nullptr);

// Single-pass scan when opening a directory: collects the file list and the include dirs in one walk.
// Does not read file content (no 8 KB binary sniffing): reading every file's header takes tens of
// seconds on large directories, so the binary check is left to the indexing step.
// With collectFiles false only include dirs are detected (an existing on-disk index already provides
// the file list, which need not be collected again).
ProjectScan scanProject(const QString &rootDir, bool collectFiles = true,
                        ProgressCounter *counter = nullptr,
                        CancelFlag *cancel = nullptr);

// Detect header include dirs only (no source parsing, no index file written), for preparing 「打开目录」.
// Only header suffixes are listed, again pruned by directory.
QStringList detectIncludeDirs(const QString &rootDir, CancelFlag *cancel = nullptr);

// Parse the given files (paths relative to rootDir) and return their keywords, sorted by name
QVector<KeywordRecord> indexFiles(const QString &rootDir, const QStringList &relativeFiles,
                                  const QStringList &includeDirs,
                                  const ProgressFn &progress = ProgressFn(),
                                  CancelFlag *cancel = nullptr);

// 「添加索引」: stream a batch of files' records into the resumable file (the main index is untouched).
// After an interruption the file stays "incomplete"; resume continues next time the directory is
// opened, and the caller merges it into the main index once done.
DirectoryIndexResult indexFilesToPending(const QString &rootDir,
                                         const QStringList &relativeFiles,
                                         const QStringList &includeDirs,
                                         const QStringList &dirs,
                                         const ProgressFn &progress = ProgressFn(),
                                         CancelFlag *cancel = nullptr, bool resume = false);

// Parse one file and return its keywords: C/C++ via libclang, other supported languages via the extractor
QVector<KeywordRecord> indexOneFile(const QString &rootDir, const QString &relativeFile,
                                    const QStringList &includeDirs, QString *error = nullptr);

// Read the on-disk index (keywords + file list + indexed dirs) along with completeness and resume information
ProjectIndex readProjectIndex(const QString &rootDir, QString *error = nullptr);

// Overwrite with the complete index, implementing "index persisted automatically"
bool writeProjectIndex(const QString &rootDir, const ProjectIndex &index,
                       QString *error = nullptr);

// Capture mtime/size baselines for the files; files that do not exist are skipped
QHash<QString, FileStat> captureFileStats(const QString &rootDir,
                                          const QStringList &relativeFiles);

// Compare the index baseline with disk to find modified/deleted indexed files.
// An empty stats returns baselineMissing=true (the old index has no #!stat section).
// A non-empty onlyDirs checks only files under those directories (relative to rootDir); new files are
// not scanned (that needs a directory walk, which is expensive, so the caller runs findNewFiles at
// its own pace).
// Returns promptly once cancel is set (on large indexes this stats every file, so the UI must cancel).
IndexChanges detectChanges(const QString &rootDir, const QStringList &relativeFiles,
                           const QHash<QString, FileStat> &stats,
                           const QStringList &onlyDirs = QStringList(),
                           CancelFlag *cancel = nullptr);

// Scan the indexed scope and return files missing from knownFiles (relative to rootDir, sorted).
// An empty dirs means the whole rootDir; otherwise only those directories are scanned. Same skip
// rules as scanTextFiles.
QStringList findNewFiles(const QString &rootDir, const QStringList &knownFiles,
                         const QStringList &dirs = QStringList(),
                         CancelFlag *cancel = nullptr);

// Index record ordering (name case-insensitive, then file, then line)
void sortRecords(QVector<KeywordRecord> &records);

// Search text in the given file set using the options and return the matching lines
QVector<SearchHit> searchText(const QString &rootDir, const QStringList &relativeFiles,
                              const QString &text,
                              const SearchOptions &options = SearchOptions(),
                              CancelFlag *cancel = nullptr,
                              const QHash<QString, QString> *overlay = nullptr);

// Whole-word search for word in the project sources, for "find callers"; returns at most limit hits
QVector<SearchHit> searchWord(const QString &rootDir, const QStringList &relativeFiles,
                              const QString &word, int limit = 2000,
                              CancelFlag *cancel = nullptr);

} // namespace IndexBuilder

#endif // INDEXBUILDER_H
