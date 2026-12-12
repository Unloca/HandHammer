// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "WorkspaceCheckpoint.h"

#include "IndexBuilder.h"
#include "LegacyPaths.h"

#include <QByteArrayView>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QTemporaryFile>

#include <algorithm>

namespace {

constexpr int kGitStartTimeoutMs = 5000;
constexpr int kGitTimeoutMs = 30000;
constexpr int kMaxErrorBytes = 2048;

// Directory backend thresholds: exceeding either one refuses to checkpoint, so a synchronous
// scan/copy cannot freeze the UI.
constexpr int kMaxSnapshotFiles = 50000;
constexpr qint64 kMaxSnapshotBytes = 2LL * 1024 * 1024 * 1024;
constexpr int kMaxRetainedSnapshots = 30;

QString checkpointRefPrefix()
{
    return QStringLiteral("refs/handhammer/checkpoints/");
}

QString checkpointRef(const QString &id)
{
    return checkpointRefPrefix() + id;
}

QString checkpointSubjectPrefix()
{
    return QStringLiteral("handhammer checkpoint: ");
}

// ---------------------------------------------------------------------------
// git backend
// ---------------------------------------------------------------------------

// Result of a single git invocation: ok() requires a normal start, no timeout and exit code 0
struct GitResult
{
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    QByteArray out;
    QByteArray err;

    bool ok() const { return started && !timedOut && exitCode == 0; }
};

// Always `git -C <root>`, no shell involved; arguments are passed item by item so spaces and quotes in paths are not interpreted.
// LC_ALL=C pins English output for easy parsing; GIT_TERMINAL_PROMPT=0 keeps credential prompts from blocking the process.
GitResult runGit(const QString &root, const QStringList &args,
                 const QString &indexFile = QString())
{
    GitResult result;

    QProcess process;
    process.setProgram(QStringLiteral("git"));
    QStringList arguments{QStringLiteral("-C"), root};
    arguments += args;
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    if (!indexFile.isEmpty())
        env.insert(QStringLiteral("GIT_INDEX_FILE"), indexFile);
    process.setProcessEnvironment(env);

    process.start();
    if (!process.waitForStarted(kGitStartTimeoutMs)) {
        result.err = QByteArrayLiteral("cannot start git");
        return result;
    }
    result.started = true;

    if (!process.waitForFinished(kGitTimeoutMs)) {
        result.timedOut = true;
        process.kill();
        process.waitForFinished(kGitStartTimeoutMs);
    }

    result.out = process.readAllStandardOutput();
    result.err = process.readAllStandardError();
    result.exitCode = process.exitCode();
    return result;
}

// Truncate error text to 2KB by bytes, backing off to a complete UTF-8 character boundary so the log never ends mid-character
QString truncateError(const QString &text)
{
    QByteArray bytes = text.toUtf8();
    if (bytes.size() <= kMaxErrorBytes)
        return text;

    bytes.truncate(kMaxErrorBytes);
    int size = bytes.size();
    while (size > 0 && (static_cast<uchar>(bytes.at(size - 1)) & 0xC0) == 0x80)
        --size;
    if (size > 0) {
        const uchar lead = static_cast<uchar>(bytes.at(size - 1));
        int needed = 1;
        if ((lead & 0xE0) == 0xC0)
            needed = 2;
        else if ((lead & 0xF0) == 0xE0)
            needed = 3;
        else if ((lead & 0xF8) == 0xF0)
            needed = 4;
        if (bytes.size() - (size - 1) < needed)
            --size;
    }
    bytes.truncate(size);
    return QString::fromUtf8(bytes);
}

QString gitFailure(const QString &action, const GitResult &result)
{
    if (!result.started)
        return truncateError(
            QCoreApplication::translate("WorkspaceCheckpoint","%1: cannot start git").arg(action));

    QString text = action;
    if (result.timedOut)
        text = QCoreApplication::translate("WorkspaceCheckpoint","%1: git timed out and was terminated").arg(text);

    const QString stdErr = QString::fromUtf8(result.err).trimmed();
    if (!stdErr.isEmpty())
        text += QStringLiteral("：") + stdErr;
    else
        text = QCoreApplication::translate("WorkspaceCheckpoint","%1: git exited with code %2")
                   .arg(text)
                   .arg(result.exitCode);
    return truncateError(text);
}

QString randomHexSuffix()
{
    return QString::number(QRandomGenerator::global()->bounded(0x10000), 16)
        .rightJustified(4, QLatin1Char('0'));
}

// id looks like 20261126-153012-123-ab12: local time to the millisecond plus a 4-digit random suffix
QString makeCheckpointId()
{
    const QString stamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    return stamp + QLatin1Char('-') + randomHexSuffix();
}

// The id is spliced into ref names and directory names, so validate it against a whitelist first, blocking "../" and the like
bool isValidCheckpointId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[0-9A-Za-z][0-9A-Za-z-]{0,127}\\z"));
    return pattern.match(id).hasMatch();
}

// A newline in the label would survive only in the first line of the commit subject, so the label
// read back by list() would differ from the one used at creation time; fold newlines into spaces
// here to keep the round trip intact.
QString sanitizedLabel(const QString &label)
{
    QString text = label;
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return text.trimmed();
}

QStringList splitNulSeparated(const QByteArray &raw)
{
    QStringList paths;
    const QList<QByteArray> parts = raw.split('\0');
    for (const QByteArray &part : parts) {
        if (!part.isEmpty())
            paths.append(QString::fromUtf8(part));
    }
    return paths;
}

