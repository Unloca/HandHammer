// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "GitTools.h"

#include "ToolArgs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QTemporaryDir>
#include <QVector>

#include <algorithm>

namespace {

constexpr int kGitTimeoutMs = 20000;
constexpr int kMaxStatusEntries = 500;
constexpr int kMaxDiffFiles = 200;
constexpr int kDefaultDiffBytes = 24000;
constexpr int kMaxDiffBytes = 65536;
constexpr int kDefaultContextLines = 3;

// Result of one git invocation. Every external process goes through here so env and timeouts match.
struct ProcessRun
{
    bool finished = false;
    int exitCode = -1;
    QByteArray stdoutBytes;
};

ProcessRun runProcess(const QString &program, const QStringList &arguments,
                      const QString &workingDirectory)
{
    ProcessRun result;
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // Pin the C locale so localized output elsewhere cannot break parsing; no interactive prompts.
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(environment);

    process.start(program, arguments);
    if (!process.waitForStarted(5000))
        return result;
    if (!process.waitForFinished(kGitTimeoutMs)) {
        process.kill();
        process.waitForFinished(2000);
        return result;
    }
    result.finished = true;
    result.stdoutBytes = process.readAllStandardOutput();
    if (process.exitStatus() == QProcess::NormalExit)
        result.exitCode = process.exitCode();
    return result;
}

ProcessRun runGit(const QString &root, const QStringList &arguments)
{
    QStringList full{QStringLiteral("-C"), root};
    full.append(arguments);
    return runProcess(QStringLiteral("git"), full, root);
}

bool isGitRepository(const QString &root)
{
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return false;
    const ProcessRun run = runGit(root, QStringList{QStringLiteral("rev-parse"),
                                                    QStringLiteral("--is-inside-work-tree")});
    return run.finished && run.exitCode == 0
        && QString::fromUtf8(run.stdoutBytes).trimmed() == QLatin1String("true");
}

QString currentBranch(const QString &root)
{
    const ProcessRun run = runGit(root, QStringList{QStringLiteral("rev-parse"),
                                                    QStringLiteral("--abbrev-ref"),
                                                    QStringLiteral("HEAD")});
    if (!run.finished || run.exitCode != 0)
        return QString();
    return QString::fromUtf8(run.stdoutBytes).trimmed();
}

// Normalizes a model-supplied path into a project-relative prefix; absolute or escaping paths are rejected.
bool normalizeFilter(const QString &raw, QString *filter)
{
    *filter = QString();
    QString cleaned = QDir::cleanPath(raw.trimmed());
    if (cleaned.isEmpty() || cleaned == QLatin1String("."))
        return true;
    while (cleaned.startsWith(QStringLiteral("./")))
        cleaned = cleaned.mid(2);
    if (cleaned.startsWith(QLatin1Char('/')) || cleaned == QLatin1String("..")
        || cleaned.startsWith(QStringLiteral("../")))
        return false;
    *filter = cleaned;
    return true;
}

bool matchesFilter(const QString &path, const QString &filter)
{
    if (filter.isEmpty())
        return true;
    return path == filter || path.startsWith(filter + QLatin1Char('/'));
}

struct StatusEntry
{
    QString path;
    QString indexStatus;
    QString worktreeStatus;
    bool untracked = false;
    bool staged = false;
    bool overlay = false;
};

bool isConflictStatus(const QString &xy)
{
    static const QStringList conflicts{
        QStringLiteral("DD"), QStringLiteral("AU"), QStringLiteral("UD"),
        QStringLiteral("UA"), QStringLiteral("DU"), QStringLiteral("AA"),
        QStringLiteral("UU")};
    return conflicts.contains(xy);
}

// Parses `git status --porcelain=v1 -z`: entries are "XY <path>\0", and a rename/copy entry is
// followed by an extra original-path token that must be skipped, or it would read as a new entry.
QVector<StatusEntry> parseStatus(const QByteArray &data)
{
    QVector<StatusEntry> entries;
    const QList<QByteArray> tokens = data.split('\0');
    for (int i = 0; i < tokens.size(); ++i) {
        const QByteArray &token = tokens.at(i);
        if (token.size() < 4)
            continue;
        StatusEntry entry;
        entry.indexStatus = QString::fromLatin1(token.left(1));
        entry.worktreeStatus = QString::fromLatin1(token.mid(1, 1));
        entry.path = QString::fromUtf8(token.mid(3));
        entry.untracked = entry.indexStatus == QLatin1String("?")
            && entry.worktreeStatus == QLatin1String("?");
        entry.staged = !entry.untracked && entry.indexStatus != QLatin1String(" ")
            && entry.indexStatus != QLatin1String("?") && entry.indexStatus != QLatin1String("!");
        if (entry.indexStatus == QLatin1String("R") || entry.indexStatus == QLatin1String("C")
            || entry.worktreeStatus == QLatin1String("R")
            || entry.worktreeStatus == QLatin1String("C")) {
            ++i; // skip the original path of a rename/copy
        }
        entries.append(entry);
    }
    return entries;
}

struct StatusCounts
{
    int modified = 0;
    int added = 0;
    int deleted = 0;
    int renamed = 0;
    int untracked = 0;
    int conflicted = 0;
};

// Each entry lands in exactly one bucket, so one change is never counted twice.
void tallyEntry(const StatusEntry &entry, StatusCounts *counts)
{
    if (entry.untracked) {
        ++counts->untracked;
        return;
    }
    const QString xy = entry.indexStatus + entry.worktreeStatus;
    if (isConflictStatus(xy)) {
        ++counts->conflicted;
        return;
    }
    if (entry.indexStatus == QLatin1String("R") || entry.worktreeStatus == QLatin1String("R")) {
        ++counts->renamed;
        return;
    }
    if (entry.indexStatus == QLatin1String("A")) {
        ++counts->added;
        return;
    }
    if (entry.indexStatus == QLatin1String("D") || entry.worktreeStatus == QLatin1String("D")) {
        ++counts->deleted;
        return;
    }
    ++counts->modified; // M and anything else, such as type changes, count as modified
}

QJsonObject statusResult(const QString &root, const QHash<QString, QString> *overlay,
                         const QSet<QString> *deletes, const QJsonObject &args)
{
    if (!isGitRepository(root))
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("error"), QStringLiteral("not a git repository")}};

    QString filter;
    if (!normalizeFilter(argString(args, "path"), &filter))
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("error"),
                            QStringLiteral("path must stay inside the project")}};

    const ProcessRun run = runGit(root, QStringList{QStringLiteral("-c"),
                                                    QStringLiteral("core.quotePath=false"),
                                                    QStringLiteral("status"),
                                                    QStringLiteral("--porcelain=v1"),
                                                    QStringLiteral("-z"),
                                                    QStringLiteral("--untracked-files=normal")});
    if (!run.finished)
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("error"), QStringLiteral("git status failed")}};

    QVector<StatusEntry> entries = parseStatus(run.stdoutBytes);
    QSet<QString> seen;
    for (StatusEntry &entry : entries) {
        if (overlay && overlay->contains(entry.path))
            entry.overlay = true;
        if (deletes && deletes->contains(entry.path))
            entry.overlay = true;
        seen.insert(entry.path);
    }

    // Files in the overlay / staged deletes may not exist on disk yet (or are untouched): add an entry
    // so the model sees the changes this round's patch will eventually produce instead of the stale disk state.
    if (overlay) {
        for (auto it = overlay->cbegin(); it != overlay->cend(); ++it) {
            if (seen.contains(it.key()))
                continue;
            StatusEntry entry;
            entry.path = it.key();
            entry.indexStatus = QStringLiteral(" ");
            entry.worktreeStatus = QStringLiteral("M");
            entry.overlay = true;
            entries.append(entry);
            seen.insert(entry.path);
        }
    }
    if (deletes) {
        for (const QString &path : *deletes) {
            if (seen.contains(path))
                continue;
            StatusEntry entry;
            entry.path = path;
            entry.indexStatus = QStringLiteral(" ");
            entry.worktreeStatus = QStringLiteral("D");
            entry.overlay = true;
            entries.append(entry);
            seen.insert(entry.path);
        }
    }

    QJsonArray result;
    StatusCounts counts;
    int overlayCount = 0;
    bool truncated = false;
    for (const StatusEntry &entry : entries) {
        if (!matchesFilter(entry.path, filter))
            continue;
        if (result.size() >= kMaxStatusEntries) {
            truncated = true;
            continue;
        }
        if (entry.overlay)
            ++overlayCount;
        tallyEntry(entry, &counts);
        result.append(QJsonObject{
            {QStringLiteral("path"), entry.path},
            {QStringLiteral("index_status"), entry.indexStatus},
            {QStringLiteral("worktree_status"), entry.worktreeStatus},
            {QStringLiteral("untracked"), entry.untracked},
            {QStringLiteral("staged"), entry.staged},
            {QStringLiteral("overlay"), entry.overlay}});
    }

    return QJsonObject{
        {QStringLiteral("ok"), true},
        {QStringLiteral("repo"), true},
        {QStringLiteral("branch"), currentBranch(root)},
        {QStringLiteral("entries"), result},
        {QStringLiteral("counts"),
         QJsonObject{{QStringLiteral("modified"), counts.modified},
                     {QStringLiteral("added"), counts.added},
                     {QStringLiteral("deleted"), counts.deleted},
                     {QStringLiteral("renamed"), counts.renamed},
                     {QStringLiteral("untracked"), counts.untracked},
                     {QStringLiteral("conflicted"), counts.conflicted}}},
        {QStringLiteral("overlay_count"), overlayCount},
        {QStringLiteral("truncated"), truncated}};
}

