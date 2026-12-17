// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "CommandRunner.h"

#include "AgentLoop.h"
#include "BuildProbe.h"
#include "PatchApplier.h"
#include "ToolArgs.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <csignal>
#include <unistd.h>

namespace {

// Executable allowlist for run_command: compared by basename, arguments never pass through a shell.
const QStringList &commandWhitelist()
{
    static const QStringList programs = {
        QStringLiteral("adb"),     QStringLiteral("gradle"), QStringLiteral("gradlew"),
        QStringLiteral("java"),    QStringLiteral("git"),    QStringLiteral("cmake"),
        QStringLiteral("ninja"),   QStringLiteral("make"),   QStringLiteral("ctest"),
        QStringLiteral("python"),
        QStringLiteral("python3"), QStringLiteral("node"),   QStringLiteral("npm"),
        QStringLiteral("cargo"),   QStringLiteral("go"),     QStringLiteral("gcc"),
        QStringLiteral("g++"),     QStringLiteral("clang"),  QStringLiteral("clang++"),
    };
    return programs;
}

// Command output caps: AgentLoop also caps the whole result at 64 KiB, so each stream is
// truncated here first.
// A single result goes straight into the context, and 32 KiB is already about 8k tokens; when larger,
// keep the stdout prefix and the stderr tail, and tell the model in the result to narrow the command.
constexpr int kMaxCommandStdoutBytes = 32 * 1024;
constexpr int kMaxCommandStderrBytes = 16 * 1024;

// Upper bound on the synchronous wait for the command process to die on the exit path.
// After SIGKILL it usually returns in milliseconds
constexpr int kShutdownWaitMs = 1500;

// Once output exceeds the in-memory cap, spill the full content to a temporary file: the
// process id and command id in the name keep parallel commands from overwriting each other.
QString spillFilePath(const QString &id, const QString &stream)
{
    return QDir(QDir::tempPath())
        .filePath(QStringLiteral("handhammer-cmd-%1-%2-%3.log")
                      .arg(QCoreApplication::applicationPid())
                      .arg(id, stream));
}

// Open the spill file; also remove spill files older than a day so the temp dir does not grow forever
QSharedPointer<QFile> openSpillFile(const QString &path)
{
    const QFileInfo info(path);
    const QDir dir = info.absoluteDir();
    const QDateTime cutoff = QDateTime::currentDateTime().addSecs(-24 * 3600);
    const QStringList stale =
        dir.entryList({QStringLiteral("handhammer-cmd-*.log")}, QDir::Files);
    for (const QString &name : stale) {
        const QFileInfo staleInfo(dir.filePath(name));
        if (staleInfo.lastModified() < cutoff)
            QFile::remove(staleInfo.absoluteFilePath());
    }
    auto file = QSharedPointer<QFile>::create(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {};
    return file;
}

// Append one output stream: stays in memory until the cap; once over it the full content is
// spilled to disk while the memory buffer keeps being truncated as before (stdout keeps the
// prefix, stderr keeps the tail) so the context is not overloaded.
void appendStreamOutput(QByteArray &buf, QSharedPointer<QFile> &spill, const QByteArray &chunk,
                        int limit, bool keepTail, bool *truncated, const QString &spillPath)
{
    if (!spill && buf.size() + chunk.size() <= limit) {
        buf.append(chunk);
        return;
    }
    if (!spill) {
        spill = openSpillFile(spillPath);
        if (spill) {
            spill->write(buf);
            spill->write(chunk);
        }
    } else if (spill->isOpen()) {
        spill->write(chunk);
        if (spill->error() != QFileDevice::NoError) {
            // Writing failed (disk full, etc.): drop the spill file and fall back to in-memory truncation
            spill->close();
            spill->remove();
            spill.reset();
        }
    }

    *truncated = true;
    buf.append(chunk);
    if (keepTail) {
        if (buf.size() > limit) {
            buf = buf.right(limit);
            // Do not cut a multi-byte UTF-8 character in half
            int cut = 0;
            while (cut < buf.size() && (static_cast<uchar>(buf.at(cut)) & 0xC0) == 0x80)
                ++cut;
            if (cut > 0)
                buf.remove(0, cut);
        }
    } else if (buf.size() > limit) {
        buf.truncate(limit);
    }
}

// Wrap up the spill file on finish/cancel: on success return its path, otherwise (failure or
// cancel) delete the leftover file
QString finalizeSpillFile(const QSharedPointer<QFile> &spill, bool keep)
{
    if (!spill)
        return QString();
    spill->flush();
    const bool ok = keep && spill->error() == QFileDevice::NoError;
    spill->close();
    if (!ok) {
        spill->remove();
        return QString();
    }
    return spill->fileName();
}

// Split a command line into "program + arguments", supporting single- and double-quoted arguments
// (Qt 5.12 has no QProcess::splitCommand).
// Backslashes follow the POSIX shell: outside quotes the next character is escaped; inside double
// quotes only " \ $ ` and newline are escaped; otherwise the backslash is kept as is, so regexes like
// grep "a\b" are not silently rewritten to "ab"; inside single quotes everything is literal.
QStringList splitCommandLine(const QString &command)
{
    QStringList parts;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool started = false; // keeps empty arguments such as ""

    for (int i = 0; i < command.size(); ++i) {
        const QChar ch = command.at(i);
        if (inSingle) {
            if (ch == QLatin1Char('\''))
                inSingle = false;
            else
                current += ch;
        } else if (ch == QLatin1Char('\\')) {
            const QChar next = i + 1 < command.size() ? command.at(i + 1) : QChar();
            if (next == QLatin1Char('\n')) {
                ++i; // line continuation: neither the backslash nor the newline enters the argument
            } else if (!next.isNull()
                       && (!inDouble || QStringLiteral("\"\\$`").contains(next))) {
                current += next;
                started = true;
                ++i;
            } else {
                current += ch; // non-escaping backslash inside double quotes, such as \b, stays verbatim
                started = true;
            }
        } else if (inDouble) {
            if (ch == QLatin1Char('"'))
                inDouble = false;
            else
                current += ch;
        } else if (ch == QLatin1Char('\'')) {
            inSingle = true;
            started = true;
        } else if (ch == QLatin1Char('"')) {
            inDouble = true;
            started = true;
        } else if (ch.isSpace()) {
            if (started || !current.isEmpty()) {
                parts.append(current);
                current.clear();
                started = false;
            }
        } else {
            current += ch;
            started = true;
        }
    }
    if (started || !current.isEmpty())
        parts.append(current);
    return parts;
}

// Find the first shell operator outside quotes (| & ; < > or newline).
// The command never goes through a shell, so these characters would just be ordinary arguments
// (git exits 129 on "|"); returning an error directly saves rounds compared with handing the model
// a puzzling exit code.
// Characters inside quotes are ordinary arguments (e.g. grep -E "a|b", python3 -c "print(1 > 2)") and
// are not shell syntax.
// Backslash escapes are handled too: \" does not end a double quote, \| is not a pipe, and a
// backslash-newline is a continuation rather than a command separator.
QString firstUnquotedShellOperator(const QString &command)
{
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < command.size(); ++i) {
        const QChar ch = command.at(i);
        if (inSingle) {
            if (ch == QLatin1Char('\''))
                inSingle = false;
        } else if (ch == QLatin1Char('\\')) {
            // Inside single quotes a backslash is literal (handled above); inside double quotes and
            // outside quotes, skip the next character as escaped.
            // Skipping a newline means a line continuation, not a command separator.
            if (i + 1 < command.size())
                ++i;
        } else if (inDouble) {
            if (ch == QLatin1Char('"'))
                inDouble = false;
        } else if (ch == QLatin1Char('\'')) {
            inSingle = true;
        } else if (ch == QLatin1Char('"')) {
            inDouble = true;
        } else if (ch == QLatin1Char('\n')) {
            return QStringLiteral("\n");
        } else if (QStringLiteral("|&;<>").contains(ch)) {
            return QString(ch);
        }
    }
    return QString();
}

// Recognize in-project python invocations and return a session approval key.
// - A .py script inside the project: key = "script:" + path + content hash (invalidated on edit);
// - `python -m pytest` / `-m unittest`: key = "module:" + module name, treated like ctest as "run the
//   project tests" and approved per module, so changed test arguments still match;
// - `-c`, `-`, and other `-m` modules are excluded and always confirmed individually.
bool pythonInvocationKey(const QString &programName, const QStringList &args,
                         const QString &workDir, const QString &projectRoot, QString *key)
{
    if (programName != QLatin1String("python") && programName != QLatin1String("python3"))
        return false;

    QString script;
    for (int i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QLatin1String("-c") || arg == QLatin1String("-"))
            return false;
        if (arg == QLatin1String("-m")) {
            const QString module = i + 1 < args.size() ? args.at(i + 1) : QString();
            if (module == QLatin1String("pytest") || module == QLatin1String("unittest")) {
                *key = QStringLiteral("module:") + module;
                return true;
            }
            return false;
        }
        if (arg == QLatin1String("-W") || arg == QLatin1String("-X")) {
            ++i; // these two options take a value; do not mistake the value for a script path
            continue;
        }
        if (arg.startsWith(QLatin1Char('-')))
            continue;
        script = arg;
        break;
    }
    if (script.isEmpty() || !script.endsWith(QLatin1String(".py"), Qt::CaseInsensitive))
        return false;