bool isInsideRoot(const QString &root, const QString &absolutePath)
{
    return absolutePath == root || absolutePath.startsWith(root + QLatin1Char('/'));
}

// commit-tree needs an author identity. When the repo has no user.name/user.email configured,
// supply a placeholder identity that only applies to this invocation (-c) and is never written to the user config.
QStringList identityArguments(const QString &root)
{
    QStringList arguments;

    const GitResult name = runGit(
        root, {QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")});
    if (!name.ok() || name.out.trimmed().isEmpty())
        arguments << QStringLiteral("-c") << QStringLiteral("user.name=HandHammer");

    const GitResult email = runGit(
        root, {QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.email")});
    if (!email.ok() || email.out.trimmed().isEmpty())
        arguments << QStringLiteral("-c") << QStringLiteral("user.email=handhammer@localhost");

    return arguments;
}

bool gitCheckpointExists(const QString &root, const QString &id)
{
    const GitResult result =
        runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                      QStringLiteral("--quiet"),
                      checkpointRef(id) + QStringLiteral("^{commit}")});
    return result.ok();
}

QString createGitCheckpoint(const QString &root, const QString &label, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = truncateError(text);
        return QString();
    };

    // 1. The real git directory: the temporary index must live here so git treats it as an index, not a working tree file
    const GitResult gitDirResult =
        runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--git-dir")});
    if (!gitDirResult.ok())
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git rev-parse --git-dir failed"),
            gitDirResult));

    QString gitDir = QString::fromUtf8(gitDirResult.out).trimmed();
    if (gitDir.isEmpty())
        return fail(
            QCoreApplication::translate("WorkspaceCheckpoint","git rev-parse --git-dir returned no output"));
    if (QFileInfo(gitDir).isRelative())
        gitDir = QDir(root).absoluteFilePath(gitDir);

    // 2. Temporary index: the file name carries the pid and a random suffix so concurrent snapshots do not overwrite each other
    const QString tempIndex =
        QDir(gitDir).absoluteFilePath(QStringLiteral("handhammer-checkpoint-%1-%2.index")
                                          .arg(QCoreApplication::applicationPid())
                                          .arg(randomHexSuffix()));
    QFile::remove(tempIndex); // Clear a same-named leftover that should not exist
    // The temporary index must be removed whatever the outcome; the destructor guarantees it
    struct TempIndexGuard
    {
        QString path;
        ~TempIndexGuard()
        {
            if (!path.isEmpty())
                QFile::remove(path);
        }
    } indexGuard{tempIndex};

    // 3. Stage the whole working tree through the temporary index (untracked files included, .gitignore still applies)
    const GitResult addResult =
        runGit(root,
               {QStringLiteral("add"), QStringLiteral("-A"), QStringLiteral("--"),
                QStringLiteral(".")},
               tempIndex);
    if (!addResult.ok())
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git add failed"), addResult));

    const GitResult treeResult = runGit(root, {QStringLiteral("write-tree")}, tempIndex);
    const QString tree = QString::fromUtf8(treeResult.out).trimmed();
    if (!treeResult.ok() || tree.size() != 40)
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git write-tree failed"), treeResult));

    // 4. Parent commit: an unborn HEAD (nothing committed yet) may go without a parent and the snapshot is still usable
    QString parent;
    const GitResult headResult =
        runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                      QStringLiteral("--quiet"), QStringLiteral("HEAD")});
    if (headResult.ok()) {
        const QString head = QString::fromUtf8(headResult.out).trimmed();
        if (head.size() == 40)
            parent = head;
    }

    // 5. Generate a unique id: in rare cases the same millisecond and suffix collide, so retry when the ref already exists
    QString id;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const QString candidate = makeCheckpointId();
        const GitResult refResult =
            runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                          QStringLiteral("--quiet"), checkpointRef(candidate)});
        if (!refResult.ok()) {
            id = candidate;
            break;
        }
    }
    if (id.isEmpty())
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Cannot generate a unique checkpoint id"));

    // 6. commit-tree creates the snapshot commit, then the hidden ref is updated
    QStringList commitArguments = identityArguments(root);
    commitArguments << QStringLiteral("commit-tree") << tree;
    if (!parent.isEmpty())
        commitArguments << QStringLiteral("-p") << parent;
    commitArguments << QStringLiteral("-m")
                    << (checkpointSubjectPrefix() + sanitizedLabel(label));

    const GitResult commitResult = runGit(root, commitArguments);
    const QString commit = QString::fromUtf8(commitResult.out).trimmed();
    if (!commitResult.ok() || commit.size() != 40)
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git commit-tree failed"),
            commitResult));

    const GitResult updateResult =
        runGit(root, {QStringLiteral("update-ref"), checkpointRef(id), commit});
    if (!updateResult.ok())
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git update-ref failed"),
            updateResult));

    return id;
}