struct DiffFile
{
    QString path;
    int additions = 0;
    int deletions = 0;
    bool binary = false;
    bool overlay = false;
    QString patch; // unified diff for one file, with the metadata headers stripped
};

// Parses `git diff` output: split files on "diff --git", take the project-relative path from +++/---,
// count +/- lines inside hunks, and only flag Binary files.
void parseUnifiedDiff(const QByteArray &data, QVector<DiffFile> *files)
{
    const QStringList lines = QString::fromUtf8(data).split(QLatin1Char('\n'));
    bool inFile = false;
    bool inHunk = false;
    bool binary = false;
    int additions = 0;
    int deletions = 0;
    QString oldPath;
    QString newPath;
    QStringList hunks;

    auto flush = [&]() {
        if (!inFile)
            return;
        DiffFile file;
        file.path = newPath.isEmpty() ? oldPath : newPath;
        file.additions = additions;
        file.deletions = deletions;
        file.binary = binary;
        file.patch = hunks.join(QLatin1Char('\n'));
        if (!file.path.isEmpty())
            files->append(file);
        inFile = false;
        inHunk = false;
        binary = false;
        additions = 0;
        deletions = 0;
        oldPath.clear();
        newPath.clear();
        hunks.clear();
    };

    for (const QString &line : lines) {
        if (line.startsWith(QLatin1String("diff --git "))) {
            flush();
            inFile = true;
            continue;
        }
        if (!inFile)
            continue;
        if (line.startsWith(QLatin1String("--- "))) {
            QString path = line.mid(4);
            if (path != QLatin1String("/dev/null")) {
                if (path.startsWith(QLatin1String("a/")))
                    path = path.mid(2);
                oldPath = path;
            }
            continue;
        }
        if (line.startsWith(QLatin1String("+++ "))) {
            QString path = line.mid(4);
            if (path != QLatin1String("/dev/null")) {
                if (path.startsWith(QLatin1String("b/")))
                    path = path.mid(2);
                newPath = path;
            }
            continue;
        }
        if (line.startsWith(QLatin1String("Binary files "))) {
            binary = true;
            QString rest = line.mid(13);
            if (rest.endsWith(QLatin1String(" differ")))
                rest.chop(7);
            const int andIndex = rest.indexOf(QLatin1String(" and b/"));
            if (andIndex > 0) {
                QString old = rest.left(andIndex);
                if (old.startsWith(QLatin1String("a/")))
                    old = old.mid(2);
                oldPath = old;
                newPath = rest.mid(andIndex + 7);
            }
            continue;
        }
        if (line.startsWith(QLatin1String("@@"))) {
            inHunk = true;
            hunks.append(line);
            continue;
        }
        if (!inHunk)
            continue;
        if (line.startsWith(QLatin1Char('+')))
            ++additions;
        else if (line.startsWith(QLatin1Char('-')))
            ++deletions;
        hunks.append(line);
    }
    flush();
}