    const QString canonical =
        QFileInfo(QDir(workDir).absoluteFilePath(script)).canonicalFilePath();
    if (canonical.isEmpty()
        || (canonical != projectRoot
            && !canonical.startsWith(projectRoot + QLatin1Char('/'))))
        return false;

    QFile file(canonical);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return false;
    *key = QStringLiteral("script:") + canonical + QLatin1Char('\n')
           + QString::fromLatin1(hash.result().toHex());
    return true;
}

// run_command may not touch files with staged edits: once a command writes to disk around
// apply_patch, the staging area is based on stale content and a later commit writes the old
// version back. Path matching prefers to be conservative.
QString stagedPathInCommand(const QStringList &stagedPaths, const QString &commandLine,
                            const QString &projectRoot)
{
    if (stagedPaths.isEmpty() || commandLine.isEmpty())
        return QString();
    const QString root = QFileInfo(projectRoot).absoluteFilePath();
    const QString canonicalRoot = QFileInfo(projectRoot).canonicalFilePath();
    for (const QString &path : stagedPaths) {
        const QFileInfo info(path);
        QSet<QString> forms{path, info.fileName()};
        if (info.isAbsolute()) {
            forms.insert(info.absoluteFilePath());
            forms.insert(info.canonicalFilePath());
        } else {
            forms.insert(QStringLiteral("./") + path);
            for (const QString &base : {root, canonicalRoot}) {
                if (base.isEmpty())
                    continue;
                forms.insert(base + QLatin1Char('/') + path);
                forms.insert(QDir(base).absoluteFilePath(path));
            }
        }
        for (const QString &form : forms) {
            if (!form.isEmpty() && commandLine.contains(form))
                return path;
        }
    }
    return QString();
}

// Verify the build directory really belongs to this project: a shared build directory (e.g.
// build-verify) has its CMAKE_HOME_DIRECTORY pointing at another project, so the run builds someone
// else's code and the conclusion is misread.
QString buildDirMismatch(const QString &projectRoot, const QString &buildDir)
{
    QFile cache(QDir(buildDir).absoluteFilePath(QStringLiteral("CMakeCache.txt")));
    if (!cache.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    const QString root = QFileInfo(projectRoot).canonicalFilePath();
    while (!cache.atEnd()) {
        const QByteArray line = cache.readLine();
        if (!line.startsWith("CMAKE_HOME_DIRECTORY:"))
            continue;
        const int equal = line.indexOf('=');
        if (equal < 0)
            return QString();
        const QString home =
            QFileInfo(QString::fromUtf8(line.mid(equal + 1)).trimmed()).canonicalFilePath();
        if (!home.isEmpty() && !root.isEmpty() && home != root) {
            return QStringLiteral("build directory belongs to another project (%1), not %2")
                .arg(home, root);
        }
        return QString();
    }
    return QString();
}

} // namespace

CommandRunner::CommandRunner(AgentLoop *agent, QObject *parent)
    : QObject(parent)
    , m_agent(agent)
{
}

void CommandRunner::registerTools()
{
    registerCommandTool();
    registerBuildTools();
}