bool restoreGitCheckpoint(const QString &root, const QString &checkpointId, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = truncateError(text);
        return false;
    };

    // 1. Verify the ref exists and resolve its commit.
    const GitResult refResult =
        runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                      QStringLiteral("--quiet"),
                      checkpointRef(checkpointId) + QStringLiteral("^{commit}")});
    const QString commit = QString::fromUtf8(refResult.out).trimmed();
    if (!refResult.ok() || commit.size() != 40)
        return fail(
            QCoreApplication::translate("WorkspaceCheckpoint","Checkpoint not found: %1")
                .arg(checkpointId));

    // 2. Snapshot file set (-z keeps special characters in paths from being escaped)
    const GitResult treeResult =
        runGit(root, {QStringLiteral("ls-tree"), QStringLiteral("-r"),
                      QStringLiteral("--name-only"), QStringLiteral("-z"), commit});
    if (!treeResult.ok())
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git ls-tree failed"), treeResult));
    const QStringList snapshotPaths = splitNulSeparated(treeResult.out);
    const QSet<QString> snapshotSet(snapshotPaths.begin(), snapshotPaths.end());

    // 3. Currently tracked files missing from the snapshot: checkout will not delete them, so record them first
    const GitResult filesResult =
        runGit(root, {QStringLiteral("ls-files"), QStringLiteral("-z")});
    if (!filesResult.ok())
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git ls-files failed"), filesResult));

    QStringList stalePaths;
    const QStringList trackedPaths = splitNulSeparated(filesResult.out);
    for (const QString &path : trackedPaths) {
        if (!snapshotSet.contains(path))
            stalePaths.append(path);
    }

    // 4. Write out and stage every path in the snapshot; an empty snapshot has nothing to check out, so skip this
    if (!snapshotPaths.isEmpty()) {
        const GitResult checkoutResult =
            runGit(root, {QStringLiteral("checkout"), commit, QStringLiteral("--"),
                          QStringLiteral(".")});
        if (!checkoutResult.ok())
            return fail(gitFailure(
                QCoreApplication::translate("WorkspaceCheckpoint","git checkout failed"),
                checkoutResult));
    }

    // 5. Delete tracked files that exist now but not in the snapshot, so the file set matches the snapshot after rollback
    QStringList removeFailures;
    for (const QString &path : stalePaths) {
        const QString absolutePath = QDir(root).absoluteFilePath(path);
        if (!isInsideRoot(root, absolutePath))
            continue; // Defensive check: paths reported by git should never escape the root
        const QFileInfo info(absolutePath);
        if (!info.exists() && !info.isSymLink())
            continue;
        if (!QFile::remove(absolutePath))
            removeFailures.append(path);
    }

    // 6. Remove untracked files created after the snapshot. No -x/-X, so .gitignore'd files are left alone
    const GitResult cleanResult =
        runGit(root, {QStringLiteral("clean"), QStringLiteral("-f"), QStringLiteral("-d")});
    if (!cleanResult.ok())
        return fail(gitFailure(
            QCoreApplication::translate("WorkspaceCheckpoint","git clean failed"), cleanResult));

    // 7. Reset the index to HEAD; with an unborn HEAD rev-parse fails and this is skipped.
    // A failing reset itself (e.g. a locked index) does not affect the restored working tree,
    // so it is ignored by convention.
    const GitResult headResult =
        runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                      QStringLiteral("--quiet"), QStringLiteral("HEAD")});
    if (headResult.ok())
        runGit(root, {QStringLiteral("reset"), QStringLiteral("-q")});

    if (!removeFailures.isEmpty()) {
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","These files could not be deleted: %1")
                        .arg(removeFailures.join(QStringLiteral(", "))));
    }
    return true;
}

QVector<WorkspaceCheckpoint::Entry> listGitCheckpoints(const QString &root, QString *error)
{
    QVector<WorkspaceCheckpoint::Entry> entries;

    const GitResult result = runGit(
        root,
        {QStringLiteral("for-each-ref"),
         QStringLiteral("--format=%(refname)%09%(objectname)%09%(creatordate:iso-strict)%09"
                        "%(subject)"),
         QStringLiteral("refs/handhammer/checkpoints")});
    if (!result.ok()) {
        if (error)
            *error = gitFailure(
                QCoreApplication::translate("WorkspaceCheckpoint","git for-each-ref failed"),
                result);
        return entries;
    }

    // Checkpoints created before the rename use the old ref namespace and subject prefix.
    struct RefFormat
    {
        QString refPrefix;
        QString subjectPrefix;
    };
    const RefFormat formats[] = {
        {checkpointRefPrefix(), checkpointSubjectPrefix()},
    };

    const QStringList lines =
        QString::fromUtf8(result.out).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);

        // Tabs may appear inside the label: the first 3 fields are fixed, the rest is rejoined as the subject
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 4)
            continue;

        const RefFormat *format = nullptr;
        for (const RefFormat &candidate : formats) {
            if (fields.at(0).startsWith(candidate.refPrefix)) {
                format = &candidate;
                break;
            }
        }
        if (!format)
            continue;

        WorkspaceCheckpoint::Entry entry;
        entry.id = fields.at(0).mid(format->refPrefix.size());
        entry.commit = fields.at(1);
        entry.created = QDateTime::fromString(fields.at(2), Qt::ISODate);

        QString subject = fields.mid(3).join(QLatin1Char('\t'));
        if (subject.startsWith(format->subjectPrefix))
            subject = subject.mid(format->subjectPrefix.size());
        entry.label = subject;

        entries.append(entry);
    }

    return entries;
}

// ---------------------------------------------------------------------------
// directory backend (non-git projects)
// ---------------------------------------------------------------------------

struct DirEntry
{
    QString path;          // Relative to the project root, '/' separated
    bool isDir = false;
    bool isSymlink = false;
    QString target;        // Symlink target (relative when it points inside the project)
    QByteArray sha256;     // File content hash (hex)
    qint64 size = 0;
    qint64 mtimeMs = 0;
    uint permissions = 0;
};

struct DirScanResult
{
    QVector<DirEntry> entries;
    QStringList skipped; // Paths that could not be backed up: never deleted on restore
    QStringList dirs;
    qint64 totalBytes = 0;
    int fileCount = 0;
    bool aborted = false;
    QString error;
};