bool writeBytes(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(data) == data.size();
}

QByteArray readDiskFile(const QString &root, const QString &relative)
{
    QFile file(QDir(root).filePath(relative));
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
}

QByteArray headFileContent(const QString &root, const QString &relative)
{
    const ProcessRun run = runGit(root, QStringList{QStringLiteral("-c"),
                                                    QStringLiteral("core.quotePath=false"),
                                                    QStringLiteral("show"),
                                                    QStringLiteral("HEAD:") + relative});
    if (!run.finished || run.exitCode != 0)
        return QByteArray();
    return run.stdoutBytes;
}

// Uses git diff --no-index in a temp directory to produce a unified diff of the two contents,
// then rewrites the old/ and new/ prefixes into project-relative a/<path> / b/<path>.
// Content containing NUL is treated as binary: only a flag is recorded and no body is emitted.
DiffFile synthesizeDiff(const QString &relative, const QByteArray &oldBytes,
                        const QByteArray &newBytes, int contextLines, bool overlay, bool *ok)
{
    DiffFile result;
    result.path = relative;
    result.overlay = overlay;
    *ok = true;

    if (oldBytes.contains('\0') || newBytes.contains('\0')) {
        result.binary = true;
        return result;
    }

    QTemporaryDir temp;
    if (!temp.isValid()) {
        *ok = false;
        return result;
    }
    const QString oldRelative = QStringLiteral("old/") + relative;
    const QString newRelative = QStringLiteral("new/") + relative;
    if (!writeBytes(QDir(temp.path()).filePath(oldRelative), oldBytes)
        || !writeBytes(QDir(temp.path()).filePath(newRelative), newBytes)) {
        *ok = false;
        return result;
    }

    const ProcessRun run = runProcess(
        QStringLiteral("git"),
        QStringList{QStringLiteral("-c"), QStringLiteral("core.quotePath=false"),
                    QStringLiteral("diff"), QStringLiteral("--no-index"),
                    QStringLiteral("--no-color"),
                    QStringLiteral("--unified=%1").arg(contextLines), QStringLiteral("--"),
                    oldRelative, newRelative},
        temp.path());
    // With --no-index the exit code is 1 when there is a difference and 0 when there is none.
    if (!run.finished || (run.exitCode != 0 && run.exitCode != 1)) {
        *ok = false;
        return result;
    }

    QStringList hunks;
    bool inHunk = false;
    for (const QString &line : QString::fromUtf8(run.stdoutBytes).split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("diff --git "))
            || line.startsWith(QLatin1String("--- ")) || line.startsWith(QLatin1String("+++ ")))
            continue;
        if (line.startsWith(QLatin1String("Binary files "))) {
            result.binary = true;
            continue;
        }
        if (line.startsWith(QLatin1String("@@"))) {
            inHunk = true;
            hunks.append(line);
            continue;
        }
        if (!inHunk)
            continue;
        if (line.startsWith(QLatin1Char('+')))
            ++result.additions;
        else if (line.startsWith(QLatin1Char('-')))
            ++result.deletions;
        hunks.append(line);
    }
    if (!hunks.isEmpty()) {
        result.patch = QStringLiteral("--- a/%1\n+++ b/%2\n").arg(relative, relative)
            + hunks.join(QLatin1Char('\n'));
    }
    return result;
}