// Register the tool that runs local commands. The program name must be on the allowlist, and the
// user must confirm before every execution.
void CommandRunner::registerCommandTool()
{
    if (QFileInfo(m_projectRoot).canonicalFilePath().isEmpty())
        return;

    m_agent->registerAsyncTool(
        QStringLiteral("run_command"),
        QStringLiteral("Run one command on the user's machine and return its exit code, stdout and "
                       "stderr. Only a fixed whitelist of programs is accepted (adb, gradle, "
                       "gradlew, java, git, cmake, ninja, make, ctest, python/python3, node/npm, "
                       "cargo, go, gcc/g++, clang/clang++). The command line is NOT passed to a "
                       "shell: pipes, redirections and && are not interpreted; quoting with \" or "
                       "' is. Low-risk read-only commands (e.g. `git status`, `git log`, `git "
                       "diff`, `python3 -V`, `adb devices`, `ctest -N`) may run automatically; "
                       "every other command requires explicit user approval in a dialog. Commands "
                       "must terminate; use bounded forms such as `adb logcat -d -t 200`. "
                       "A command that references a file with pending staged edits is rejected: "
                       "commit the staging or call discard_staged_edits before running it. "
                       "Always pass `purpose` (one short sentence the user will see) and "
                       "`risk_hint`; the hint can only raise the local risk assessment. "
                       "Arguments: {\"command\": \"<command line>\", \"purpose\": \"<why>\", "
                       "\"risk_hint\": \"low|medium|high\", \"workdir\": \"<relative to the "
                       "project root, optional>\", \"timeout_sec\": <optional, default 120, "
                       "max 600>}."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("command"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Command line to run, e.g. \"adb devices\".")}}},
                 {QStringLiteral("purpose"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Short, user-facing explanation of why this "
                                              "command is needed.")}}},
                 {QStringLiteral("risk_hint"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("enum"),
                               QJsonArray{QStringLiteral("low"), QStringLiteral("medium"),
                                          QStringLiteral("high")}},
                              {QStringLiteral("description"),
                               QStringLiteral("Self-assessed risk. Local rules may only raise it, "
                                              "never lower it.")}}},
                 {QStringLiteral("workdir"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Working directory relative to the project root. "
                                              "Defaults to the project root.")}}},
                 {QStringLiteral("timeout_sec"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                              {QStringLiteral("description"),
                               QStringLiteral("Timeout in seconds (1-600, default 120).")}}}}},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("command")}}},
        [this](const QJsonObject &args, AgentLoop::CancelToken token,
               std::function<void(const QJsonObject &)> done) {
            const QString commandLine = argString(args, "command");
            if (commandLine.isEmpty()) {
                done(QJsonObject{{QStringLiteral("error"), QStringLiteral("missing command")}});
                return;
            }
            // Files with staged edits may only be written via commit_edits. If the command mentions
            // one directly, reject first, so the staged content does not go stale once the command
            // writes to disk (read_file and disk diverge).
            QStringList stagedPaths = m_patchApplier ? m_patchApplier->stagedEdits()->keys()
                                                     : QStringList();
            if (m_patchApplier)
                stagedPaths.append(m_patchApplier->stagedDeletes()->values());
            const QString stagedTarget =
                stagedPathInCommand(stagedPaths, commandLine, m_projectRoot);
            if (!stagedTarget.isEmpty()) {
                done(QJsonObject{
                    {QStringLiteral("error"),
                     QStringLiteral("%1 has pending staged edits; call commit_edits first, or "
                                    "discard_staged_edits and re-read the file, before running a "
                                    "command that references it")
                         .arg(stagedTarget)}});
                return;
            }
            // A command may write to disk indirectly, around apply_patch. After it finishes, compare
            // against the fingerprints recorded when staging: if the disk changed, void the matching
            // staged edits so a later commit does not write the old version back.
            auto withPendingNote = [this, done](const QJsonObject &result) {
                QJsonObject out = result;
                const QStringList invalidated =
                    m_patchApplier ? m_patchApplier->discardChangedStagedFiles() : QStringList();
                if (!invalidated.isEmpty()) {
                    out.insert(QStringLiteral("staged_invalidated"),
                               QJsonArray::fromStringList(invalidated));
                    const QString message =
                        QStringLiteral("the command changed %1 on disk while it had staged "
                                       "edits; those staged edits were discarded. Re-read the "
                                       "files before staging new changes.")
                            .arg(invalidated.join(QStringLiteral(", ")));
                    const QString existing = out.value(QStringLiteral("error")).toString();
                    out.insert(QStringLiteral("error"),
                               existing.isEmpty()
                                   ? message
                                   : existing + QStringLiteral("; ") + message);
                }
                if (m_patchApplier && m_patchApplier->hasStagedEdits())
                    out.insert(QStringLiteral("note"),
                               QStringLiteral("this command ran against the on-disk files; "
                                              "staged edits are not applied yet. Call commit_edits "
                                              "to apply them, then re-run the command if its "
                                              "output may be stale."));
                done(out);
            };
            runCommand(commandLine, argString(args, "workdir"),
                      argInt(args, "timeout_sec", 120), token, std::move(withPendingNote),
                      argString(args, "purpose"), argString(args, "risk_hint"));
        },
        // B3 concurrency grouping: re-runs of the same command (including workdir) are serialized in
        // one group; different commands may run concurrently.
        [](const QJsonObject &args) {
            return QStringLiteral("cmd:") + argString(args, "workdir") + QLatin1Char('\n')
                + argString(args, "command");
        });
}