struct DirManifest
{
    QString id;
    QString label;
    QDateTime created;
    QVector<DirEntry> entries;
    QStringList skipped;
};

QString dirCheckpointBase(const QString &root)
{
    return LegacyPaths::projectDataPath(root, QStringLiteral("checkpoints"));
}

QString dirObjectsDir(const QString &root)
{
    return dirCheckpointBase(root) + QStringLiteral("/objects");
}

QString dirSnapshotsDir(const QString &root)
{
    return dirCheckpointBase(root) + QStringLiteral("/snapshots");
}

QString dirSnapshotDir(const QString &root, const QString &id)
{
    return dirSnapshotsDir(root) + QLatin1Char('/') + id;
}

QString dirManifestPath(const QString &root, const QString &id)
{
    return dirSnapshotDir(root, id) + QStringLiteral("/manifest.json");
}

bool directoryCheckpointExists(const QString &root, const QString &id)
{
    return QFileInfo::exists(dirManifestPath(root, id));
}

QString objectPath(const QString &objectsDir, const QByteArray &sha256)
{
    const QString hex = QString::fromLatin1(sha256);
    return objectsDir + QLatin1Char('/') + hex.left(2) + QLatin1Char('/') + hex;
}

// Same exclusion rules as the index and the project tree: hidden directories, build*/out*, plus node_modules.
// create and restore must share this predicate, otherwise restore treats files in excluded directories as new and deletes them.
bool shouldSkipDirName(const QString &name)
{
    return name.compare(QLatin1String("node_modules"), Qt::CaseInsensitive) == 0
        || IndexBuilder::isSkippedDir(name);
}

bool hashFile(const QString &path, QByteArray *hash)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    if (!hasher.addData(&file))
        return false;
    *hash = hasher.result().toHex();
    return true;
}

// Read the file once, hashing as it streams into the object store (temp file + atomic rename), avoiding a second read.
bool storeFileObject(const QString &absolutePath, const QString &objectsDir, DirEntry *entry,
                     QString *error)
{
    QFile input(absolutePath);
    if (!input.open(QIODevice::ReadOnly)) {
        if (error)
            *error = input.errorString();
        return false;
    }

    const QFileInfo info(absolutePath);
    entry->size = input.size();
    entry->mtimeMs = info.lastModified().toMSecsSinceEpoch();
    entry->permissions = static_cast<uint>(info.permissions());

    if (!QDir().mkpath(objectsDir)) {
        if (error)
            *error = QCoreApplication::translate("WorkspaceCheckpoint","Cannot create the object directory: %1")
                         .arg(objectsDir);
        return false;
    }

    QTemporaryFile temp(QDir(objectsDir).absoluteFilePath(QStringLiteral("incoming-XXXXXX")));
    if (!temp.open()) {
        if (error)
            *error = temp.errorString();
        return false;
    }

    QCryptographicHash hasher(QCryptographicHash::Sha256);
    QByteArray buffer(1 << 16, '\0');
    while (true) {
        const qint64 read = input.read(buffer.data(), buffer.size());
        if (read < 0) {
            if (error)
                *error = input.errorString();
            return false;
        }
        if (read == 0)
            break;
        hasher.addData(QByteArrayView(buffer.constData(), static_cast<qsizetype>(read)));
        if (temp.write(buffer.constData(), read) != read) {
            if (error)
                *error = temp.errorString();
            return false;
        }
    }

    const QByteArray hash = hasher.result().toHex();
    const QString destination = objectPath(objectsDir, hash);
    if (QFileInfo::exists(destination)) {
        temp.remove();
        entry->sha256 = hash;
        return true;
    }

    if (!temp.flush()) {
        if (error)
            *error = temp.errorString();
        return false;
    }
    temp.close();
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
        if (error)
            *error = QCoreApplication::translate("WorkspaceCheckpoint","Cannot create the object directory: %1")
                         .arg(QFileInfo(destination).absolutePath());
        return false;
    }
    if (!QFile::rename(temp.fileName(), destination)) {
        // Concurrent writes may have created the target already; if it exists, treat it as success
        if (QFileInfo::exists(destination)) {
            temp.remove();
            entry->sha256 = hash;
            return true;
        }
        if (error)
            *error = QCoreApplication::translate("WorkspaceCheckpoint","Cannot write the object: %1")
                         .arg(destination);
        return false;
    }
    entry->sha256 = hash;
    return true;
}