QJsonObject diffResult(const QString &root, const QHash<QString, QString> *overlay,
                       const QSet<QString> *deletes, const QJsonObject &args)
{
    if (!isGitRepository(root))
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("error"), QStringLiteral("not a git repository")}};

    QString filter;
    if (!normalizeFilter(argString(args, "path"), &filter))
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("error"),
                            QStringLiteral("path must stay inside the project")}};

    const bool staged = argBool(args, "staged");
    const int contextLines =
        qBound(1, argInt(args, "context_lines", kDefaultContextLines), 10);
    const int maxBytes = qBound(1, argInt(args, "max_bytes", kDefaultDiffBytes), kMaxDiffBytes);

    QHash<QString, DiffFile> merged;

    if (staged) {
        // staged means index vs HEAD; the overlay is not in the index yet, so it does not take part.
        const ProcessRun run = runGit(
            root, QStringList{QStringLiteral("-c"), QStringLiteral("core.quotePath=false"),
                              QStringLiteral("diff"), QStringLiteral("--cached"),
                              QStringLiteral("--no-color"),
                              QStringLiteral("--unified=%1").arg(contextLines)});
        if (!run.finished)
            return QJsonObject{{QStringLiteral("ok"), false},
                               {QStringLiteral("error"), QStringLiteral("git diff failed")}};
        QVector<DiffFile> files;
        parseUnifiedDiff(run.stdoutBytes, &files);
        for (const DiffFile &file : files) {
            if (matchesFilter(file.path, filter))
                merged.insert(file.path, file);
        }
    } else {
        // 1) Disk changes (worktree vs index)
        const ProcessRun run = runGit(
            root, QStringList{QStringLiteral("-c"), QStringLiteral("core.quotePath=false"),
                              QStringLiteral("diff"), QStringLiteral("--no-color"),
                              QStringLiteral("--unified=%1").arg(contextLines)});
        if (!run.finished)
            return QJsonObject{{QStringLiteral("ok"), false},
                               {QStringLiteral("error"), QStringLiteral("git diff failed")}};
        QVector<DiffFile> diskFiles;
        parseUnifiedDiff(run.stdoutBytes, &diskFiles);
        for (const DiffFile &file : diskFiles) {
            if (matchesFilter(file.path, filter))
                merged.insert(file.path, file);
        }

        // 2) overlay: HEAD -> content about to be written, overriding the disk diff for that path
        if (overlay) {
            for (auto it = overlay->cbegin(); it != overlay->cend(); ++it) {
                const QString &relative = it.key();
                if (!matchesFilter(relative, filter))
                    continue;
                if (deletes && deletes->contains(relative))
                    continue; // staged deletion wins
                bool ok = false;
                const DiffFile file = synthesizeDiff(relative, headFileContent(root, relative),
                                                     it.value().toUtf8(), contextLines, true, &ok);
                if (!ok)
                    continue;
                merged.remove(relative);
                if (file.patch.isEmpty() && !file.binary)
                    continue; // overlay equals HEAD, which amounts to no change
                merged.insert(relative, file);
            }
        }

        // 3) Staged deletion: HEAD (or disk) -> empty
        if (deletes) {
            for (const QString &relative : *deletes) {
                if (!matchesFilter(relative, filter))
                    continue;
                QByteArray old = headFileContent(root, relative);
                if (old.isEmpty())
                    old = readDiskFile(root, relative);
                if (old.isEmpty())
                    continue;
                bool ok = false;
                const DiffFile file = synthesizeDiff(relative, old, QByteArray(), contextLines,
                                                     true, &ok);
                if (!ok)
                    continue;
                merged.remove(relative);
                if (file.patch.isEmpty() && !file.binary)
                    continue;
                merged.insert(relative, file);
            }
        }

        // 4) Untracked files: empty -> disk content (overlay content when the overlay hits)
        const ProcessRun untracked =
            runGit(root, QStringList{QStringLiteral("ls-files"), QStringLiteral("--others"),
                                     QStringLiteral("--exclude-standard"), QStringLiteral("-z")});
        if (untracked.finished) {
            const QList<QByteArray> tokens = untracked.stdoutBytes.split('\0');
            for (const QByteArray &token : tokens) {
                if (token.isEmpty())
                    continue;
                const QString relative = QString::fromUtf8(token);
                if (!matchesFilter(relative, filter))
                    continue;
                if (merged.contains(relative))
                    continue; // already handled in the overlay
                if (deletes && deletes->contains(relative))
                    continue;
                bool overlayHit = false;
                QByteArray content;
                if (overlay && overlay->contains(relative)) {
                    content = overlay->value(relative).toUtf8();
                    overlayHit = true;
                } else {
                    content = readDiskFile(root, relative);
                }
                bool ok = false;
                const DiffFile file = synthesizeDiff(relative, QByteArray(), content, contextLines,
                                                     overlayHit, &ok);
                if (!ok)
                    continue;
                if (file.patch.isEmpty() && !file.binary)
                    continue;
                merged.insert(relative, file);
            }
        }
    }

    QList<DiffFile> files = merged.values();
    std::sort(files.begin(), files.end(),
              [](const DiffFile &left, const DiffFile &right) { return left.path < right.path; });

    const int totalFiles = files.size();
    bool truncated = totalFiles > kMaxDiffFiles;

    QJsonArray filesJson;
    QString patch;
    for (int i = 0; i < files.size() && i < kMaxDiffFiles; ++i) {
        const DiffFile &file = files.at(i);
        filesJson.append(QJsonObject{{QStringLiteral("path"), file.path},
                                     {QStringLiteral("additions"), file.additions},
                                     {QStringLiteral("deletions"), file.deletions},
                                     {QStringLiteral("binary"), file.binary},
                                     {QStringLiteral("overlay"), file.overlay}});
        if (file.patch.isEmpty())
            continue;
        if (!patch.isEmpty() && !patch.endsWith(QLatin1Char('\n')))
            patch.append(QLatin1Char('\n'));
        patch.append(file.patch);
        if (!patch.endsWith(QLatin1Char('\n')))
            patch.append(QLatin1Char('\n'));
    }

    // Truncate on a UTF-8 character boundary so a multi-byte character is not cut in half.
    QByteArray patchBytes = patch.toUtf8();
    if (patchBytes.size() > maxBytes) {
        patchBytes.truncate(maxBytes);
        while (!patchBytes.isEmpty()
               && (static_cast<uchar>(patchBytes.back()) & 0xC0) == 0x80)
            patchBytes.chop(1);
        patch = QString::fromUtf8(patchBytes);
        truncated = true;
    }

    return QJsonObject{{QStringLiteral("ok"), true},
                       {QStringLiteral("staged"), staged},
                       {QStringLiteral("files"), filesJson},
                       {QStringLiteral("patch"), patch},
                       {QStringLiteral("total_files"), totalFiles},
                       {QStringLiteral("bytes"), patchBytes.size()},
                       {QStringLiteral("truncated"), truncated}};
}

} // namespace