void CommandRunner::registerBuildTools()
{
    if (QFileInfo(m_projectRoot).canonicalFilePath().isEmpty())
        return;

    // Build/test tool commands are assembled by this tool with validated arguments, so they belong to
    // the "session pre-approved" set: approved on registration without a confirmation dialog each
    // time, and the model cannot use them to run arbitrary commands.
    const auto sessionAllow = [this](const QStringList &argv, const QString &workDir) {
        if (!m_allowList)
            return;
        m_allowList->remember(argv.first(), argv.mid(1), workDir, joinCommandLine(argv),
                              QString(), CommandAllowScope::Session);
    };

    // While staged patches are not yet on disk, build/test runs the old code and the result misleads
    // the model into further edits: rejecting outright and asking to commit first is cheaper than
    // returning output that "looks failed".
    const auto stagedBlocker = [this]() -> QString {
        if (!m_patchApplier || !m_patchApplier->hasStagedEdits())
            return QString();
        QStringList paths = m_patchApplier->stagedEdits()->keys();
        for (const QString &path : *m_patchApplier->stagedDeletes())
            paths.append(path);
        paths.sort();
        return tr("There are staged changes that have not been applied yet (%1). Call commit_edits"
                  " first so the user can confirm applying them, then start the build again;"
                  " otherwise the build or test still uses the old code on disk.")
            .arg(paths.join(QStringLiteral(", ")));
    };

    m_agent->registerAsyncTool(
        QStringLiteral("run_build"),
        QStringLiteral("Build the project with CMake. The build directory is detected "
                       "automatically (build/, out/, *-build, or in-source). Runs `cmake --build "
                       "<dir>`, which is pre-approved for this session. Compiler errors are "
                       "returned in the result (stderr tail), so read them and fix the code. "
                       "Arguments: {\"target\": \"<optional cmake target>\", \"build_dir\": "
                       "\"<optional explicit build directory relative to the project root>\", "
                       "\"timeout_sec\": <optional, default 600, max 600>}."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("target"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Optional build target, e.g. handhammer.")}}},
                 {QStringLiteral("build_dir"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Build directory relative to the project root. "
                                              "Detected automatically when omitted.")}}},
                 {QStringLiteral("timeout_sec"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                              {QStringLiteral("description"),
                               QStringLiteral("Timeout in seconds (1-600, default 600).")}}}}},
            {QStringLiteral("required"), QJsonArray{}}},
        [this, sessionAllow, stagedBlocker](const QJsonObject &args,
                                            AgentLoop::CancelToken token,
                                            std::function<void(const QJsonObject &)> done) {
            const QString blocked = stagedBlocker();
            if (!blocked.isEmpty()) {
                done(QJsonObject{{QStringLiteral("error"), blocked}});
                return;
            }
            const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
            BuildProbeResult probe = probeBuildDirectory(root);
            const QString explicitDir = argString(args, "build_dir").trimmed();
            if (!explicitDir.isEmpty()) {
                const QString candidate =
                    QFileInfo(QDir(root).absoluteFilePath(explicitDir)).canonicalFilePath();
                if (candidate.isEmpty()
                    || !QFileInfo(QDir(candidate).absoluteFilePath(
                                      QStringLiteral("CMakeCache.txt")))
                            .isFile()) {
                    done(QJsonObject{{QStringLiteral("error"),
                                      QStringLiteral("build directory has no CMakeCache.txt: ")
                                          + explicitDir}});
                    return;
                }
                probe.buildDir = candidate;
            }
            if (probe.buildDir.isEmpty()) {
                done(QJsonObject{
                    {QStringLiteral("error"),
                     QStringLiteral("no CMake build directory found under the project root")},
                    {QStringLiteral("hint"),
                     probe.hasCMakeLists
                         ? QStringLiteral("Configure once with `cmake -B build` (or ask the user), "
                                          "then call run_build again.")
                         : QStringLiteral("This project does not look like a CMake project.")}});
                return;
            }
            // CMAKE_HOME_DIRECTORY in the build directory must point at this project, so it cannot
            // drift into another one
            const QString mismatch = buildDirMismatch(root, probe.buildDir);
            if (!mismatch.isEmpty()) {
                done(QJsonObject{{QStringLiteral("error"), mismatch}});
                return;
            }

            const QStringList argv = buildArguments(probe, argString(args, "target"));
            sessionAllow(argv, root);
            runCommand(joinCommandLine(argv), QString(), argInt(args, "timeout_sec", 600), token,
                       std::move(done));
        },
        // build/test on the same build directory share one serial group: two builds writing one build/
        // step on each other. Concurrency is allowed only when distinct build_dir values are given.
        [](const QJsonObject &args) {
            const QString dir = argString(args, "build_dir").trimmed();
            return QStringLiteral("build:") + (dir.isEmpty() ? QStringLiteral("auto") : dir);
        });

    m_agent->registerAsyncTool(
        QStringLiteral("run_tests"),
        QStringLiteral("Run CTest in the detected build directory (`ctest --output-on-failure`). "
                       "Pre-approved for this session. Failed tests and their output are returned "
                       "in the result. Arguments: {\"regex\": \"<optional test name regex>\", "
                       "\"build_dir\": \"<optional build directory>\", \"timeout_sec\": "
                       "<optional, default 600, max 600>}."),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{
                 {QStringLiteral("regex"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Only run tests whose name matches this regex.")}}},
                 {QStringLiteral("build_dir"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                              {QStringLiteral("description"),
                               QStringLiteral("Build directory relative to the project root. "
                                              "Detected automatically when omitted.")}}},
                 {QStringLiteral("timeout_sec"),
                  QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                              {QStringLiteral("description"),
                               QStringLiteral("Timeout in seconds (1-600, default 600).")}}}}},
            {QStringLiteral("required"), QJsonArray{}}},
        [this, sessionAllow, stagedBlocker](const QJsonObject &args,
                                            AgentLoop::CancelToken token,
                                            std::function<void(const QJsonObject &)> done) {
            const QString blocked = stagedBlocker();
            if (!blocked.isEmpty()) {
                done(QJsonObject{{QStringLiteral("error"), blocked}});
                return;
            }
            const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
            BuildProbeResult probe = probeBuildDirectory(root);
            const QString explicitDir = argString(args, "build_dir").trimmed();
            if (!explicitDir.isEmpty()) {
                // An explicitly given directory must exist and be configured: silently falling back to
                // another build directory would make "verification" run a different build (or zero
                // tests), a misleading false green.
                const QString candidate =
                    QFileInfo(QDir(root).absoluteFilePath(explicitDir)).canonicalFilePath();
                if (candidate.isEmpty()) {
                    QJsonObject error{
                        {QStringLiteral("error"),
                         QStringLiteral("build directory not found: ") + explicitDir}};
                    if (!probe.buildDir.isEmpty())
                        error.insert(QStringLiteral("detected_build_dir"),
                                     QDir(root).relativeFilePath(probe.buildDir));
                    done(error);
                    return;
                }
                if (!QFileInfo(QDir(candidate).absoluteFilePath(
                                   QStringLiteral("CMakeCache.txt")))
                         .isFile()) {
                    done(QJsonObject{
                        {QStringLiteral("error"),
                         QStringLiteral("build directory has no CMakeCache.txt: ")
                             + explicitDir}});
                    return;
                }
                if (!QFileInfo(QDir(candidate).absoluteFilePath(
                                   QStringLiteral("CTestTestfile.cmake")))
                         .isFile()) {
                    done(QJsonObject{
                        {QStringLiteral("error"),
                         QStringLiteral("build directory has no CTestTestfile.cmake: ")
                             + explicitDir},
                        {QStringLiteral("hint"),
                         QStringLiteral("Reconfigure the project with testing enabled "
                                        "(enable_testing()) and try again.")}});
                    return;
                }
                probe.buildDir = candidate;
            }
            if (probe.buildDir.isEmpty()) {
                done(QJsonObject{{QStringLiteral("error"),
                                  QStringLiteral("no build directory found for ctest")}});
                return;
            }
            const QString mismatch = buildDirMismatch(root, probe.buildDir);
            if (!mismatch.isEmpty()) {
                done(QJsonObject{{QStringLiteral("error"), mismatch}});
                return;
            }

            const QStringList argv = testArguments(argString(args, "regex"));
            const QString relativeDir = QDir(root).relativeFilePath(probe.buildDir);
            if (relativeDir.startsWith(QLatin1String(".."))) {
                done(QJsonObject{{QStringLiteral("error"),
                                  QStringLiteral("build directory is outside the project root")}});
                return;
            }
            sessionAllow(argv, QFileInfo(probe.buildDir).canonicalFilePath());
            auto finish = [relativeDir, done = std::move(done)](const QJsonObject &result) mutable {
                QJsonObject out = result;
                // Echo the build directory actually used, so a review can confirm no fallback happened
                out.insert(QStringLiteral("build_dir"), relativeDir);
                const QString output = out.value(QStringLiteral("stdout")).toString()
                                       + QLatin1Char('\n')
                                       + out.value(QStringLiteral("stderr")).toString();
                static const QRegularExpression noTests(
                    QStringLiteral("No tests were found|Total Tests:\\s*0\\b"),
                    QRegularExpression::CaseInsensitiveOption);
                if (noTests.match(output).hasMatch()) {
                    // ctest also returns 0 with zero tests: that is not "all green", so it is
                    // normalized to ok=false + no_tests, and the UI and traces show "no tests found"
                    // (「未发现测试」).
                    out.insert(QStringLiteral("ok"), false);
                    out.insert(QStringLiteral("no_tests"), true);
                    out.insert(QStringLiteral("note"),
                               QStringLiteral("ctest ran in %1 but no tests were executed; "
                                              "this is not a pass").arg(relativeDir));
                }
                done(out);
            };
            runCommand(joinCommandLine(argv), relativeDir, argInt(args, "timeout_sec", 600), token,
                       std::move(finish));
        },
        // Same group as run_build: tests and builds on one build directory are serialized, so they do
        // not fight over the same build/.
        [](const QJsonObject &args) {
            const QString dir = argString(args, "build_dir").trimmed();
            return QStringLiteral("build:") + (dir.isEmpty() ? QStringLiteral("auto") : dir);
        });
}