void scanDirectory(const QString &root, const QString &relativeDir,
                   const QHash<QString, DirEntry> &reusable, const QString &objectsDir,
                   bool snapshotMode, DirScanResult &out)
{
    if (out.aborted)
        return;

    const QString absoluteDir =
        relativeDir.isEmpty() ? root : QDir(root).absoluteFilePath(relativeDir);
    QDir dir(absoluteDir);
    const QFileInfoList items =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                          QDir::Name);
    for (const QFileInfo &info : items) {
        if (out.aborted)
            return;

        const QString name = info.fileName();
        const QString relativePath =
            relativeDir.isEmpty() ? name : relativeDir + QLatin1Char('/') + name;

        if (info.isSymLink()) {
            // Do not follow the link, just record the target (relative when inside the project, so the
            // snapshot still restores after the project moves)
            DirEntry entry;
            entry.path = relativePath;
            entry.isSymlink = true;
            QString target = info.symLinkTarget();
            if (target.startsWith(root + QLatin1Char('/')))
                target = target.mid(root.size() + 1);
            entry.target = target;
            out.entries.append(entry);
            continue;
        }

        if (info.isDir()) {
            if (shouldSkipDirName(name))
                continue;
            DirEntry entry;
            entry.path = relativePath;
            entry.isDir = true;
            out.entries.append(entry);
            out.dirs.append(relativePath);
            scanDirectory(root, relativePath, reusable, objectsDir, snapshotMode, out);
            continue;
        }

        if (!info.isFile()) {
            out.skipped.append(relativePath); // Special files such as FIFOs/sockets: neither backed up nor deleted
            continue;
        }

        ++out.fileCount;
        out.totalBytes += info.size();
        if (snapshotMode
            && (out.fileCount > kMaxSnapshotFiles || out.totalBytes > kMaxSnapshotBytes)) {
            out.aborted = true;
            out.error = out.fileCount > kMaxSnapshotFiles
                ? QCoreApplication::translate(
                      "WorkspaceCheckpoint","The project has more than %1 files, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in \"Edit history\". Consider using a git repository for whole-round rollback")
                      .arg(kMaxSnapshotFiles)
                : QCoreApplication::translate(
                      "WorkspaceCheckpoint","The workspace exceeds 2GB, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in \"Edit history\". Consider shrinking the workspace or using a git repository");
            return;
        }

        DirEntry entry;
        entry.path = relativePath;
        entry.size = info.size();
        entry.mtimeMs = info.lastModified().toMSecsSinceEpoch();
        entry.permissions = static_cast<uint>(info.permissions());

        if (snapshotMode) {
            const auto it = reusable.constFind(relativePath);
            if (it != reusable.constEnd() && it->size == entry.size
                && it->mtimeMs == entry.mtimeMs
                && QFileInfo::exists(objectPath(objectsDir, it->sha256))) {
                entry.sha256 = it->sha256;
            } else {
                QString error;
                if (!storeFileObject(info.absoluteFilePath(), objectsDir, &entry, &error)) {
                    // Files that cannot be read go into skipped so restore does not treat them as new and delete them
                    out.skipped.append(relativePath);
                    continue;
                }
            }
        }
        out.entries.append(entry);
    }
}

bool writeDirManifest(const QString &snapshotDir, const DirManifest &manifest, QString *error)
{
    QJsonArray entries;
    for (const DirEntry &entry : manifest.entries) {
        QJsonObject object;
        object.insert(QStringLiteral("path"), entry.path);
        if (entry.isDir) {
            object.insert(QStringLiteral("type"), QStringLiteral("dir"));
        } else if (entry.isSymlink) {
            object.insert(QStringLiteral("type"), QStringLiteral("symlink"));
            object.insert(QStringLiteral("target"), entry.target);
        } else {
            object.insert(QStringLiteral("type"), QStringLiteral("file"));
            object.insert(QStringLiteral("sha256"), QString::fromLatin1(entry.sha256));
            object.insert(QStringLiteral("size"), static_cast<double>(entry.size));
            object.insert(QStringLiteral("mtimeMs"), static_cast<double>(entry.mtimeMs));
            object.insert(QStringLiteral("permissions"), static_cast<double>(entry.permissions));
        }
        entries.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("id"), manifest.id);
    root.insert(QStringLiteral("label"), manifest.label);
    root.insert(QStringLiteral("created"), manifest.created.toString(Qt::ISODateWithMs));
    root.insert(QStringLiteral("entries"), entries);
    root.insert(QStringLiteral("skipped"), QJsonArray::fromStringList(manifest.skipped));

    QSaveFile file(snapshotDir + QStringLiteral("/manifest.json"));
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

bool readDirManifest(const QString &root, const QString &id, DirManifest *manifest,
                     QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };

    QFile file(dirManifestPath(root, id));
    if (!file.open(QIODevice::ReadOnly))
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Checkpoint not found: %1")
                        .arg(id));

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Checkpoint manifest is corrupt: %1")
                        .arg(id));

    const QJsonObject object = document.object();
    manifest->id = object.value(QStringLiteral("id")).toString(id);
    manifest->label = object.value(QStringLiteral("label")).toString();
    manifest->created = QDateTime::fromString(object.value(QStringLiteral("created")).toString(),
                                              Qt::ISODateWithMs);
    if (!manifest->created.isValid())
        manifest->created =
            QDateTime::fromString(object.value(QStringLiteral("created")).toString(), Qt::ISODate);

    manifest->entries.clear();
    const QJsonArray entries = object.value(QStringLiteral("entries")).toArray();
    for (const QJsonValue &value : entries) {
        const QJsonObject item = value.toObject();
        DirEntry entry;
        entry.path = item.value(QStringLiteral("path")).toString();
        if (entry.path.isEmpty())
            continue;
        const QString type = item.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("dir")) {
            entry.isDir = true;
        } else if (type == QLatin1String("symlink")) {
            entry.isSymlink = true;
            entry.target = item.value(QStringLiteral("target")).toString();
        } else {
            entry.sha256 =
                item.value(QStringLiteral("sha256")).toString().toLatin1();
            entry.size = static_cast<qint64>(item.value(QStringLiteral("size")).toDouble());
            entry.mtimeMs =
                static_cast<qint64>(item.value(QStringLiteral("mtimeMs")).toDouble());
            entry.permissions =
                static_cast<uint>(item.value(QStringLiteral("permissions")).toDouble());
        }
        manifest->entries.append(entry);
    }

    manifest->skipped.clear();
    const QJsonArray skipped = object.value(QStringLiteral("skipped")).toArray();
    for (const QJsonValue &value : skipped) {
        const QString path = value.toString();
        if (!path.isEmpty())
            manifest->skipped.append(path);
    }
    return true;
}