GitTools::GitTools(Context context)
    : m_context(std::move(context))
{
}

void GitTools::registerTools(ToolRegistry &registry) const
{
    QString root = QFileInfo(m_context.root).canonicalFilePath();
    if (root.isEmpty())
        root = QFileInfo(m_context.root).absoluteFilePath();
    if (root.isEmpty())
        return;

    const QString capturedRoot = root;
    const QHash<QString, QString> *overlay = m_context.stagedOverlay;
    const QSet<QString> *deletes = m_context.stagedDeletes;

    registry.addTool(
        QStringLiteral("git_status"),
        QStringLiteral(
            "Show the working tree status of the project's git repository in a structured form. "
            "Returns the branch, per-file index/worktree status flags, an untracked/staged/overlay "
            "marker for each entry, and counts by category. Unapplied staged patches from this "
            "session (apply_patch/create_file) are included with overlay=true so the result "
            "reflects what will actually be committed. Arguments: {\"path\": \"<optional path or "
            "directory prefix relative to the project root>\"}. Up to 500 entries are returned; "
            "when more exist, truncated is true."),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                    {QStringLiteral("properties"),
                     QJsonObject{
                         {QStringLiteral("path"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                      {QStringLiteral("description"),
                                       QStringLiteral("optional file or directory prefix to "
                                                      "filter entries")}}}}}},
        [capturedRoot, overlay, deletes](const QJsonObject &args) -> QJsonObject {
            return statusResult(capturedRoot, overlay, deletes, args);
        },
        true); // read-only

    registry.addTool(
        QStringLiteral("git_diff"),
        QStringLiteral(
            "Show a unified diff of the project's git repository, with output trimmed to a byte "
            "budget. By default it covers uncommitted worktree changes, untracked files, and "
            "unapplied staged patches from this session (overlay=true). With staged=true it shows "
            "index vs HEAD and excludes the overlay. Binary files are only flagged, never "
            "inlined. Arguments: {\"path\": \"<optional path or directory prefix>\", \"staged\": "
            "<bool, default false>, \"context_lines\": <1..10, default 3>, \"max_bytes\": "
            "<default 24000, max 65536>}. When summarizing changes or writing a commit message, "
            "rely on the returned file list and patch: describe only changes actually present in "
            "this diff and do not claim pre-existing functions or files were newly added."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("path"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                 {QStringLiteral("staged"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                              {QStringLiteral("description"),
                               QStringLiteral("diff the index against HEAD instead of the "
                                              "worktree")}}},
                 {QStringLiteral("context_lines"),
                  QJsonObject{
                      {QStringLiteral("type"), QStringLiteral("integer")},
                      {QStringLiteral("minimum"), 1},
                      {QStringLiteral("maximum"), 10},
                      {QStringLiteral("description"),
                       QStringLiteral("unified diff context lines, default 3")}}},
                 {QStringLiteral("max_bytes"),
                  QJsonObject{
                      {QStringLiteral("type"), QStringLiteral("integer")},
                      {QStringLiteral("minimum"), 1},
                      {QStringLiteral("maximum"), kMaxDiffBytes},
                      {QStringLiteral("description"),
                       QStringLiteral("byte budget for the patch text, default 24000")}}}}}},
        [capturedRoot, overlay, deletes](const QJsonObject &args) -> QJsonObject {
            return diffResult(capturedRoot, overlay, deletes, args);
        },
        true); // read-only
}