void CommandRunner::runCommand(const QString &commandLine,
                               const QString &relativeWorkDir, int timeoutSec,
                               AgentLoop::CancelToken token,
                               std::function<void(const QJsonObject &)> done,
                               const QString &purpose, const QString &riskHint)
{
    const QStringList parts = splitCommandLine(commandLine);
    if (parts.isEmpty()) {
        done(QJsonObject{{QStringLiteral("error"), QStringLiteral("empty command")}});
        return;
    }

    // Commands do not go through a shell: pipes/redirections/&&/newline separators would just be
    // ordinary arguments (e.g. git exits 129 on "|"). Return an error here so the model does not
    // waste rounds on trial and error.
    // The raw command line is scanned character by character, which also catches glued forms
    // (>out.txt, 2>&1, git log|head); content inside quotes (grep -E "a|b") and backslash escapes
    // (\|, \", line continuation) are not shell syntax.
    const QString shellOperator = firstUnquotedShellOperator(commandLine);
    if (!shellOperator.isEmpty()) {
        const QString token = shellOperator == QLatin1String("\n")
                                  ? QStringLiteral("newline")
                                  : shellOperator;
        done(QJsonObject{
            {QStringLiteral("error"),
             QStringLiteral("shell syntax is not supported (pipes, redirections, &&, "
                            "newlines); run each command separately or use "
                            "list_files/search_text/read_file")},
            {QStringLiteral("unsupported_token"), token}});
        return;
    }

    const QString program = parts.first();
    const QString programName = QFileInfo(program).fileName();
    // With "allow all commands" enabled the program allowlist no longer applies; destructive
    // commands are still caught separately and confirmed.
    const bool allowAll = m_allowList && m_allowList->allowAllCommands();
    if (!allowAll && !commandWhitelist().contains(programName)) {
        done(QJsonObject{
            {QStringLiteral("error"),
             QStringLiteral("program is not whitelisted: ") + programName},
            {QStringLiteral("allowed_programs"), QJsonArray::fromStringList(commandWhitelist())}});
        return;
    }

    const QString root = QFileInfo(m_projectRoot).canonicalFilePath();
    if (root.isEmpty()) {
        done(QJsonObject{{QStringLiteral("error"), QStringLiteral("no project open")}});
        return;
    }

    QString workDir = root;
    const QString relative = relativeWorkDir.trimmed();
    if (!relative.isEmpty() && relative != QLatin1String(".")) {
        const QFileInfo candidate(QDir(root).absoluteFilePath(relative));
        // Distinguish "not found", "not a directory" and "out of bounds": the old version always
        // reported outside, so the model kept retrying on a deleted build directory (3 attempts in a
        // row hitting the same wall in testing).
        if (!candidate.exists()) {
            QJsonObject error{
                {QStringLiteral("error"),
                 QStringLiteral("workdir not found: ") + relative}};
            const QDir parent = candidate.dir();
            if (parent.exists()) {
                const QStringList siblings = parent.entryList(
                    QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
                if (!siblings.isEmpty())
                    error.insert(QStringLiteral("available_directories"),
                                 QJsonArray::fromStringList(siblings));
            }
            done(error);
            return;
        }
        if (!candidate.isDir()) {
            done(QJsonObject{
                {QStringLiteral("error"),
                 QStringLiteral("workdir is not a directory: ") + relative}});
            return;
        }
        const QString canonical = candidate.canonicalFilePath();
        if (canonical.isEmpty()
            || (canonical != root && !canonical.startsWith(root + QLatin1Char('/')))) {
            done(QJsonObject{{QStringLiteral("error"),
                              QStringLiteral("workdir is outside the project: ") + relative}});
            return;
        }
        workDir = canonical;
    }

    // "./gradlew" is used as is; for a bare "gradlew", prefer the script in the working directory
    // (it is usually not on PATH)
    QString resolvedProgram = program;
    if (programName == QLatin1String("gradlew") && !program.contains(QLatin1Char('/'))) {
        const QString candidate = QDir(workDir).absoluteFilePath(QStringLiteral("gradlew"));
        if (QFileInfo(candidate).isExecutable())
            resolvedProgram = candidate;
    }

    // Each command gets its own run slot (concurrency allowed since B3): there is no longer a reject
    // branch for "another command is still running".
    CommandRun run;
    run.line = commandLine;
    run.program = programName;
    run.resolvedProgram = resolvedProgram;
    run.workingDir = workDir;
    run.args = parts.mid(1);
    run.timeoutSec = qBound(1, timeoutSec, 600);
    run.purpose = purpose;
    run.done = std::move(done);
    // In-project python script / pytest module: record the session approval key, so changed
    // arguments still skip confirmation
    pythonInvocationKey(programName, run.args, workDir, root, &run.pythonKey);

    const QString id = QStringLiteral("cmd%1").arg(++m_commandRunSeq);
    m_commandRuns.insert(id, std::move(run));

    // Cancellation semantics are wired up by the tool itself: when AgentLoop cancels this round, the
    // command's process group is terminated.
    token.onCancel([this, id]() { stopCommand(id, false); });

    // Allowlist hit: the dialog is skipped only when the program name, every argument and the working
    // directory all match what the user confirmed before.
    // Only whole commands are compared, never prefixes or argument subsets, otherwise arguments the
    // user never saw would be authorized too.
    CommandRun &slot = m_commandRuns[id];

    // Destructive commands (rm, dd, git reset --hard, etc.): even with "allow all commands" enabled
    // they must be confirmed one by one, and identical commands already on the allowlist cannot skip
    // it either, otherwise nothing is being watched.
    QString dangerReason;
    slot.dangerous = CommandAllowList::isDangerousCommand(programName, slot.args, &dangerReason);

    // Local deterministic grading is computed up front: even on the "allow all commands" path or via a
    // past allowlist entry, read-only commands must still be marked by the local verdict. Otherwise
    // every command would trigger AgentLoop's full tool-cache flush, and read-only queries like
    // git status / ctest -N would invalidate every file already read.
    CommandRiskAssessment risk = CommandAllowList::assessRisk(programName, slot.args);
    if (slot.dangerous) {
        risk.level = CommandRisk::High;
        risk.reason = dangerReason;
    }
    const bool deterministicReadOnly = risk.level == CommandRisk::Low;
    // Read-only commands keep the tool cache on every approval path; this only affects cache
    // invalidation, not approval.
    slot.readOnly = deterministicReadOnly;

    // "Allow all commands" (「放行所有命令」): non-destructive commands are no longer confirmed one by
    // one (and are no longer bound by the allowlist).
    if (allowAll && !slot.dangerous) {
        emit notice(tr("All commands allowed (except destructive ones): %1").arg(commandLine));
        slot.autoApproved = true;
        startCommandProcess(id);
        return;
    }

    if (!slot.dangerous && m_allowList && m_allowList->isAllowed(programName, slot.args, workDir)) {
        m_allowList->touch(programName, slot.args, workDir);
        emit notice(tr("Allowed automatically by the command allow list: %1").arg(commandLine));
        slot.autoApproved = true;
        startCommandProcess(id);
        return;
    }

    // The model's risk hint can only raise the level: a command locally graded High is not
    // auto-approved even if the model says low.
    const QString hint = riskHint.trimmed().toLower();
    const int hintLevel = hint == QLatin1String("high")
                              ? static_cast<int>(CommandRisk::High)
                              : hint == QLatin1String("medium")
                                    ? static_cast<int>(CommandRisk::Medium)
                                    : hint == QLatin1String("low")
                                          ? static_cast<int>(CommandRisk::Low)
                                          : -1;
    if (hintLevel > static_cast<int>(risk.level)) {
        risk.level = static_cast<CommandRisk>(hintLevel);
        risk.reason = tr("The model rated this a higher risk than the local assessment: %1").arg(risk.reason);
    }
    if (risk.level == CommandRisk::Low) {
        emit notice(tr("Low-risk command allowed automatically (%1): %2").arg(risk.reason, commandLine));
        if (CommandRun *run = commandRun(id)) {
            run->readOnly = true;
            run->autoApproved = true;
        }
        startCommandProcess(id);
        return;
    }

    // In-project python scripts / pytest modules already confirmed in this session: changed arguments
    // do not interrupt again.
    // A rewritten script changes its hash and goes through confirmation again; nor is it approved if
    // the model raises the risk to High.
    if (risk.level == CommandRisk::Medium && !slot.pythonKey.isEmpty()
        && m_approvedPythonKeys.contains(slot.pythonKey)) {
        emit notice(tr("Allowed a python call already confirmed in this session: %1").arg(commandLine));
        slot.autoApproved = true;
        startCommandProcess(id);
        return;
    }

    // Confirmation needed: queue it and show one dialog at a time (the head of the queue).
    slot.riskLevel = static_cast<int>(risk.level);
    slot.riskReason = risk.reason;
    m_commandApprovalQueue.append(id);
    showNextCommandApproval();
}

void CommandRunner::resolveCommand(bool allowed)
{
    // A call site that only distinguishes allow/reject is equivalent to "approve once"
    resolveCommand(allowed, CommandAllowScope::Once);
}

void CommandRunner::resolveCommand(bool allowed, CommandAllowScope scope)
{
    const QString id = m_commandApprovalHead;
    if (id.isEmpty())
        return;
    m_commandApprovalHead.clear();

    auto it = m_commandRuns.find(id);
    if (it == m_commandRuns.end()) {
        showNextCommandApproval();
        return;
    }

    if (!allowed) {
        auto done = std::move(it->done);
        it->done = nullptr;
        const QString line = it->line;
        m_commandRuns.erase(it);
        if (done) {
            done(QJsonObject{{QStringLiteral("error"),
                              QStringLiteral("the user denied this command")},
                             {QStringLiteral("command"), line},
                             {QStringLiteral("approval"), QStringLiteral("denied")}});
        }
        showNextCommandApproval();
        return;
    }

    // The user checked "this run" (「本次运行」) or "always allow" (「永久放行」): remember the full
    // command composition (program name + each argument + directory), so the same combination is
    // approved directly next time. Programs that run in-project scripts are already restricted by the
    // confirmation dialog to session scope, so no extra check here.
    if (m_allowList && scope != CommandAllowScope::Once && !it->dangerous) {
        m_allowList->remember(it->program, it->args, it->workingDir, it->line,
                              it->resolvedProgram, scope);
    }

    // In-project python scripts / pytest modules: after checking "this run" (「本次运行」), changed
    // arguments no longer prompt
    if (!it->pythonKey.isEmpty() && scope != CommandAllowScope::Once && !it->dangerous)
        m_approvedPythonKeys.insert(it->pythonKey);

    startCommandProcess(id);
    showNextCommandApproval();
}

CommandRunner::CommandRun *CommandRunner::commandRun(const QString &id)
{
    const auto it = m_commandRuns.find(id);
    return it == m_commandRuns.end() ? nullptr : &it.value();
}

// Show one confirmation dialog at a time: the next appears only after the current head is
// confirmed or cancelled. Multiple commands needing confirmation queue up and are shown one by one;
// a pile of dialogs never appears at once (concurrency only happens among approved commands).
void CommandRunner::showNextCommandApproval()
{
    if (!m_commandApprovalHead.isEmpty())
        return; // a confirmation dialog is already open
    while (!m_commandApprovalQueue.isEmpty()) {
        const QString id = m_commandApprovalQueue.takeFirst();
        const CommandRun *run = commandRun(id);
        if (!run || !run->done)
            continue; // already cancelled or already started
        m_commandApprovalHead = id;
        emit commandApprovalRequested(run->line, run->workingDir, run->program, run->riskLevel,
                                      run->riskReason, run->purpose);
        return;
    }
}

void CommandRunner::startCommandProcess(const QString &id)
{
    CommandRun *run = commandRun(id);
    if (!run || !run->done || run->process)
        return;

    run->stdoutBuf.clear();
    run->stderrBuf.clear();
    run->stdoutSpill.reset();
    run->stderrSpill.reset();
    run->outputTruncated = false;
    run->processGroupId = 0;
    run->canceled = false;
    run->timedOut = false;

    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->setWorkingDirectory(run->workingDir);

    QString program = run->resolvedProgram;
    QStringList arguments = run->args;
    bool useSetsid = false;
#ifdef Q_OS_UNIX
    // setsid makes the command the leader of its own process group, so cancelling or timing out can
    // end its spawned children too
    const QString setsidPath = QStandardPaths::findExecutable(QStringLiteral("setsid"));
    if (!setsidPath.isEmpty()) {
        arguments.prepend(program);
        program = setsidPath;
        useSetsid = true;
    }
#endif

    run->process = process;
    // Signals are dispatched per command id, so concurrent runs do not cross into other commands
    connect(process, &QProcess::readyReadStandardOutput, this,
            [this, id]() { appendCommandOutput(id); });
    connect(process, &QProcess::readyReadStandardError, this,
            [this, id]() { appendCommandOutput(id); });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, id](int exitCode, QProcess::ExitStatus status) {
                finishCommand(id, exitCode, status);
            });

    process->start(program, arguments);
    // run_command has no interactive input channel: close the child's stdin right away so commands
    // that read standard input by mistake (e.g. badly split arguments, grep missing a file operand)
    // hit EOF and fail fast instead of hanging until the timeout.
    process->closeWriteChannel();
    const bool started = process->waitForStarted(5000);
    // waitForStarted may process events: a very short command can already have finished and
    // run finishCommand(), removing this node from m_commandRuns, so the earlier run pointer
    // would dangle. Look the id up again and confirm the node still owns the same process.
    run = commandRun(id);
    if (!run || run->process != process)
        return;
    if (!started) {
        run->process = nullptr;
        process->disconnect(this);
        process->deleteLater();
        auto done = std::move(run->done);
        run->done = nullptr;
        const QString prog = run->program;
        const QString line = run->line;
        m_commandRuns.remove(id);
        if (done) {
            done(QJsonObject{
                {QStringLiteral("error"),
                 QStringLiteral("cannot start command: ") + prog},
                {QStringLiteral("command"), line}});
        }
        return;
    }