QVector<WorkspaceCheckpoint::Entry> listDirectoryCheckpoints(const QString &root,
                                                             QString *error)
{
    QVector<WorkspaceCheckpoint::Entry> entries;
    const QDir snapshots(dirSnapshotsDir(root));
    if (!snapshots.exists())
        return entries;

    const QFileInfoList dirs =
        snapshots.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : dirs) {
        const QString id = info.fileName();
        if (!isValidCheckpointId(id))
            continue;
        DirManifest manifest;
        QString readError;
        if (!readDirManifest(root, id, &manifest, &readError))
            continue;

        WorkspaceCheckpoint::Entry entry;
        entry.id = id;
        entry.label = manifest.label;
        entry.created = manifest.created;
        entries.append(entry);
    }

    if (entries.isEmpty() && error)
        error->clear();
    return entries;
}

qint64 directoryObjectBytes(const QString &objectsDir)
{
    qint64 total = 0;
    const QDir objects(objectsDir);
    if (!objects.exists())
        return total;
    const QFileInfoList buckets =
        objects.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &bucket : buckets) {
        const QFileInfoList files = QDir(bucket.absoluteFilePath()).entryInfoList(QDir::Files);
        for (const QFileInfo &file : files) {
            if (file.fileName().startsWith(QLatin1String("incoming-")))
                continue;
            total += file.size();
        }
    }
    return total;
}

// Reclaim unreferenced objects. If any snapshot manifest is corrupt, give up entirely so still-referenced content is not deleted.
void gcDirectoryObjects(const QString &root)
{
    const QString objectsDir = dirObjectsDir(root);
    if (!QDir(objectsDir).exists())
        return;

    QSet<QString> referenced;
    const QDir snapshots(dirSnapshotsDir(root));
    if (snapshots.exists()) {
        const QFileInfoList dirs =
            snapshots.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : dirs) {
            const QString id = info.fileName();
            if (!isValidCheckpointId(id))
                continue;
            DirManifest manifest;
            if (!readDirManifest(root, id, &manifest, nullptr))
                return;
            for (const DirEntry &entry : manifest.entries) {
                if (!entry.isDir && !entry.isSymlink && !entry.sha256.isEmpty())
                    referenced.insert(QString::fromLatin1(entry.sha256));
            }
        }
    }

    const QDir objects(objectsDir);
    const QFileInfoList buckets =
        objects.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &bucket : buckets) {
        QDir bucketDir(bucket.absoluteFilePath());
        const QFileInfoList files = bucketDir.entryInfoList(QDir::Files);
        for (const QFileInfo &file : files) {
            if (file.fileName().startsWith(QLatin1String("incoming-")))
                continue;
            if (!referenced.contains(file.fileName()))
                QFile::remove(file.absoluteFilePath());
        }
        if (bucketDir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty())
            QDir().rmdir(bucket.absoluteFilePath());
    }
}

// Retention policy: at most 30 snapshots; once the total object size exceeds 2GB, evict starting from the oldest snapshot and reclaim orphaned objects.
void applyDirectoryRetention(const QString &root)
{
    const QString objectsDir = dirObjectsDir(root);
    QVector<WorkspaceCheckpoint::Entry> snapshots = listDirectoryCheckpoints(root, nullptr);

    bool removed = false;
    while (snapshots.size() > kMaxRetainedSnapshots) {
        QDir(dirSnapshotDir(root, snapshots.first().id)).removeRecursively();
        snapshots.removeFirst();
        removed = true;
    }

    if (!removed && directoryObjectBytes(objectsDir) <= kMaxSnapshotBytes)
        return;

    while (true) {
        gcDirectoryObjects(root);
        if (directoryObjectBytes(objectsDir) <= kMaxSnapshotBytes)
            break;

        snapshots = listDirectoryCheckpoints(root, nullptr);
        if (snapshots.size() <= 1)
            break; // Always keep the newest one
        QDir(dirSnapshotDir(root, snapshots.first().id)).removeRecursively();
    }
}

void applyPermissions(const QString &path, uint permissions)
{
    if (permissions == 0)
        return;
    QFile::setPermissions(path, static_cast<QFileDevice::Permissions>(permissions));
}