#ifdef Q_OS_UNIX
    if (useSetsid)
        run->processGroupId = static_cast<qint64>(process->processId());
#endif

    run->timer = new QTimer(this);
    run->timer->setSingleShot(true);
    connect(run->timer, &QTimer::timeout, this, [this, id]() { onCommandTimeout(id); });
    run->timer->start(run->timeoutSec * 1000);
}

void CommandRunner::appendCommandOutput(const QString &id)
{
    CommandRun *run = commandRun(id);
    if (!run || !run->process)
        return;

    const QByteArray out = run->process->readAllStandardOutput();
    if (!out.isEmpty()) {
        appendStreamOutput(run->stdoutBuf, run->stdoutSpill, out, kMaxCommandStdoutBytes, false,
                           &run->outputTruncated, spillFilePath(id, QStringLiteral("stdout")));
    }

    const QByteArray err = run->process->readAllStandardError();
    if (!err.isEmpty()) {
        // Compiler/build errors cluster at the end of the output: keep the newest tail
        appendStreamOutput(run->stderrBuf, run->stderrSpill, err, kMaxCommandStderrBytes, true,
                           &run->outputTruncated, spillFilePath(id, QStringLiteral("stderr")));
    }
}

// A non-zero exit is not always a failure: diff/status/grep use the exit code to express
// "differences exist / no match". Explain it explicitly so neither the model nor the UI mistakes a
// diagnostic exit for a tool error.
QString CommandRunner::interpretExitCode(const QString &program, const QString &command,
                                         int exitCode)
{
    if (exitCode == 0)
        return QString();
    const QString base = program.section(QLatin1Char('/'), -1);
    if (base == QLatin1String("git") && exitCode == 1
        && (command.contains(QLatin1String(" diff")) || command.contains(QLatin1String(" status"))
            || command.contains(QLatin1String(" show"))))
        return QStringLiteral("exit 1 usually means differences or pending changes, not a failure");
    if ((base == QLatin1String("grep") || base == QLatin1String("rg")
         || base == QLatin1String("egrep") || base == QLatin1String("fgrep")
         || base == QLatin1String("ag"))
        && exitCode == 1)
        return QStringLiteral("no matches found");
    if ((base == QLatin1String("diff") || base == QLatin1String("cmp")) && exitCode == 1)
        return QStringLiteral("files differ");
    if (base == QLatin1String("ls") && exitCode == 2)
        return QStringLiteral("path is missing or not accessible");
    if ((base == QLatin1String("test") || base == QLatin1String("[")) && exitCode == 1)
        return QStringLiteral("condition is false");
    return QString();
}

void CommandRunner::finishCommand(const QString &id, int exitCode, QProcess::ExitStatus status)
{
    CommandRun *run = commandRun(id);
    if (!run || !run->process)
        return;

    QProcess *process = run->process;
    appendCommandOutput(id);

    if (run->timer) {
        run->timer->stop();
        run->timer->deleteLater();
        run->timer = nullptr;
    }

    run->process = nullptr;
    run->processGroupId = 0;
    process->disconnect(this);
    process->deleteLater();

    const bool canceled = run->canceled;
    const bool timedOut = run->timedOut;

    // Truncated full output has been spilled to disk: close the file and pass its path in the
    // result so the model can page through or search it instead of re-running the command.
    const QString stdoutFile =
        finalizeSpillFile(run->stdoutSpill, !canceled);
    const QString stderrFile =
        finalizeSpillFile(run->stderrSpill, !canceled);

    QJsonObject result{
        {QStringLiteral("command"), run->line},
        {QStringLiteral("program"), run->program},
        {QStringLiteral("workdir"), run->workingDir},
        {QStringLiteral("exit_code"), exitCode},
        {QStringLiteral("ok"), status == QProcess::NormalExit && exitCode == 0 && !timedOut},
        {QStringLiteral("timed_out"), timedOut},
        {QStringLiteral("stdout"), QString::fromUtf8(run->stdoutBuf)},
        {QStringLiteral("stderr"), QString::fromUtf8(run->stderrBuf)},
        {QStringLiteral("truncated"), run->outputTruncated},
        {QStringLiteral("read_only"), run->readOnly},
        {QStringLiteral("approval"),
         run->autoApproved ? QStringLiteral("auto") : QStringLiteral("manual")}};
    if (!stdoutFile.isEmpty())
        result.insert(QStringLiteral("stdout_file"), stdoutFile);
    if (!stderrFile.isEmpty())
        result.insert(QStringLiteral("stderr_file"), stderrFile);
    if (timedOut) {
        result.insert(QStringLiteral("note"),
                      QStringLiteral("command exceeded its timeout and was terminated"));
    }
    const QString interpretation =
        CommandRunner::interpretExitCode(run->program, run->line, exitCode);
    if (!interpretation.isEmpty()) {
        result.insert(QStringLiteral("interpretation"), interpretation);
        result.insert(QStringLiteral("expected_nonzero"), true);
    }
    if (run->outputTruncated) {
        const QString existing = result.value(QStringLiteral("note")).toString();
        QString truncNote =
            QStringLiteral("output was truncated (stdout keeps the first %1 KiB, stderr keeps the "
                           "last %2 KiB)")
                .arg(kMaxCommandStdoutBytes / 1024)
                .arg(kMaxCommandStderrBytes / 1024);
        if (!stdoutFile.isEmpty())
            truncNote += QStringLiteral("; full stdout saved to %1").arg(stdoutFile);
        if (!stderrFile.isEmpty())
            truncNote += QStringLiteral("; full stderr saved to %1").arg(stderrFile);
        if (!stdoutFile.isEmpty() || !stderrFile.isEmpty())
            truncNote += QStringLiteral(" (read with read_file offset/limit or grep/search_text "
                                        "instead of re-running the command)");
        else
            truncNote += QStringLiteral("; re-run a narrower or bounded command if you need the "
                                        "rest");
        result.insert(QStringLiteral("note"),
                      existing.isEmpty() ? truncNote
                                         : existing + QLatin1Char(' ') + truncNote);
    }

    auto done = std::move(run->done);
    run->done = nullptr;
    m_commandRuns.remove(id);
    if (canceled || !done)
        return;
    done(result);
}