QString createDirectoryCheckpoint(const QString &root, const QString &label, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = truncateError(text);
        return QString();
    };

    // Snapshots of oversized projects are bound to fail: remember the verdict per root and reuse it,
    // so every answer does not rescan tens of thousands of files (the first 50k entries measure about
    // 17 s and the request waits for the scan before being sent). It expires after 1 hour to allow a
    // retry after cleanup; restarting the app clears the in-process cache for an immediate retry.
    struct OversizeVerdict
    {
        QString error;
        QDateTime at;
    };
    static QMutex oversizeMutex;
    static QHash<QString, OversizeVerdict> oversizeVerdicts;
    {
        QMutexLocker locker(&oversizeMutex);
        const auto it = oversizeVerdicts.constFind(root);
        if (it != oversizeVerdicts.constEnd()) {
            if (it->at.secsTo(QDateTime::currentDateTime()) < 3600)
                return fail(it->error);
            oversizeVerdicts.erase(it);
        }
    }

    const QString objectsDir = dirObjectsDir(root);
    if (!QDir().mkpath(objectsDir))
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Cannot create the checkpoint directory: %1")
                        .arg(objectsDir));

    // The most recent directory snapshot is used to reuse unchanged files (a size + mtime hit skips reading the file)
    QHash<QString, DirEntry> reusable;
    const QVector<WorkspaceCheckpoint::Entry> existing = listDirectoryCheckpoints(root, nullptr);
    if (!existing.isEmpty()) {
        DirManifest latest;
        if (readDirManifest(root, existing.last().id, &latest, nullptr)) {
            for (const DirEntry &entry : latest.entries) {
                if (!entry.isDir && !entry.isSymlink && !entry.sha256.isEmpty())
                    reusable.insert(entry.path, entry);
            }
        }
    }

    QString id;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const QString candidate = makeCheckpointId();
        if (!QFileInfo::exists(dirSnapshotDir(root, candidate))) {
            id = candidate;
            break;
        }
    }
    if (id.isEmpty())
        return fail(
            QCoreApplication::translate("WorkspaceCheckpoint","Cannot generate a unique checkpoint id"));

    const QString tempDir = dirSnapshotsDir(root) + QStringLiteral("/.") + id
        + QStringLiteral(".tmp");
    if (!QDir().mkpath(tempDir))
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Cannot create the checkpoint directory: %1")
                        .arg(tempDir));

    DirScanResult scan;
    scanDirectory(root, QString(), reusable, objectsDir, true, scan);
    if (scan.aborted) {
        QDir(tempDir).removeRecursively();
        if (scan.fileCount > kMaxSnapshotFiles) {
            QMutexLocker locker(&oversizeMutex);
            oversizeVerdicts.insert(
                root, OversizeVerdict{scan.error, QDateTime::currentDateTime()});
        }
        return fail(scan.error);
    }

    DirManifest manifest;
    manifest.id = id;
    manifest.label = sanitizedLabel(label);
    manifest.created = QDateTime::currentDateTime();
    manifest.entries = scan.entries;
    manifest.skipped = scan.skipped;

    QString writeError;
    if (!writeDirManifest(tempDir, manifest, &writeError)) {
        QDir(tempDir).removeRecursively();
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Failed to write the checkpoint manifest: %1")
                        .arg(writeError));
    }

    const QString finalDir = dirSnapshotDir(root, id);
    if (QFileInfo::exists(finalDir) || !QDir().rename(tempDir, finalDir)) {
        QDir(tempDir).removeRecursively();
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","Cannot write to the checkpoint directory: %1")
                        .arg(finalDir));
    }

    applyDirectoryRetention(root);
    return id;
}

bool restoreDirectoryCheckpoint(const QString &root, const QString &id, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = truncateError(text);
        return false;
    };

    DirManifest manifest;
    if (!readDirManifest(root, id, &manifest, error))
        return false;

    QHash<QString, DirEntry> snapshotFiles;
    QSet<QString> snapshotDirs;
    for (const DirEntry &entry : manifest.entries) {
        if (entry.isDir)
            snapshotDirs.insert(entry.path);
        else
            snapshotFiles.insert(entry.path, entry);
    }
    const QSet<QString> skippedSet(manifest.skipped.begin(), manifest.skipped.end());

    // 1. Current working tree contents (file contents are not read)
    DirScanResult current;
    scanDirectory(root, QString(), QHash<QString, DirEntry>(), QString(), false, current);
    if (!current.error.isEmpty()) {
        if (error)
            *error = current.error;
        return false;
    }

    // 2. Delete files and links absent from the snapshot; paths in skipped were never backed up and must be kept
    QStringList failures;
    for (const DirEntry &entry : current.entries) {
        if (entry.isDir || snapshotFiles.contains(entry.path))
            continue;
        if (skippedSet.contains(entry.path))
            continue;
        const QString absolutePath = QDir(root).absoluteFilePath(entry.path);
        if (!isInsideRoot(root, absolutePath))
            continue;
        if (!QFile::remove(absolutePath))
            failures.append(entry.path);
    }

    // 3. Remove empty directories absent from the snapshot (deepest first; non-empty ones fail and are ignored)
    QStringList dirsToPrune = current.dirs;
    std::sort(dirsToPrune.begin(), dirsToPrune.end(), [](const QString &left, const QString &right) {
        const int leftDepth = left.count(QLatin1Char('/'));
        const int rightDepth = right.count(QLatin1Char('/'));
        if (leftDepth != rightDepth)
            return leftDepth > rightDepth;
        return left > right;
    });
    for (const QString &dir : dirsToPrune) {
        if (snapshotDirs.contains(dir))
            continue;
        QDir(root).rmdir(dir);
    }

    // 4. Recreate directories first (shallow to deep)
    QStringList dirsToCreate(snapshotDirs.begin(), snapshotDirs.end());
    std::sort(dirsToCreate.begin(), dirsToCreate.end(), [](const QString &left, const QString &right) {
        const int leftDepth = left.count(QLatin1Char('/'));
        const int rightDepth = right.count(QLatin1Char('/'));
        if (leftDepth != rightDepth)
            return leftDepth < rightDepth;
        return left < right;
    });
    for (const QString &dir : dirsToCreate) {
        if (!QDir().mkpath(QDir(root).absoluteFilePath(dir)))
            failures.append(dir);
    }

    // 5. Write the files and symlinks back
    const QString objectsDir = dirObjectsDir(root);
    for (const DirEntry &entry : manifest.entries) {
        if (entry.isDir)
            continue;

        const QString absolutePath = QDir(root).absoluteFilePath(entry.path);
        if (!isInsideRoot(root, absolutePath)) {
            failures.append(entry.path);
            continue;
        }

        if (entry.isSymlink) {
            QFile::remove(absolutePath);
            QDir().mkpath(QFileInfo(absolutePath).absolutePath());
            const QString target = QDir::isAbsolutePath(entry.target)
                ? entry.target
                : QDir(root).absoluteFilePath(entry.target);
            if (!QFile::link(target, absolutePath))
                failures.append(entry.path);
            continue;
        }

        // Skip rewriting unchanged content so a rollback does not refresh the mtime of every untouched file
        const QFileInfo existing(absolutePath);
        if (existing.isFile() && !existing.isSymLink() && existing.size() == entry.size) {
            QByteArray hash;
            if (hashFile(absolutePath, &hash) && hash == entry.sha256) {
                applyPermissions(absolutePath, entry.permissions);
                continue;
            }
        }

        const QString source = objectPath(objectsDir, entry.sha256);
        if (!QFileInfo::exists(source)) {
            failures.append(entry.path);
            continue;
        }

        QDir().mkpath(QFileInfo(absolutePath).absolutePath());
        QFile::remove(absolutePath);

        QSaveFile output(absolutePath);
        if (!output.open(QIODevice::WriteOnly)) {
            failures.append(entry.path);
            continue;
        }
        QFile input(source);
        if (!input.open(QIODevice::ReadOnly)) {
            output.cancelWriting();
            failures.append(entry.path);
            continue;
        }
        bool copied = true;
        while (!input.atEnd()) {
            const QByteArray chunk = input.read(1 << 20);
            if (chunk.isEmpty() && input.error() != QFileDevice::NoError) {
                copied = false;
                break;
            }
            if (output.write(chunk) != chunk.size()) {
                copied = false;
                break;
            }
        }
        if (!copied || !output.commit()) {
            output.cancelWriting();
            failures.append(entry.path);
            continue;
        }
        applyPermissions(absolutePath, entry.permissions);
    }

    if (!failures.isEmpty())
        return fail(QCoreApplication::translate("WorkspaceCheckpoint","These files could not be restored: %1")
                        .arg(failures.join(QStringLiteral(", "))));
    return true;
}

} // namespace