void CommandRunner::onCommandTimeout(const QString &id)
{
    CommandRun *run = commandRun(id);
    if (!run || !run->process)
        return;
    run->timedOut = true;
    appendCommandOutput(id);
#ifdef Q_OS_UNIX
    if (run->processGroupId > 0)
        ::kill(-static_cast<pid_t>(run->processGroupId), SIGKILL);
#endif
    run->process->kill();
}

void CommandRunner::stopCommand(const QString &id, bool immediate)
{
    auto it = m_commandRuns.find(id);
    if (it == m_commandRuns.end())
        return;
    CommandRun run = std::move(it.value());
    m_commandRuns.erase(it);

    m_commandApprovalQueue.removeAll(id);
    if (m_commandApprovalHead == id)
        m_commandApprovalHead.clear();
    run.done = nullptr; // cancelled: the command result is no longer delivered

    // Cancelled command results are not delivered, so remove the spilled temporary output too
    finalizeSpillFile(run.stdoutSpill, false);
    finalizeSpillFile(run.stderrSpill, false);

    if (run.timer) {
        run.timer->stop();
        run.timer->deleteLater();
        run.timer = nullptr;
    }

    QProcess *process = run.process;
    if (!process)
        return;
    process->disconnect(this);
    const qint64 pgid = run.processGroupId;

#ifdef Q_OS_UNIX
    if (pgid > 0)
        ::kill(-static_cast<pid_t>(pgid), immediate ? SIGKILL : SIGTERM);
#endif
    if (immediate) {
        // There is no event loop during shutdown: after a hard kill the process must be reaped
        // synchronously, not just deleteLater'd before returning.
        process->kill();
        process->waitForFinished(kShutdownWaitMs);
        delete process;
        return;
    }

    process->terminate();

    // It is no longer in m_commandRuns: record it here so the destructor can still find the process and
    // wrap it up synchronously if the app exits within the 3-second grace period.
    m_dyingProcesses.append(process);

    // Give the command time to exit, then escalate to SIGKILL (never blocking the UI thread)
    QTimer::singleShot(3000, process, [process, pgid]() {
        if (process->state() == QProcess::NotRunning)
            return;
#ifdef Q_OS_UNIX
        if (pgid > 0)
            ::kill(-static_cast<pid_t>(pgid), SIGKILL);
#endif
        process->kill();
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process]() {
                m_dyingProcesses.removeAll(process);
                process->deleteLater();
            });
    if (process->state() == QProcess::NotRunning) {
        m_dyingProcesses.removeAll(process);
        process->deleteLater();
    }
}

void CommandRunner::stopAll(bool immediate)
{
    const QStringList ids = m_commandRuns.keys();
    for (const QString &id : ids)
        stopCommand(id, immediate);
    m_commandApprovalQueue.clear();
    m_commandApprovalHead.clear();
}

void CommandRunner::reapDyingProcesses()
{
    const QVector<QProcess *> dying = m_dyingProcesses;
    m_dyingProcesses.clear();
    for (QProcess *process : dying) {
        if (!process)
            continue;
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(kShutdownWaitMs);
        }
        delete process;
    }
}