WorkspaceCheckpoint::WorkspaceCheckpoint(const QString &projectRoot)
{
    if (projectRoot.trimmed().isEmpty())
        return;

    const QFileInfo info(projectRoot);
    const QString canonical = info.canonicalFilePath();
    m_root = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

bool WorkspaceCheckpoint::isAvailable() const
{
    return isSupported(m_root);
}

bool WorkspaceCheckpoint::isSupported(const QString &projectRoot)
{
    if (projectRoot.trimmed().isEmpty())
        return false;
    return QFileInfo(projectRoot).isDir();
}

bool WorkspaceCheckpoint::isGitRepository(const QString &projectRoot)
{
    if (projectRoot.trimmed().isEmpty())
        return false;

    const QFileInfo info(projectRoot);
    if (!info.isDir())
        return false;
    const QString root =
        info.canonicalFilePath().isEmpty() ? info.absoluteFilePath() : info.canonicalFilePath();

    const GitResult result =
        runGit(root, {QStringLiteral("rev-parse"), QStringLiteral("--git-dir")});
    return result.ok() && !result.out.trimmed().isEmpty();
}

QString WorkspaceCheckpoint::create(const QString &label, QString *error)
{
    if (error)
        error->clear();

    if (!isAvailable()) {
        if (error)
            *error = QCoreApplication::translate("WorkspaceCheckpoint","The project directory is not available: %1")
                         .arg(m_root);
        return QString();
    }

    if (isGitRepository(m_root))
        return createGitCheckpoint(m_root, label, error);
    return createDirectoryCheckpoint(m_root, label, error);
}

bool WorkspaceCheckpoint::restore(const QString &id, QString *error)
{
    if (error)
        error->clear();

    if (!isAvailable()) {
        if (error)
            *error = QCoreApplication::translate("WorkspaceCheckpoint","The project directory is not available: %1")
                         .arg(m_root);
        return false;
    }

    const QString checkpointId = id.trimmed();
    if (!isValidCheckpointId(checkpointId)) {
        if (error)
            *error = QCoreApplication::translate("WorkspaceCheckpoint","Invalid checkpoint id: %1")
                         .arg(id);
        return false;
    }

    // Older directory snapshots stay restorable after the project is git init'ed; dispatch by whichever side actually has the id
    if (isGitRepository(m_root) && gitCheckpointExists(m_root, checkpointId))
        return restoreGitCheckpoint(m_root, checkpointId, error);
    if (directoryCheckpointExists(m_root, checkpointId))
        return restoreDirectoryCheckpoint(m_root, checkpointId, error);

    if (error)
        *error = QCoreApplication::translate("WorkspaceCheckpoint","Checkpoint not found: %1")
                     .arg(checkpointId);
    return false;
}

QVector<WorkspaceCheckpoint::Entry> WorkspaceCheckpoint::list(QString *error) const
{
    if (error)
        error->clear();

    QVector<Entry> entries;
    QString gitError;
    QString dirError;

    if (!m_root.isEmpty() && isGitRepository(m_root))
        entries += listGitCheckpoints(m_root, &gitError);
    entries += listDirectoryCheckpoints(m_root, &dirError);

    if (entries.isEmpty() && error) {
        if (!gitError.isEmpty())
            *error = gitError;
        else if (!dirError.isEmpty())
            *error = dirError;
    }

    std::sort(entries.begin(), entries.end(), [](const Entry &left, const Entry &right) {
        if (left.created != right.created)
            return left.created < right.created;
        return left.id < right.id;
    });
    return entries;
}
