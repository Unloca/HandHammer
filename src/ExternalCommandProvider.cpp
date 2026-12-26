// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "ExternalCommandProvider.h"

#include "CommandRunner.h"
#include "SystemInfo.h"
#include "TaskStore.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPointer>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

#include <csignal>
#include <climits>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {

// Split a command line into "program + arguments", honoring single- and double-quoted arguments
// (Qt 5.12 has no QProcess::splitCommand)
QStringList splitCommand(const QString &command)
{
    QStringList parts;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool started = false; // keeps empty arguments such as ""

    for (const QChar ch : command) {
        if (inSingle) {
            if (ch == QLatin1Char('\''))
                inSingle = false;
            else
                current += ch;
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

// The external child's PATH may be shorter than a login shell's (missing /usr/local/bin,
// ~/.local/bin, etc.): only append the standard directories that are missing, never override
// the user's existing order
QString augmentedPath(const QString &existing)
{
    QStringList dirs;
    for (const QString &dir : existing.split(QLatin1Char(':'))) {
        if (!dir.isEmpty())
            dirs << dir;
    }
    const QStringList extra{
        QStringLiteral("/usr/local/bin"),
        QStringLiteral("/usr/bin"),
        QStringLiteral("/bin"),
        QDir(QDir::homePath()).filePath(QStringLiteral(".local/bin")),
    };
    for (const QString &dir : extra) {
        if (!dirs.contains(dir) && QDir(dir).exists())
            dirs << dir;
    }
    return dirs.join(QLatin1Char(':'));
}

// Insert the option before a trailing "-" (prompt comes from stdin) so the prompt still uses stdin
void insertBeforeStdinPrompt(QStringList &parts, const QString &option)
{
    const int dash = parts.indexOf(QStringLiteral("-"));
    if (dash >= 0)
        parts.insert(dash, option);
    else
        parts.append(option);
}

// traecli's resume subcommand rejects exec options such as --color/-s; drop them before resuming.
// The sandbox level is passed via `-c sandbox_mode=...` instead (resume supports that key).
// Both "--opt value" and "--opt=value" spellings are handled.
void removeOptionWithValue(QStringList &parts, const QString &option)
{
    for (int i = 0; i < parts.size();) {
        const QString &part = parts.at(i);
        if (part == option) {
            int count = 1;
            if (i + 1 < parts.size() && !parts.at(i + 1).startsWith(QLatin1Char('-')))
                count = 2;
            parts.erase(parts.begin() + i, parts.begin() + i + count);
            continue;
        }
        if (part.startsWith(option + QLatin1Char('='))) {
            parts.removeAt(i);
            continue;
        }
        ++i;
    }
}

// traecli stores rollouts in per-date directories: ~/.trae/cli/sessions/YYYY/MM/DD/
QString traecliSessionDir(const QDate &date)
{
    return QDir(QDir::homePath()).filePath(
        QStringLiteral(".trae/cli/sessions/%1/%2/%3")
            .arg(date.year(), 4, 10, QLatin1Char('0'))
            .arg(date.month(), 2, 10, QLatin1Char('0'))
            .arg(date.day(), 2, 10, QLatin1Char('0')));
}

// Traces are written to the session file as compact JSON: arguments and results keep a short
// excerpt, enough for review without bloating ai_sessions.json with a full stdout / diff.
constexpr int kTraecliTraceArgsChars = 300;
constexpr int kTraecliTraceExcerptChars = 400;

QString boundedTraceText(const QString &text, int limit)
{
    if (limit <= 0 || text.size() <= limit)
        return text;
    return text.left(limit) + QCoreApplication::translate("ExternalCommandProvider","…(truncated)");
}

// Whether the command contains shell control operators outside quotes (; | & newline backtick $( ).
// A compound script starting with ls but with semicolons/pipes cannot be normalized to list_files,
// otherwise the find/ps commands inside would disappear from the trace entirely.
bool traecliCompoundCommand(const QString &command)
{
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < command.size(); ++i) {
        const QChar ch = command.at(i);
        if (inSingle) {
            if (ch == QLatin1Char('\''))
                inSingle = false;
            continue;
        }
        if (inDouble) {
            if (ch == QLatin1Char('\\'))
                ++i;
            else if (ch == QLatin1Char('"'))
                inDouble = false;
            continue;
        }
        if (ch == QLatin1Char('\\')) {
            ++i;
            continue;
        }
        if (ch == QLatin1Char('\'')) {
            inSingle = true;
            continue;
        }
        if (ch == QLatin1Char('"')) {
            inDouble = true;
            continue;
        }
        if (ch == QLatin1Char(';') || ch == QLatin1Char('|') || ch == QLatin1Char('&')
            || ch == QLatin1Char('\n') || ch == QLatin1Char('`'))
            return true;
        if (ch == QLatin1Char('$') && i + 1 < command.size()
            && command.at(i + 1) == QLatin1Char('('))
            return true;
    }
    return false;
}

// item.duration is {secs, nanos}; fall back to -1 when the event stream omits it so the UI shows no elapsed time.
qint64 traecliItemDurationMs(const QJsonObject &item)
{
    const QJsonValue duration = item.value(QStringLiteral("duration"));
    if (duration.isObject()) {
        const QJsonObject object = duration.toObject();
        if (object.contains(QStringLiteral("secs"))
            || object.contains(QStringLiteral("nanos"))) {
            const qint64 secs = qint64(object.value(QStringLiteral("secs")).toDouble());
            const qint64 nanos = qint64(object.value(QStringLiteral("nanos")).toDouble());
            return qMax<qint64>(0, secs * 1000 + nanos / 1000000);
        }
    }
    const QJsonValue durationMs = item.value(QStringLiteral("duration_ms"));
    if (durationMs.isDouble())
        return qMax<qint64>(0, qint64(durationMs.toDouble()));
    const QJsonValue elapsedMs = item.value(QStringLiteral("elapsed_ms"));
    if (elapsedMs.isDouble())
        return qint64(elapsedMs.toDouble());
    return -1;
}

// The command field may be a string, or ["/bin/bash","-lc","script"].
// For the array form take the script itself, so each trace does not repeat /bin/bash -lc.
QString traecliCommandText(const QJsonObject &item)
{
    QString command;
    const QJsonValue value = item.value(QStringLiteral("command"));
    if (value.isString()) {
        command = value.toString();
    } else if (value.isArray()) {
        QStringList parts;
        const QJsonArray array = value.toArray();
        for (const QJsonValue &part : array)
            parts.append(part.toString());
        if (parts.size() >= 3
            && (parts.at(0).endsWith(QLatin1String("bash"))
                || parts.at(0).endsWith(QLatin1String("sh"))
                || parts.at(0).endsWith(QLatin1String("zsh")))
            && (parts.at(1) == QLatin1String("-lc") || parts.at(1) == QLatin1String("-c"))) {
            command = parts.mid(2).join(QLatin1Char(' '));
        } else {
            command = parts.join(QLatin1Char(' '));
        }
    }
    if (command.isEmpty())
        command = item.value(QStringLiteral("command_line")).toString();
    if (command.isEmpty() && item.value(QStringLiteral("argv")).isArray()) {
        QStringList parts;
        const QJsonArray array = item.value(QStringLiteral("argv")).toArray();
        for (const QJsonValue &part : array)
            parts.append(part.toString());
        command = parts.join(QLatin1Char(' '));
    }
    return command.simplified();
}

// traecli also wraps Read/Grep as command_execution, with parsed_cmd naming the real action.
// Normalize to this project's tool names so a summary never reports 「读文件」 as 「执行命令」.
QString traecliParsedType(const QJsonObject &item)
{
    const QJsonArray parsed = item.value(QStringLiteral("parsed_cmd")).toArray();
    if (parsed.isEmpty())
        return QString();
    return parsed.first().toObject().value(QStringLiteral("type")).toString();
}

QString traecliToolName(const QJsonObject &item)
{
    const QString type = traecliParsedType(item);
    const QString commandText = traecliCommandText(item);
    const bool compound = traecliCompoundCommand(commandText);
    // A compound script is not plain list_files even if it starts with ls: keep run_command and
    // the full command, otherwise bundled find/ps/pipe actions would be hidden.
    if (compound)
        return QStringLiteral("run_command");
    if (type == QLatin1String("read"))
        return QStringLiteral("read_file");
    if (type == QLatin1String("list_files"))
        return QStringLiteral("list_files");
    if (type == QLatin1String("search"))
        return QStringLiteral("search_text");
    if (!type.isEmpty())
        return QStringLiteral("run_command");

    // Some --json events lack parsed_cmd, but command[0] keeps the tool name ("Read"/"Grep").
    // Normalize on that, otherwise file reads and searches are all logged as run_command.
    QString head;
    const QJsonArray command = item.value(QStringLiteral("command")).toArray();
    if (!command.isEmpty())
        head = command.first().toString().trimmed();
    if (head.isEmpty())
        head = commandText.section(QLatin1Char(' '), 0, 0);
    const QString lower = head.toLower();
    if (lower == QLatin1String("read") || lower == QLatin1String("read_file"))
        return QStringLiteral("read_file");
    if (lower == QLatin1String("grep") || lower == QLatin1String("glob")
        || lower == QLatin1String("search") || lower == QLatin1String("search_text"))
        return QStringLiteral("search_text");
    if (lower == QLatin1String("list") || lower == QLatin1String("ls")
        || lower == QLatin1String("list_files"))
        return QStringLiteral("list_files");
    return QStringLiteral("run_command");
}

#ifdef Q_OS_LINUX
struct TraecliProcStat
{
    qint64 ppid = 0;
    qint64 pgrp = 0;
};

bool readTraecliProcStat(qint64 pid, TraecliProcStat *stat)
{
    QFile file(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = file.readAll();
    // comm may contain spaces and parentheses: split fields after the last ')' (state ppid pgrp ...)
    const int close = data.lastIndexOf(')');
    if (close < 0)
        return false;
    const QList<QByteArray> tail = data.mid(close + 2).split(' ');
    if (tail.size() < 3)
        return false;
    bool okPpid = false;
    bool okPgrp = false;
    stat->ppid = tail.at(1).toLongLong(&okPpid);
    stat->pgrp = tail.at(2).toLongLong(&okPgrp);
    return okPpid && okPgrp;
}

// Killing -traecli_pgid alone is not enough: the CLI's shell tool/background tasks put commands in new
// process groups or even new sessions, so after traecli exits first they get reparented to init and keep
// running (leftover whole-disk find comes from this). Therefore collect the whole descendant tree by PPID
// before signaling, and clean up by pid and each process group.
ExternalKillTree collectTraecliDescendants(qint64 rootPid, qint64 rootPgrp)
{
    ExternalKillTree tree;
    if (rootPid <= 0)
        return tree;
    QHash<qint64, QVector<qint64>> children;
    QHash<qint64, qint64> pgrpOf;
    const QDir procDir(QStringLiteral("/proc"));
    const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : entries) {
        bool ok = false;
        const qint64 pid = name.toLongLong(&ok);
        if (!ok || pid <= 0)
            continue;
        TraecliProcStat stat;
        if (!readTraecliProcStat(pid, &stat))
            continue;
        children[stat.ppid].append(pid);
        pgrpOf.insert(pid, stat.pgrp);
    }
    const qint64 selfPid = static_cast<qint64>(::getpid());
    const qint64 selfPgrp = static_cast<qint64>(::getpgrp());
    QVector<qint64> pending{rootPid};
    QSet<qint64> seen;
    while (!pending.isEmpty()) {
        const qint64 parent = pending.takeFirst();
        const QVector<qint64> kids = children.value(parent);
        for (qint64 child : kids) {
            if (child == selfPid || seen.contains(child))
                continue;
            seen.insert(child);
            pending.append(child);
            tree.pids.append(child);
            const qint64 pgrp = pgrpOf.value(child, 0);
            if (pgrp > 0 && pgrp != selfPgrp && pgrp != rootPgrp
                && !tree.groups.contains(pgrp))
                tree.groups.append(pgrp);
        }
    }
    return tree;
}

void signalTraecliTree(const ExternalKillTree &tree, int sig)
{
    for (qint64 pgrp : tree.groups)
        ::kill(-static_cast<pid_t>(pgrp), sig);
    for (qint64 pid : tree.pids)
        ::kill(static_cast<pid_t>(pid), sig);
}
#endif

// A single file_change entry. changes is an array in --json events and a
// path-keyed object in rollout/TUI; both shapes restore to the same list.
struct TraecliFileChange
{
    QString path;
    QString kind;
    QString diff;
};

QVector<TraecliFileChange> traecliFileChanges(const QJsonObject &item)
{
    QVector<TraecliFileChange> changes;
    const auto append = [&changes](const QString &key, const QJsonObject &change) {
        TraecliFileChange entry;
        entry.path = change.value(QStringLiteral("path")).toString();
        if (entry.path.isEmpty())
            entry.path = key;
        entry.kind = change.value(QStringLiteral("kind")).toString();
        if (entry.kind.isEmpty())
            entry.kind = change.value(QStringLiteral("type")).toString();
        entry.diff = change.value(QStringLiteral("unified_diff")).toString();
        if (!entry.path.isEmpty())
            changes.append(entry);
    };

    const QJsonValue value = item.value(QStringLiteral("changes"));
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it)
            append(it.key(), it.value().toObject());
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const QJsonValue &change : array)
            append(QString(), change.toObject());
    }
    return changes;
}

// Count added/removed lines from the unified diff; skip +++/--- headers, which would add two per file.
void countChangedLines(const QString &diff, int *added, int *removed)
{
    *added = 0;
    *removed = 0;
    const QStringList lines = diff.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1String("+++ ")) || line.startsWith(QLatin1String("--- ")))
            continue;
        if (line.startsWith(QLatin1Char('+')))
            ++*added;
        else if (line.startsWith(QLatin1Char('-')))
            ++*removed;
    }
}

// Time granted to traecli to exit on its own after turn.completed. Normally it exits within a
// few hundred ms; but if the agent left a background shell task running, the tool keeps the
// process alive, and we cannot wait forever here.
constexpr int kFinishGraceMs = 5000;

// Extra grace the tool-phase watchdog leaves on top of the shell timeout: gives traecli time to
// report its own completion/failure event, avoiding a same-instant false kill; only finishes
// the turn when the event stream lost item.completed.
constexpr int kToolTimeoutGraceMs = 5000;

// This many consecutive tool calls with no file change at all: most likely spinning in place, so
// auto-resuming after a timeout would just burn another round of tokens; skip auto-resume and
// hand the decision back to the user.
constexpr int kNoProgressToolThreshold = 120;

// In traecli mode every turn is a separate process, so the model never receives async notices
// from a later turn. State this protocol at the top of the prompt so it does not arm
// monitors/background waiters expecting a callback on 「完成时会收到回调」.
// Long scripts must be waited on in the foreground: HandHammer does not cut a turn off by
// idle/total time while a tool is running, so unattended builds and flashes run to completion.
QString traecliTurnProtocol(int timeoutSec)
{
    return QStringLiteral(
               "[Execution protocol]\n"
               "This request runs as a single non-interactive turn in a fresh process. After your "
               "final message the process may be terminated; no asynchronous notification or "
               "background callback can reach a later turn. Do not start background monitors/waiters "
               "expecting to be notified later. Run build/test/script commands in the foreground and "
               "wait for them to finish: while a tool is running, HandHammer keeps this turn alive, "
               "and a single shell command may run for up to %1 seconds. Only if a job is expected to "
               "exceed that limit, start it detached (setsid/nohup) and report its PID and log path in "
               "your final message. Short commands can be polled within this turn.\n"
               "[End of execution protocol]\n\n")
        .arg(qMax(1, timeoutSec));
}

// Grace period for the child to answer SIGTERM on cancel; then escalate to SIGKILL (never blocks the UI)
constexpr int kCancelGraceMs = 3000;

// Cap for the synchronous wait on child death at exit; after SIGKILL this returns in ms
constexpr int kShutdownWaitMs = 1500;

// After a transient network/sign-in failure, leave a little time for the old process and
// connections to wrap up before replaying the same request
constexpr int kRetryDelayMs = 2000;

// External event command lines may be wrapped by cd/for: judge only by the last top-level
// command segment, so "diagnostic non-zero" exits of diff/grep/git no longer show as failed
// in the trace. Do not scan the whole command for pgrep/which, or a compound command where
// pgrep finds nothing first and something later really fails would be misjudged.
QString interpretTraecliExit(const QString &command, int exitCode)
{
    if (exitCode == 0 || command.trimmed().isEmpty())
        return QString();

    const QStringList segments =
        command.split(QRegularExpression(QStringLiteral("[;\\n]|&&|\\|\\|")), Qt::SkipEmptyParts);
    const QString last = (segments.isEmpty() ? command : segments.last()).trimmed();
    const QString base = QFileInfo(last.section(QLatin1Char(' '), 0, 0)).fileName();

    // `diff ... && echo ...`: when diff reports differences echo does not run, the exit code is diff's
    if ((base == QLatin1String("echo") || base == QLatin1String("printf")
         || base == QLatin1String("true") || base == QLatin1String(":"))
        && command.contains(QLatin1String("diff ")))
        return QStringLiteral("files differ");

    const QString meaning = CommandRunner::interpretExitCode(base, last, exitCode);
    if (!meaning.isEmpty())
        return meaning;
    if (exitCode == 1 && (base == QLatin1String("which") || base == QLatin1String("command")))
        return QStringLiteral("program not found (diagnostic)");
    // A heredoc simplified into one line loses its newline: `... EOF which x` tails fall here
    if (exitCode == 1) {
        const int which = command.lastIndexOf(QLatin1String("which "));
        if (which >= 0) {
            const QString tail = command.mid(which);
            if (!tail.contains(QLatin1Char(';')) && !tail.contains(QLatin1String("&&"))
                && !tail.contains(QLatin1String("||")))
                return QStringLiteral("program not found (diagnostic)");
        }
    }
    if (exitCode == 1 && base == QLatin1String("pgrep"))
        return QStringLiteral("no matching process");
    return QString();
}

// Only "transient" errors qualify for automatic retry: sign-in checks, DNS/connection,
// gateway timeouts, etc.
bool isTransientNetworkError(const QString &text)
{
    const QString lower = text.toLower();
    static const char *const patterns[] = {
        "checklogin", "error sending request", "failed before model fetch",
        "connection refused", "connection reset", "connection timed out",
        "could not connect", "network", "temporarily unavailable",
        "econnreset", "econnrefused", "enotfound", "timed out", "timeout",
        " 502", " 503", " 504"
    };
    for (const char *pattern : patterns) {
        if (lower.contains(QLatin1String(pattern)))
            return true;
    }
    return false;
}

} // namespace

ExternalCommandProvider::ExternalCommandProvider(QObject *parent)
    : AiProvider(parent)
{
}

ExternalCommandProvider::~ExternalCommandProvider()
{
    // The event loop has already stopped in the destructor, so the 3 s fallback timer never fires:
    // the current process must be terminated synchronously, and cancelled processes that are still
    // exiting reaped as well, otherwise QProcess is destroyed by its parent while Running
    // ("QProcess: Destroyed while process ... is still running").
    if (m_proc)
        stopProcess(true);
    reapDying();
}

QString ExternalCommandProvider::Config::sandboxModeName(SandboxMode mode)
{
    switch (mode) {
    case SandboxMode::ReadOnly:
        return QStringLiteral("read-only");
    case SandboxMode::DangerFullAccess:
        return QStringLiteral("danger-full-access");
    case SandboxMode::WorkspaceWrite:
        break;
    }
    return QStringLiteral("workspace-write");
}

ExternalCommandProvider::Config::SandboxMode
ExternalCommandProvider::Config::sandboxModeFromName(const QString &name)
{
    if (name.compare(QLatin1String("read-only"), Qt::CaseInsensitive) == 0)
        return SandboxMode::ReadOnly;
    if (name.compare(QLatin1String("danger-full-access"), Qt::CaseInsensitive) == 0)
        return SandboxMode::DangerFullAccess;
    return SandboxMode::WorkspaceWrite;
}

ExternalCommandProvider::Config::SandboxMode ExternalCommandProvider::effectiveSandboxMode() const
{
    const QStringList parts = splitCommand(m_config.command);
    for (int i = 0; i < parts.size(); ++i) {
        const QString &part = parts.at(i);
        if (part == QLatin1String("-y")
            || part == QLatin1String("--dangerously-bypass-approvals-and-sandbox")) {
            return Config::SandboxMode::DangerFullAccess;
        }
        QString value;
        if (part == QLatin1String("-s") || part == QLatin1String("--sandbox")) {
            if (i + 1 < parts.size())
                value = parts.at(i + 1);
        } else if (part.startsWith(QLatin1String("--sandbox="))) {
            value = part.mid(QStringLiteral("--sandbox=").size());
        } else if (part.startsWith(QLatin1String("-s="))) {
            value = part.mid(QStringLiteral("-s=").size());
        }
        if (!value.isEmpty())
            return Config::sandboxModeFromName(value);
    }
    return m_config.sandboxMode;
}

// Per-shell-tool timeout cap: an explicit --shell-tool-timeout on the command line wins;
// otherwise follow the per-turn timeoutSec (startRequest passes the same value to traecli).
int ExternalCommandProvider::effectiveShellToolTimeoutSec() const
{
    const QStringList parts = splitCommand(m_config.command);
    QString value;
    for (int i = 0; i < parts.size(); ++i) {
        const QString &part = parts.at(i);
        if (part == QLatin1String("--shell-tool-timeout")) {
            if (i + 1 < parts.size())
                value = parts.at(i + 1);
            break;
        }
        if (part.startsWith(QLatin1String("--shell-tool-timeout="))) {
            value = part.mid(QStringLiteral("--shell-tool-timeout=").size());
            break;
        }
    }
    if (!value.isEmpty()) {
        QString digits = value;
        if (digits.endsWith(QLatin1Char('s'), Qt::CaseInsensitive))
            digits.chop(1);
        bool ok = false;
        const int seconds = digits.toInt(&ok);
        if (ok && seconds > 0)
            return seconds;
    }
    return m_config.timeoutSec > 0 ? m_config.timeoutSec : 1800;
}

QString ExternalCommandProvider::lastEventLabel() const
{
    if (m_lastTraecliEvent.isEmpty())
        return tr("None");
    QString label;
    const QString &event = m_lastTraecliEvent;
    if (event == QLatin1String("thread.started"))
        label = tr("Session established");
    else if (event == QLatin1String("token_usage_record")
             || event == QLatin1String("token_count"))
        label = tr("Usage record received");
    else if (event == QLatin1String("turn.completed"))
        label = tr("This turn completed");
    else if (event == QLatin1String("turn.failed"))
        label = tr("This turn failed");
    else if (event == QLatin1String("error"))
        label = tr("The external command reported an error");
    else if (event == QLatin1String("item.started/command_execution"))
        label = tr("Started running a command");
    else if (event == QLatin1String("item.completed/command_execution"))
        label = tr("Command completed");
    else if (event == QLatin1String("item.started/file_change"))
        label = tr("Started modifying files");
    else if (event == QLatin1String("item.completed/file_change"))
        label = tr("File changes completed");
    else if (event == QLatin1String("item.started/agent_message")
             || event == QLatin1String("item.completed/agent_message"))
        label = tr("Reply received");
    else if (event == QLatin1String("item.started/reasoning")
             || event == QLatin1String("item.completed/reasoning"))
        label = tr("Model is thinking");
    else if (event == QLatin1String("item.started/task_notification")
             || event == QLatin1String("item.completed/task_notification"))
        label = tr("Background task notification");
    else
        label = event;
    if (!m_lastTraecliDetail.isEmpty())
        label += QStringLiteral(" · ") + m_lastTraecliDetail;
    return label;
}

QString ExternalCommandProvider::turnStatsSummary() const
{
    const int total = m_turnPromptTokens + m_turnCompletionTokens;
    const qint64 elapsedSec = m_turnStartedAtMs > 0
        ? (QDateTime::currentMSecsSinceEpoch() - m_turnStartedAtMs) / 1000
        : 0;
    return tr("Consumed tokens %1 (input %2 / output %3) · %4 model calls · %5 tools · %6 seconds elapsed")
        .arg(total)
        .arg(m_turnPromptTokens)
        .arg(m_turnCompletionTokens)
        .arg(m_turnModelCalls)
        .arg(m_turnToolCalls)
        .arg(elapsedSec);
}

void ExternalCommandProvider::noteToolCompleted(bool wroteFiles)
{
    ++m_toolCallCount;
    if (wroteFiles) {
        // A file change means progress; reset the no-progress counter
        m_toolCallsAtLastWrite = m_toolCallCount;
        m_noProgressWarned = false;
        return;
    }
    const int toolsSinceWrite = m_toolCallCount - m_toolCallsAtLastWrite;
    if (!m_noProgressWarned && toolsSinceWrite >= kNoProgressToolThreshold) {
        m_noProgressWarned = true;
        emit notice(tr("%1 consecutive tool calls without any file change; if this turn times out, it will not auto-resume")
                        .arg(toolsSinceWrite));
    }
}

AiCapabilities ExternalCommandProvider::capabilities() const
{
    AiCapabilities caps;
    // traecli's default permission already allows reading and writing the workspace
    // (--permission-mode default); only an explicit read-only means the workspace is untouched.
    const bool traecliMode =
        m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0;
    caps.writesWorkspace =
        traecliMode ? effectiveSandboxMode() != Config::SandboxMode::ReadOnly : true;
    // In traecli mode token usage is read back from the event stream/rollout
    caps.usageReport = traecliMode;
    // Tool execution, budgets and suspend/resume all live inside the child process; HandHammer
    // only observes the boundaries of one request.
    caps.checkpoint = AiCapabilities::Checkpoint::PerRequest;
    return caps;
}

QString ExternalCommandProvider::decode(const QByteArray &data) const
{
    const bool local = m_config.encoding.compare(QLatin1String("local8bit"), Qt::CaseInsensitive) == 0;
    return local ? QString::fromLocal8Bit(data) : QString::fromUtf8(data);
}

QByteArray ExternalCommandProvider::encode(const QString &text) const
{
    const bool local = m_config.encoding.compare(QLatin1String("local8bit"), Qt::CaseInsensitive) == 0;
    return local ? text.toLocal8Bit() : text.toUtf8();
}

void ExternalCommandProvider::send(const AiRequest &request)
{
    // Automatic retry replays the same request; a new user request cancels a pending retry.
    // While the previous request is still running, keep its m_lastRequest so it is not
    // overwritten by the new request.
    if (!m_proc)
        m_lastRequest = request;
    m_retryUsed = false;
    m_retryPending = false;
    m_autoResumeUsed = false;
    m_autoResumePending = false;
    startRequest(request, true);
}

void ExternalCommandProvider::startRequest(const AiRequest &request, bool newTurn)
{
    if (m_proc) {
        emit failed(tr("The previous request is still running"));
        return;
    }
    if (m_config.command.trimmed().isEmpty()) {
        emit failed(tr("No external command configured; set one in AI Settings"));
        return;
    }

    QStringList parts = splitCommand(m_config.command);
    if (parts.isEmpty()) {
        emit failed(tr("The external command is empty"));
        return;
    }
    QString program = parts.takeFirst();
    const bool traecliMode =
        m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0;

    // Task-level accumulation: reuse the task_id from the session, create one if missing, and
    // write it to TaskStore when the turn ends
    m_taskId.clear();
    m_sessionId = request.sessionId.trimmed();
    m_projectRoot.clear();
    m_taskTitle.clear();
    if (traecliMode && !request.projectRoot.trimmed().isEmpty()) {
        m_projectRoot = request.projectRoot;
        m_taskId = request.taskId.trimmed();
        if (m_taskId.isEmpty())
            m_taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_taskTitle = request.prompt.simplified().left(80);
    }

    // Outside a Git repository traecli refuses to run ("Not inside a trusted directory"), while the
    // AI panel may issue requests from any project directory, so add the skip-check flag
    // automatically; do not duplicate it when the user configured it explicitly
    if (traecliMode && !parts.contains(QStringLiteral("--skip-git-repo-check")))
        insertBeforeStdinPrompt(parts, QStringLiteral("--skip-git-repo-check"));

    // Built-in TRAE CLI model chosen in the UI: append --model <name> and let the CLI route by name.
    // Applies to the traecli program only; custom commands may not support the option, so never
    // append it blindly.
    const QString model = m_config.model.trimmed();
    const bool traecliProgram =
        QFileInfo(program).fileName().contains(QStringLiteral("traecli"), Qt::CaseInsensitive);
    if (traecliMode && traecliProgram && !model.isEmpty()) {
        bool modelInCommand = false;
        for (const QString &part : parts) {
            if (part == QLatin1String("-m") || part == QLatin1String("--model")
                || part.startsWith(QLatin1String("model="))) {
                modelInCommand = true;
                break;
            }
        }
        if (!modelInCommand) {
            // Both inserts land before the trailing "-": option name first, then its value,
            // keeping the --model <name> order
            insertBeforeStdinPrompt(parts, QStringLiteral("--model"));
            insertBeforeStdinPrompt(parts, model);
        }
    }

    // traecli's own hard shell timeout: HandHammer pauses idle timing while a tool runs, so the
    // CLI must still be able to kill a runaway command; the value matches the per-turn absolute cap.
    // Do not duplicate it when the user already configured it (including --shell-tool-timeout=...).
    if (traecliMode && traecliProgram && m_config.timeoutSec > 0) {
        bool hasShellTimeout = false;
        for (const QString &part : parts) {
            if (part == QLatin1String("--shell-tool-timeout")
                || part.startsWith(QLatin1String("--shell-tool-timeout="))) {
                hasShellTimeout = true;
                break;
            }
        }
        if (!hasShellTimeout) {
            insertBeforeStdinPrompt(parts, QStringLiteral("--shell-tool-timeout"));
            insertBeforeStdinPrompt(parts, QStringLiteral("%1s").arg(m_config.timeoutSec));
        }
    }

    // traecli's three permission levels map directly to -s/--sandbox; when the command already
    // sets a sandbox flag the command line wins (a user preset may pin its own permission).
    const Config::SandboxMode sandboxMode = effectiveSandboxMode();
    if (traecliMode && sandboxMode != Config::SandboxMode::WorkspaceWrite) {
        bool hasSandboxArg = false;
        for (const QString &part : parts) {
            if (part == QLatin1String("-s") || part == QLatin1String("--sandbox")
                || part.startsWith(QLatin1String("--sandbox="))
                || part.startsWith(QLatin1String("-s="))
                || part == QLatin1String("-y")
                || part == QLatin1String("--dangerously-bypass-approvals-and-sandbox")) {
                hasSandboxArg = true;
                break;
            }
        }
        if (!hasSandboxArg) {
            insertBeforeStdinPrompt(parts, QStringLiteral("-s"));
            insertBeforeStdinPrompt(parts, Config::sandboxModeName(sandboxMode));
        }
    }

    // Native session resume: if the previous turn established a traecli session whose rollout still
    // exists, switch to `exec resume <thread-id>` to keep the full tool trace and avoid having a
    // new process re-read the files.
    // resume has no -s, but accepts `-c sandbox_mode=...`, so all three levels can resume.
    bool resumeTraecli = false;
    const bool resumeWanted = traecliMode && traecliProgram
        && !request.externalSessionId.isEmpty();
    if (resumeWanted && traecliSessionExists(request.externalSessionId)) {
        const int execIndex = parts.indexOf(QStringLiteral("exec"));
        if (execIndex >= 0) {
            removeOptionWithValue(parts, QStringLiteral("--color"));
            removeOptionWithValue(parts, QStringLiteral("-s"));
            removeOptionWithValue(parts, QStringLiteral("--sandbox"));
            bool hasSandboxConfig = false;
            for (const QString &part : parts) {
                if (part.contains(QLatin1String("sandbox_mode"))) {
                    hasSandboxConfig = true;
                    break;
                }
            }
            if (!hasSandboxConfig) {
                // Restore the same level through the config key, so read-only is no longer forced
                // back to 「新会话 + 文本历史」
                insertBeforeStdinPrompt(parts, QStringLiteral("-c"));
                insertBeforeStdinPrompt(
                    parts, QStringLiteral("sandbox_mode=\"%1\"")
                               .arg(Config::sandboxModeName(sandboxMode)));
            }
            // Full access still uses -y: it skips approval and matches the previous behavior
            if (sandboxMode == Config::SandboxMode::DangerFullAccess
                && !parts.contains(QStringLiteral("-y"))
                && !parts.contains(QStringLiteral("--dangerously-bypass-approvals-and-sandbox"))) {
                insertBeforeStdinPrompt(parts, QStringLiteral("-y"));
            }
            // Both inserts land after exec: subcommand first, then the session id, giving exec resume <id>
            parts.insert(execIndex + 1, request.externalSessionId);
            parts.insert(execIndex + 1, QStringLiteral("resume"));
            resumeTraecli = true;
        }
    } else if (resumeWanted) {
        // The rollout is gone: say plainly that this turn resends the history instead of silently raising cost
        emit status(tr("The previous traecli session expired; resending the conversation context this"
                       " round"));
    }
    m_resumeTraecli = resumeTraecli;
    m_resumeSessionId = resumeTraecli ? request.externalSessionId : QString();

    m_canceled = false;
    m_failed = false;
    m_traecliAnswered = false;
    m_traecliTurnCompleted = false;
    m_traecliThinking = false;
    m_traecliRunningTools = 0;
    m_traecliTimeoutRemainingMs = -1;
    m_traecliFinishing = false;
    m_traecliThreadId.clear();
    m_traecliCommandStates.clear();
    m_traecliItemStartedMs.clear();
    m_traecliBackgroundedCommands.clear();
    m_startedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_usagePromptTokens = 0;
    m_usageCompletionTokens = 0;
    m_usageCachedTokens = 0;
    m_usageModelCalls = 0;
    m_toolCallCount = 0;
    m_usageEmitted = false;
    m_usageReportedPromptTokens = 0;
    m_usageReportedCompletionTokens = 0;
    m_usageReportedCachedTokens = 0;
    m_usageReportedModelCalls = 0;
    m_usageReportedToolCalls = 0;
    m_usageReportedWallMs = 0;
    m_taskRunCounted = false;
    m_toolCallsAtLastWrite = 0;
    m_noProgressWarned = false;
    // Whole-turn totals only reset when the user starts a new request; auto-resume/retry belong
    // to the same turn and keep accumulating
    if (newTurn) {
        m_turnStartedAtMs = m_startedAtMs;
        m_turnPromptTokens = 0;
        m_turnCompletionTokens = 0;
        m_turnModelCalls = 0;
        m_turnToolCalls = 0;
    }
    m_rolloutStartOffset = 0;
    m_rolloutStartPath.clear();
    m_rolloutResolvedThreadId.clear();
    m_rolloutResolvedPath.clear();
    m_rolloutUsagePath.clear();
    m_rolloutUsageOffset = 0;
    m_rolloutUsageStarted = false;
    m_rolloutUsageSeeded = false;
    m_lastTraecliEvent.clear();
    m_lastTraecliDetail.clear();
    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();

    // resume reuses the same rollout file: remember its size before launch and only count the
    // appended part when reading back
    if (resumeTraecli) {
        m_rolloutStartPath = traecliRolloutPath(request.externalSessionId);
        if (!m_rolloutStartPath.isEmpty())
            m_rolloutStartOffset = QFileInfo(m_rolloutStartPath).size();
    }

    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString &item : m_config.env) {
        const int eq = item.indexOf(QLatin1Char('='));
        if (eq > 0)
            env.insert(item.left(eq).trimmed(), item.mid(eq + 1));
    }
#ifdef Q_OS_UNIX
    env.insert(QStringLiteral("PATH"), augmentedPath(env.value(QStringLiteral("PATH"))));
#endif
    m_proc->setProcessEnvironment(env);

    QString workDir = m_config.workingDir.trimmed();
    if (workDir.isEmpty())
        workDir = request.projectRoot;
    if (!workDir.isEmpty())
        m_proc->setWorkingDirectory(workDir);

#ifdef Q_OS_UNIX
    // Use setsid so the command leads its own process group: cancelling can then take down the
    // whole group at once, instead of leaving traecli's spawned shell subtasks running in background
    const QString setsidPath = QStandardPaths::findExecutable(QStringLiteral("setsid"));
    if (!setsidPath.isEmpty()) {
        parts.prepend(program);
        program = setsidPath;
    }
#endif

    connect(m_proc, &QProcess::readyReadStandardOutput, this,
            &ExternalCommandProvider::handleStdout);
    connect(m_proc, &QProcess::readyReadStandardError, this,
            &ExternalCommandProvider::handleStderr);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            &ExternalCommandProvider::onFinished);

    m_proc->start(program, parts);
    if (!m_proc->waitForStarted(5000)) {
        emit failed(tr("Cannot start command: %1").arg(m_config.command));
        teardown();
        return;
    }
#ifdef Q_OS_UNIX
    // setsid execs directly, so the child itself leads the new group and its pgid equals its pid
    m_processGroupId = static_cast<qint64>(m_proc->processId());
#endif

    // One request per run: close the write channel after the prompt so the child sees EOF and finishes
    const bool plain = m_config.requestMode.compare(QLatin1String("plain"), Qt::CaseInsensitive) == 0
                       || m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0;
    if (plain) {
        // Plain-text prompt (plain and traecli modes get the same input; only output parsing differs)
        QString payload;
        if (traecliMode)
            payload += traecliTurnProtocol(m_config.timeoutSec);
        // On the first turn of a new session, write this machine's tool capabilities into the
        // prompt: the external CLI cannot see HandHammer's system_info, so telling it about
        // missing tools and GUI limits up front avoids repeated trial and error; resume keeps
        // the first-turn context, so it is not sent again
        if (!resumeTraecli) {
            const QString envSummary = toolEnvironmentSummary(collectToolEnvironment());
            if (!envSummary.isEmpty())
                payload += envSummary + QStringLiteral("\n\n");
        }
        // When resuming, the CLI already holds the full session and tool trace; re-sending the text
        // history would be billed twice, and could bring back reverted/compacted content
        if (!resumeTraecli && !request.history.isEmpty()) {
            // External commands start a fresh process every turn: the session history is spliced into
            // the prompt so the model can resolve references such as 「按此方案实现」.
            // Like the tool conventions, the skeleton stays English so no model-only entries are
            // added to the translation files.
            payload += QStringLiteral(
                "Below is the earlier conversation in this session. Use it as context for the "
                "final user message.\n");
            for (const AiHistoryEntry &entry : request.history) {
                const bool assistant = entry.role == QLatin1String("assistant");
                QString body = entry.text.trimmed();
                if (entry.tools.isEmpty() && !entry.meta.isEmpty()) {
                    if (!body.isEmpty())
                        body += QStringLiteral("\n");
                    body += QStringLiteral("[actions this answer performed]\n") + entry.meta;
                }
                if (body.isEmpty() && entry.tools.isEmpty())
                    continue;
                payload += QStringLiteral("\n### ")
                           + (assistant ? QStringLiteral("Assistant") : QStringLiteral("User"))
                           + QLatin1Char('\n') + body + QLatin1Char('\n');
                // Flatten structured tool calls into one line, keeping arguments and results so
                // external backends do not lose execution details
                for (const AiHistoryToolCall &call : entry.tools)
                    payload += QStringLiteral("- ") + historyToolCallLine(call) + QLatin1Char('\n');
            }
            payload += QStringLiteral("\n### Current user message\n");
        }
        payload += request.prompt;
        if (!request.files.isEmpty()) {
            payload += QStringLiteral("\n\n");
            for (const auto &file : request.files)
                payload += QStringLiteral("--- %1 ---\n%2\n").arg(file.first, file.second);
        }
        if (!payload.endsWith(QLatin1Char('\n')))
            payload += QLatin1Char('\n');
        m_proc->write(encode(payload));
        m_proc->closeWriteChannel();
    } else {
        QJsonObject object;
        object.insert(QStringLiteral("type"), QStringLiteral("request"));
        object.insert(QStringLiteral("session"), QUuid::createUuid().toString(QUuid::WithoutBraces));
        object.insert(QStringLiteral("prompt"), request.prompt);
        object.insert(QStringLiteral("root"), request.projectRoot);
        object.insert(QStringLiteral("model"), request.model);
        if (!request.history.isEmpty()) {
            QJsonArray history;
            for (const AiHistoryEntry &entry : request.history) {
                QJsonObject item;
                item.insert(QStringLiteral("role"), entry.role);
                item.insert(QStringLiteral("text"), entry.text);
                if (!entry.meta.isEmpty())
                    item.insert(QStringLiteral("meta"), entry.meta);
                if (!entry.tools.isEmpty()) {
                    QJsonArray tools;
                    for (const AiHistoryToolCall &call : entry.tools) {
                        tools.append(QJsonObject{
                            {QStringLiteral("name"), call.name},
                            {QStringLiteral("executed"), call.executed},
                            {QStringLiteral("args"), call.args},
                            {QStringLiteral("result"), call.result},
                            {QStringLiteral("ok"), call.ok},
                            {QStringLiteral("cached"), call.cached},
                            {QStringLiteral("elapsed_ms"), double(call.elapsedMs)}});
                    }
                    item.insert(QStringLiteral("tools"), tools);
                }
                history.append(item);
            }
            object.insert(QStringLiteral("history"), history);
        }
        QJsonArray files;
        for (const auto &file : request.files) {
            QJsonObject entry;
            entry.insert(QStringLiteral("path"), file.first);
            entry.insert(QStringLiteral("content"), file.second);
            files.append(entry);
        }
        object.insert(QStringLiteral("files"), files);

        m_proc->write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
        m_proc->closeWriteChannel();
    }

    // Belt and braces: the idle timeout handles "stuck", the absolute cap handles "printing forever"
    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, &ExternalCommandProvider::onTimeout);
    m_timeout->start(qMax(1, m_config.timeoutSec) * 1000);

    m_idleTimeout = new QTimer(this);
    m_idleTimeout->setSingleShot(true);
    connect(m_idleTimeout, &QTimer::timeout, this, &ExternalCommandProvider::onIdleTimeout);
    m_idleTimeout->start(qMax(1, m_config.idleTimeoutSec) * 1000);

    // Tool-phase watchdog: starts when a tool starts and stops when it ends; only times in the
    // running state as needed
    m_toolTimeout = new QTimer(this);
    m_toolTimeout->setSingleShot(true);
    connect(m_toolTimeout, &QTimer::timeout, this, &ExternalCommandProvider::onToolTimeout);

    // Periodic incremental reporting while running: long tasks (such as 120 s backgrounded
    // commands) can still show consumed tokens during execution
    if (traecliMode && m_config.usageProgressIntervalMs > 0) {
        m_usageTimer = new QTimer(this);
        m_usageTimer->setInterval(qMax(100, m_config.usageProgressIntervalMs));
        connect(m_usageTimer, &QTimer::timeout, this,
                &ExternalCommandProvider::flushUsageProgress);
        m_usageTimer->start();
    }
}

void ExternalCommandProvider::handleStdout()
{
    if (!m_proc)
        return;
    m_stdoutBuffer += m_proc->readAllStandardOutput();
    // Output proves it is still alive, so idle timing restarts. While a tool runs it does not
    // restart, otherwise a quiet command that emits a little output and then goes silent for a
    // long time would be misjudged as stuck
    if (m_idleTimeout && !m_traecliFinishing && m_traecliRunningTools == 0)
        m_idleTimeout->start(qMax(1, m_config.idleTimeoutSec) * 1000);

    int index = -1;
    while ((index = m_stdoutBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_stdoutBuffer.left(index);
        m_stdoutBuffer.remove(0, index + 1);
        parseLine(line);
    }
}

void ExternalCommandProvider::handleStderr()
{
    if (m_proc)
        m_stderrBuffer += m_proc->readAllStandardError();
    if (m_proc && m_idleTimeout && !m_traecliFinishing && m_traecliRunningTools == 0)
        m_idleTimeout->start(qMax(1, m_config.idleTimeoutSec) * 1000);
}

void ExternalCommandProvider::parseLine(const QByteArray &line)
{
    const QByteArray trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return;

    if (m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0) {
        parseTraecliEvent(trimmed);
        return;
    }

    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        // Non-JSON lines fall back to plain text, so ordinary commands work as well
        emit chunk(decode(line) + QLatin1Char('\n'));
        return;
    }

    const QJsonObject object = doc.object();
    const QString type = object.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("chunk")) {
        emit chunk(object.value(QStringLiteral("text")).toString());
    } else if (type == QLatin1String("done")) {
        // End marker: report finished only once the process has actually exited
    } else if (type == QLatin1String("edit")) {
        // Edit actions: handed to the caller for a diff preview, written only after the user confirms
        const QString path = object.value(QStringLiteral("path")).toString();
        const QString content = object.value(QStringLiteral("content")).toString();
        if (!path.isEmpty())
            emit editsProposed({EditProposal{path, content}});
    } else if (type == QLatin1String("error")) {
        m_failed = true;
        const QString message = object.value(QStringLiteral("message")).toString();
        emit failed(message.isEmpty() ? tr("The external command reported an error") : message);
    } else {
        emit chunk(decode(line) + QLatin1Char('\n'));
    }
}

void ExternalCommandProvider::parseTraecliEvent(const QByteArray &line)
{
    // An automatic retry is already scheduled: the old process may still have buffered events
    // in flight, and they must not change this round's stats anymore
    if (m_retryPending)
        return;

    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(line, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        // Without --json the output is still plain text and shown as usual
        emit chunk(decode(line) + QLatin1Char('\n'));
        return;
    }

    const QJsonObject event = doc.object();
    const QString type = event.value(QStringLiteral("type")).toString();
    m_lastTraecliEvent = type;
    m_lastTraecliDetail.clear();

    // Session id: read back from the rollout after exit to fill in token usage
    if (type == QLatin1String("thread.started")) {
        QString threadId = event.value(QStringLiteral("thread_id")).toString();
        if (threadId.isEmpty())
            threadId = event.value(QStringLiteral("session_id")).toString();
        if (threadId.isEmpty())
            threadId = event.value(QStringLiteral("thread")).toObject()
                           .value(QStringLiteral("id")).toString();
        if (!threadId.isEmpty() && threadId != m_traecliThreadId) {
            m_traecliThreadId = threadId;
            // The first-turn session id is persisted by the UI; on resume it is usually the same
            // id, and the UI side de-duplicates
            emit externalSessionStarted(threadId);
        }
        return;
    }

    // Accumulate usage per event when the stream carries it; turn.completed is only the fallback
    // for turns without per-event records
    if (type == QLatin1String("token_usage_record") || type == QLatin1String("token_count")) {
        const QJsonObject payload = event.value(QStringLiteral("payload")).toObject();
        QJsonObject usage = payload.value(QStringLiteral("usage")).toObject();
        if (usage.isEmpty())
            usage = event.value(QStringLiteral("usage")).toObject();
        if (usage.isEmpty())
            usage = event.value(QStringLiteral("token_usage")).toObject();
        if (!usage.isEmpty())
            recordTraecliUsage(usage);
        return;
    }

    // Marker of a normally finished turn: the answer was delivered and the process may exit
    // afterwards (or be held by background tasks); teardown uses it to decide 「未完成」
    if (type == QLatin1String("turn.completed")) {
        m_traecliTurnCompleted = true;
        if (m_usagePromptTokens == 0 && m_usageCompletionTokens == 0) {
            const QJsonObject payload = event.value(QStringLiteral("payload")).toObject();
            QJsonObject usage = event.value(QStringLiteral("usage")).toObject();
            if (usage.isEmpty())
                usage = payload.value(QStringLiteral("usage")).toObject();
            if (usage.isEmpty())
                usage = event.value(QStringLiteral("total_token_usage")).toObject();
            if (!usage.isEmpty())
                recordTraecliUsage(usage, false); // a cumulative value is not a single model call
            int rounds = event.value(QStringLiteral("rounds")).toInt();
            if (rounds <= 0)
                rounds = event.value(QStringLiteral("num_turns")).toInt();
            if (rounds <= 0)
                rounds = payload.value(QStringLiteral("rounds")).toInt();
            if (rounds > 0)
                m_usageModelCalls = rounds;
        }
        startFinishGrace();
        return;
    }

    if (type == QLatin1String("turn.failed") || type == QLatin1String("error")) {
        QString message = event.value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = event.value(QStringLiteral("error")).toObject()
                          .value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = tr("The external command reported an error");
        if (maybeRetry(message, isTransientNetworkError(message)))
            return;
        m_failed = true;
        emit failed(message);
        return;
    }

    if (type == QLatin1String("item.started") || type == QLatin1String("item.completed")) {
        const QJsonObject item = event.value(QStringLiteral("item")).toObject();
        const QString itemType = item.value(QStringLiteral("type")).toString();
        m_lastTraecliEvent = type + QLatin1Char('/') + itemType;
        const bool completed = type == QLatin1String("item.completed");
        // The --json event stream uses snake_case; parsing a rollout directly gives CamelCase;
        // both are accepted
        const bool commandItem = itemType == QLatin1String("command_execution")
            || itemType == QLatin1String("CommandExecution");
        const bool fileChangeItem = itemType == QLatin1String("file_change")
            || itemType == QLatin1String("FileChange");
        const bool taskNotificationItem = itemType == QLatin1String("task_notification")
            || itemType == QLatin1String("TaskNotification");

        if (itemType == QLatin1String("agent_message")) {
            if (!completed)
                return;
            const QString text = item.value(QStringLiteral("text")).toString();
            if (text.isEmpty())
                return;
            m_traecliAnswered = true;
            emit chunk(text + QLatin1Char('\n'));
            // A mid-turn message is usually followed by more tool calls, so re-arm the waiting indicator
            if (!m_traecliTurnCompleted) {
                emit status(tr("Still working…"));
                m_traecliThinking = true;
            }
            return;
        }

        // Tool phase: put the running command in the waiting indicator instead of a lone spinner
        if (commandItem) {
            noteTraecliToolActivity(!completed);
            const QString itemId = item.value(QStringLiteral("id")).toString();
            if (!completed && !itemId.isEmpty())
                m_traecliItemStartedMs.insert(itemId, QDateTime::currentMSecsSinceEpoch());
            const QString command = traecliCommandText(item);
            if (completed) {
                if (shouldRecordTraecliCommandCompletion(item)) {
                    noteToolCompleted(false);
                    // Command/output evidence goes to the trace channel so it survives a history rollback
                    emitTraecliCommandTrace(item);
                }
            }
            QString shortCommand = command;
            if (shortCommand.size() > 60)
                shortCommand = shortCommand.left(57) + QStringLiteral("...");
            m_lastTraecliDetail = shortCommand;

            if (!shortCommand.isEmpty()) {
                emit status(tr("Running command: %1").arg(shortCommand));
                m_traecliThinking = true;
            } else if (!m_traecliThinking) {
                emit status(tr("Running command…"));
                m_traecliThinking = true;
            }
            return;
        }

        // File changes are recorded per file: path, added/removed counts and diff summary all go to
        // the trace, and also count toward the tool call count
        if (fileChangeItem) {
            noteTraecliToolActivity(!completed);
            const QVector<TraecliFileChange> changes = traecliFileChanges(item);
            if (!changes.isEmpty())
                m_lastTraecliDetail = changes.first().path;
            if (completed) {
                noteToolCompleted(true);
                emitTraecliFileChangeTrace(item);
            }
            return;
        }

        // Completion notices for background shell/agent tasks: without a tool trace, a failed
        // task disappears entirely from the session
        if (taskNotificationItem) {
            if (completed)
                emitTraecliTaskNotificationTrace(item);
            return;
        }

        if (itemType == QLatin1String("reasoning") && completed) {
            emit status(tr("Thinking…"));
            m_traecliThinking = true;
            return;
        }

        // MCP/custom tools/web search have no replayable stdout, but must still pause idle timing
        // and count toward 「工具 N 次」
        const bool otherToolItem = itemType == QLatin1String("mcp_tool_call")
            || itemType == QLatin1String("custom_tool_call")
            || itemType == QLatin1String("web_search");
        if (otherToolItem) {
            noteTraecliToolActivity(!completed);
            if (completed)
                noteToolCompleted(false);
        }
    }
}

// The same command may be reported multiple times by the event stream (after backgrounding,
// TaskStop changes the status to failed/-1); remember the last status by item id to avoid
// duplicate traces and false failures.
bool ExternalCommandProvider::shouldRecordTraecliCommandCompletion(const QJsonObject &item)
{
    QString id = item.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        id = item.value(QStringLiteral("call_id")).toString();
    if (id.isEmpty()) {
        // A few events carry no item id: fall back to process_id so multiple reports for the same
        // command still link together
        const QString processId = item.value(QStringLiteral("process_id")).toString();
        if (processId.isEmpty())
            return true;
        id = QStringLiteral("process:") + processId;
    }
    const QString status = item.value(QStringLiteral("status")).toString();
    const QString commandText = traecliCommandText(item).trimmed();
    const QJsonValue exitValue = item.value(QStringLiteral("exit_code"));
    const bool failedStatus = status == QLatin1String("failed")
        || status == QLatin1String("errored");
    const bool negativeExit = !exitValue.isDouble() || exitValue.toInt() < 0;
    const auto forgetBackgrounded = [this, &commandText]() {
        if (commandText.isEmpty())
            return;
        const auto bg = m_traecliBackgroundedCommands.find(commandText);
        if (bg == m_traecliBackgroundedCommands.end())
            return;
        if (bg.value() <= 1)
            m_traecliBackgroundedCommands.erase(bg);
        else
            --bg.value();
    };

    // Live --json stream: after TaskStop stops a background task, the CLI reports the same
    // command again with a new item id as failed/exit_code=-1 (and no process_id/duration).
    // Dedup by id alone cannot stop it; identify it by "the same command that was backgrounded
    // before", otherwise a fake failed trace still appears.
    if (failedStatus && negativeExit && !commandText.isEmpty()
        && m_traecliBackgroundedCommands.contains(commandText)) {
        forgetBackgrounded();
        m_traecliCommandStates.insert(id, status);
        return false;
    }

    const auto it = m_traecliCommandStates.constFind(id);
    if (it == m_traecliCommandStates.constEnd()) {
        m_traecliCommandStates.insert(id, status);
        if (status == QLatin1String("backgrounded") && !commandText.isEmpty())
            m_traecliBackgroundedCommands[commandText] += 1;
        return true;
    }
    const QString previous = it.value();
    if (previous == status)
        return false;
    // backgrounded -> failed/errored(exit<0): TaskStop marks the same item as stopped, not a new
    // execution failure; a duplicate fake failed trace must not be emitted.
    if (previous == QLatin1String("backgrounded") && failedStatus && negativeExit) {
        forgetBackgrounded();
        m_traecliCommandStates.insert(id, status);
        return false;
    }
    // backgrounded -> completed with no new output: just status closure, no duplicate trace
    if (previous == QLatin1String("backgrounded") && status == QLatin1String("completed")) {
        QString output = item.value(QStringLiteral("aggregated_output")).toString();
        if (output.isEmpty())
            output = item.value(QStringLiteral("stdout")).toString();
        if (output.trimmed().isEmpty()) {
            m_traecliCommandStates.insert(id, status);
            return false;
        }
    }
    m_traecliCommandStates.insert(id, status);
    return true;
}

// Command item backfill: arguments come from the real target (parsed_cmd says more than Read/Glob
// for reads and searches), stdout keeps only an excerpt; exit_code and ok let the UI tell success,
// non-zero exit and background failure apart.
void ExternalCommandProvider::emitTraecliCommandTrace(const QJsonObject &item)
{
    const QString tool = traecliToolName(item);
    const QString type = traecliParsedType(item);

    QString target;
    const QJsonArray parsed = item.value(QStringLiteral("parsed_cmd")).toArray();
    if (!parsed.isEmpty()) {
        const QJsonObject first = parsed.first().toObject();
        if (type == QLatin1String("search"))
            target = first.value(QStringLiteral("query")).toString();
        else if (type == QLatin1String("read") || type == QLatin1String("list_files"))
            target = first.value(QStringLiteral("path")).toString();
        if (target.isEmpty())
            target = first.value(QStringLiteral("name")).toString();
    }
    // Without parsed_cmd the target may sit directly in these fields; failing that, use command[1..],
    // otherwise read/search arguments shrink to just a tool name ("Read"/"Grep").
    if (target.isEmpty()) {
        for (const char *key : {"path", "name", "query", "pattern"}) {
            const QString value = item.value(QLatin1String(key)).toString().trimmed();
            if (!value.isEmpty()) {
                target = value;
                break;
            }
        }
    }
    if (target.isEmpty() && tool != QLatin1String("run_command")) {
        const QJsonArray command = item.value(QStringLiteral("command")).toArray();
        if (command.size() > 1) {
            QStringList rest;
            for (int i = 1; i < command.size(); ++i)
                rest.append(command.at(i).toString());
            target = rest.join(QLatin1Char(' ')).simplified();
        }
    }

    // The event stream does not guarantee parsed_cmd: target may then only come from the
    // trailing arguments of command. If still empty (typically command=["Read"] for an image
    // read), do not pass the tool name off as a path -- leave it empty rather than writing a
    // fake path into the history.
    QString argument = target;
    if (argument.isEmpty() && tool == QLatin1String("run_command"))
        argument = traecliCommandText(item);
    if (argument.isEmpty() && tool == QLatin1String("run_command"))
        argument = tool;

    QString output = item.value(QStringLiteral("aggregated_output")).toString();
    if (output.isEmpty())
        output = item.value(QStringLiteral("stdout")).toString();
    const QString trimmedOutput = output.trimmed();
    const bool excerptTruncated = trimmedOutput.size() > kTraecliTraceExcerptChars;
    const bool argsTruncated = argument.size() > kTraecliTraceArgsChars;

    const QJsonValue exitValue = item.value(QStringLiteral("exit_code"));
    const bool hasExit = exitValue.isDouble();
    const int exitCode = hasExit ? exitValue.toInt() : 0;
    const QString status = item.value(QStringLiteral("status")).toString();
    // Moved to background after hitting the CLI's per-tool time limit: the command itself did not
    // fail, but it is not an "empty output success" either. Mark it as running in background and
    // do not write a fake 0 B result or exit code.
    const bool backgrounded = status == QLatin1String("backgrounded");
    // diff/grep/git express "differences exist / no match" with the exit code rather than a
    // tool failure: share the same interpretation as the built-in run_command so the UI does
    // not flag a diagnostic exit as failed
    const QString interpretation = (tool == QLatin1String("run_command") && hasExit)
        ? interpretTraecliExit(argument, exitCode)
        : QString();
    const bool expectedNonzero = !interpretation.isEmpty();
    const bool ok = status != QLatin1String("failed")
        && status != QLatin1String("errored")
        && (!hasExit || exitCode == 0 || expectedNonzero);

    // Live --json items carry no duration: fall back to local time from item.started to
    // item.completed, so commands backgrounded at 120 s no longer show -1.
    qint64 elapsedMs = traecliItemDurationMs(item);
    const QString traceItemId = item.value(QStringLiteral("id")).toString();
    if (!traceItemId.isEmpty()) {
        const auto startIt = m_traecliItemStartedMs.constFind(traceItemId);
        if (elapsedMs < 0 && startIt != m_traecliItemStartedMs.constEnd())
            elapsedMs = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - startIt.value());
        m_traecliItemStartedMs.remove(traceItemId);
    }

    QJsonObject event{
        {QStringLiteral("tool"), tool},
        {QStringLiteral("executed"), tool},
        {QStringLiteral("args"), boundedTraceText(argument, kTraecliTraceArgsChars)},
        {QStringLiteral("ok"), ok},
        {QStringLiteral("cached"), false},
        {QStringLiteral("truncated"), excerptTruncated || argsTruncated},
        {QStringLiteral("elapsed_ms"), elapsedMs},
        {QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODate)},
    };
    if (backgrounded) {
        event.insert(QStringLiteral("backgrounded"), true);
        const QString taskId = item.value(QStringLiteral("process_id")).toString();
        if (!taskId.isEmpty())
            event.insert(QStringLiteral("task_id"), taskId);
    }
    // Reading an image has no text output: leave result_bytes out then so the UI treats the
    // size as unknown instead of showing 0 B (0 B reads as empty content); same while running
    // in background.
    if (!output.isEmpty()
        || (tool != QLatin1String("read_file") && !backgrounded))
        event.insert(QStringLiteral("result_bytes"), output.toUtf8().size());

    // Exit codes only mean something for real shell commands: Read/Glob also carry exit_code=0,
    // and showing it is just noise
    if (tool == QLatin1String("run_command") && hasExit && !backgrounded) {
        event.insert(QStringLiteral("exit_code"), exitCode);
        if (expectedNonzero) {
            event.insert(QStringLiteral("expected_nonzero"), true);
            event.insert(QStringLiteral("interpretation"), interpretation);
        }
    }

    QJsonObject argsObject;
    if (!argument.isEmpty()) {
        if (type == QLatin1String("search") || tool == QLatin1String("search_text"))
            argsObject.insert(QStringLiteral("query"), argument);
        else if (type == QLatin1String("read") || type == QLatin1String("list_files")
                 || tool == QLatin1String("read_file") || tool == QLatin1String("list_files"))
            argsObject.insert(QStringLiteral("path"), argument);
        else
            argsObject.insert(QStringLiteral("command"), argument);
    }
    event.insert(QStringLiteral("args_json"),
                 QString::fromUtf8(QJsonDocument(argsObject).toJson(QJsonDocument::Compact)));

    if (!trimmedOutput.isEmpty()) {
        event.insert(QStringLiteral("result_excerpt"),
                     boundedTraceText(trimmedOutput, kTraecliTraceExcerptChars));
    }
    const QString stderrText = item.value(QStringLiteral("stderr")).toString().trimmed();
    if (!ok && !stderrText.isEmpty())
        event.insert(QStringLiteral("error"), boundedTraceText(stderrText, 160));

    emit toolEvent(event);
}

// File changes backfilled per file: apply_patch/create_file/delete_file share their names with the
// built-in backend, so the cross-restart summary (recordToolAction) can restore 「改过哪些文件」
// without distinguishing the source.
void ExternalCommandProvider::emitTraecliFileChangeTrace(const QJsonObject &item)
{
    const QVector<TraecliFileChange> changes = traecliFileChanges(item);
    if (changes.isEmpty())
        return;

    const QString status = item.value(QStringLiteral("status")).toString();
    const bool itemOk =
        status != QLatin1String("failed") && status != QLatin1String("errored");
    const QString stderrText = item.value(QStringLiteral("stderr")).toString().trimmed();

    for (const TraecliFileChange &change : changes) {
        const QString kind = change.kind.toLower();
        QString tool = QStringLiteral("apply_patch");
        if (kind == QLatin1String("add"))
            tool = QStringLiteral("create_file");
        else if (kind == QLatin1String("delete"))
            tool = QStringLiteral("delete_file");

        const QString trimmedDiff = change.diff.trimmed();
        // Live --json file_change entries often omit unified_diff: added/removed counts and byte
        // size are then unknown and must not be written as 0, or the UI would show fake stats
        // such as 「+0/-0 · 0 B」.
        const bool hasDiff = !trimmedDiff.isEmpty();
        int added = 0;
        int removed = 0;
        if (hasDiff)
            countChangedLines(change.diff, &added, &removed);
        const bool truncated = hasDiff && trimmedDiff.size() > kTraecliTraceExcerptChars;

        QJsonObject event{
            {QStringLiteral("tool"), tool},
            {QStringLiteral("executed"), tool},
            {QStringLiteral("path"), change.path},
            {QStringLiteral("ok"), itemOk},
            {QStringLiteral("cached"), false},
            {QStringLiteral("elapsed_ms"), traecliItemDurationMs(item)},
            {QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        };
        if (hasDiff) {
            event.insert(QStringLiteral("added_lines"), added);
            event.insert(QStringLiteral("removed_lines"), removed);
            event.insert(QStringLiteral("truncated"), truncated);
            event.insert(QStringLiteral("result_bytes"), change.diff.toUtf8().size());
        }

        QJsonObject argsObject{{QStringLiteral("path"), change.path}};
        if (!change.kind.isEmpty())
            argsObject.insert(QStringLiteral("kind"), change.kind);
        event.insert(QStringLiteral("args_json"),
                     QString::fromUtf8(QJsonDocument(argsObject).toJson(QJsonDocument::Compact)));

        if (hasDiff) {
            event.insert(QStringLiteral("result_excerpt"),
                         boundedTraceText(trimmedDiff, kTraecliTraceExcerptChars));
        }
        if (!itemOk && !stderrText.isEmpty())
            event.insert(QStringLiteral("error"), boundedTraceText(stderrText, 160));

        emit toolEvent(event);
    }
}

// Background task notices: keep a trace on both success and failure. These events used to be
// dropped entirely, so a failed background build left no evidence and only the model's retelling.
void ExternalCommandProvider::emitTraecliTaskNotificationTrace(const QJsonObject &item)
{
    QJsonObject payload = item.value(QStringLiteral("task_notification")).toObject();
    if (payload.isEmpty())
        payload = item.value(QStringLiteral("notification")).toObject();
    if (payload.isEmpty())
        payload = item;

    const QString status = payload.value(QStringLiteral("status")).toString();
    QString summary = payload.value(QStringLiteral("summary")).toString().trimmed();
    if (summary.isEmpty()) {
        summary = status.isEmpty() ? tr("Background task finished")
                                   : tr("Background task status: %1").arg(status);
    }

    QJsonValue exitValue = payload.value(QStringLiteral("exitCode"));
    if (!exitValue.isDouble())
        exitValue = payload.value(QStringLiteral("exit_code"));
    const bool hasExit = exitValue.isDouble();
    const int exitCode = hasExit ? exitValue.toInt() : 0;
    const bool ok = status != QLatin1String("failed")
        && status != QLatin1String("errored")
        && status != QLatin1String("interrupted")
        && (!hasExit || exitCode == 0);

    QJsonObject event{
        {QStringLiteral("tool"), QStringLiteral("TaskNotification")},
        {QStringLiteral("executed"), QStringLiteral("TaskNotification")},
        {QStringLiteral("args"), boundedTraceText(summary, kTraecliTraceArgsChars)},
        {QStringLiteral("ok"), ok},
        {QStringLiteral("cached"), false},
        {QStringLiteral("truncated"), summary.size() > kTraecliTraceArgsChars
                                       || summary.size() > kTraecliTraceExcerptChars},
        {QStringLiteral("result_bytes"), summary.toUtf8().size()},
        {QStringLiteral("elapsed_ms"), traecliItemDurationMs(payload)},
        {QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("result_excerpt"), boundedTraceText(summary, kTraecliTraceExcerptChars)},
    };
    if (hasExit)
        event.insert(QStringLiteral("exit_code"), exitCode);
    if (!ok)
        event.insert(QStringLiteral("error"), boundedTraceText(summary, 160));

    emit toolEvent(event);
}

// The usage field appears both as snake_case and camelCase in the event stream; both are accepted
static int usageInt(const QJsonObject &usage, const char *snake, const char *camel)
{
    const QJsonValue value = usage.value(QLatin1String(snake));
    if (value.isDouble())
        return value.toInt();
    return usage.value(QLatin1String(camel)).toInt();
}

// In a rollout, token_usage_record puts usage under per_model_token_usage.entries[].usage,
// while stdout events may carry a flat usage/token_usage. Extract one readable object either way.
static QJsonObject traecliUsagePayload(const QJsonObject &root)
{
    const QJsonObject payload = root.value(QStringLiteral("payload")).toObject();
    QJsonObject usage = payload.value(QStringLiteral("usage")).toObject();
    if (usage.isEmpty())
        usage = payload.value(QStringLiteral("token_usage")).toObject();
    if (usage.isEmpty())
        usage = root.value(QStringLiteral("usage")).toObject();
    if (usage.isEmpty())
        usage = root.value(QStringLiteral("token_usage")).toObject();
    if (!usage.isEmpty())
        return usage;

    const QJsonArray entries =
        payload.value(QStringLiteral("per_model_token_usage"))
            .toObject()
            .value(QStringLiteral("entries"))
            .toArray();
    if (entries.isEmpty())
        return {};
    QJsonObject merged;
    for (const QJsonValue &value : entries) {
        const QJsonObject entryUsage =
            value.toObject().value(QStringLiteral("usage")).toObject();
        for (auto it = entryUsage.constBegin(); it != entryUsage.constEnd(); ++it) {
            if (it.value().isDouble())
                merged.insert(it.key(), merged.value(it.key()).toDouble() + it.value().toDouble());
        }
    }
    return merged;
}

void ExternalCommandProvider::recordTraecliUsage(const QJsonObject &usage, bool countModelCall)
{
    const int input = usageInt(usage, "input_tokens", "inputTokens");
    const int output = usageInt(usage, "output_tokens", "outputTokens");
    int cached = usageInt(usage, "cached_input_tokens", "cachedInputTokens");
    if (cached == 0)
        cached = usageInt(usage, "cache_read_input_tokens", "cacheReadInputTokens");
    if (input <= 0 && output <= 0)
        return;
    // In the event stream token_usage_record is 「整段会话的累计快照」, not a per-turn delta;
    // taking the max here is only a fallback for an unreadable rollout, otherwise several records
    // from the same turn would multiply.
    m_usagePromptTokens = qMax(m_usagePromptTokens, input);
    m_usageCompletionTokens = qMax(m_usageCompletionTokens, output);
    m_usageCachedTokens = qMax(m_usageCachedTokens, cached);
    if (countModelCall)
        ++m_usageModelCalls;
}

// --json does not guarantee forwarding token_usage_record to stdout; read back traecli's own
// rollout by thread id. Each rollout record is the real usage of one model call (input_tokens
// is that call's context size), and a turn may make dozens of calls, so summing the newly
// appended records gives the billed usage of this run; taking the last record per turn
// undercounts by an order of magnitude.
// Called periodically while running, so it remembers the read offset and only reads newly
// appended bytes, avoiding re-reading the whole file in long sessions.
bool ExternalCommandProvider::loadTraecliRolloutUsage(const QString &threadId)
{
    if (threadId.isEmpty())
        return false;
    QString path;
    if (threadId == m_rolloutResolvedThreadId && !m_rolloutResolvedPath.isEmpty()
        && QFileInfo::exists(m_rolloutResolvedPath)) {
        path = m_rolloutResolvedPath;
    } else {
        path = traecliRolloutPath(threadId);
        m_rolloutResolvedThreadId = threadId;
        m_rolloutResolvedPath = path;
    }
    if (path.isEmpty())
        return false;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    // resume reuses the same rollout: read from the pre-launch position so earlier turns'
    // token_usage_record entries are not counted again. If the file was truncated or rotated,
    // accumulate again from this round's start offset.
    const qint64 baseOffset = (path == m_rolloutStartPath) ? m_rolloutStartOffset : 0;
    if (!m_rolloutUsageStarted || path != m_rolloutUsagePath
        || file.size() < m_rolloutUsageOffset || m_rolloutUsageOffset < baseOffset) {
        m_rolloutUsagePath = path;
        m_rolloutUsageOffset = baseOffset;
        m_rolloutUsageStarted = true;
        m_rolloutUsageSeeded = false;
    }
    if (!file.seek(m_rolloutUsageOffset))
        return m_rolloutUsageSeeded;

    qint64 prompt = 0;
    qint64 cached = 0;
    qint64 completion = 0;
    int calls = 0;
    qint64 readPos = m_rolloutUsageOffset;
    while (!file.atEnd()) {
        const QByteArray line = file.readLine();
        if (line.isEmpty())
            break;
        // A partial line while the file is being appended is left for the next read, so no half
        // record is lost
        if (!line.endsWith('\n'))
            break;
        readPos += line.size();
        if (!line.contains("\"token_usage_record\""))
            continue;
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject())
            continue;
        const QJsonObject usage = traecliUsagePayload(doc.object());
        if (usage.isEmpty())
            continue;
        const int input = usageInt(usage, "input_tokens", "inputTokens");
        const int output = usageInt(usage, "output_tokens", "outputTokens");
        int callCached = usageInt(usage, "cached_input_tokens", "cachedInputTokens");
        if (callCached == 0)
            callCached = usageInt(usage, "cache_read_input_tokens", "cacheReadInputTokens");
        if (input <= 0 && output <= 0)
            continue;
        // Each record is one model call: sum them all, no per-turn de-duplication
        prompt += input;
        cached += callCached;
        completion += output;
        ++calls;
    }
    m_rolloutUsageOffset = readPos;
    if (calls > 0) {
        if (!m_rolloutUsageSeeded) {
            // The rollout is the authoritative per-call record: on first read it overrides the
            // event stream's session snapshot
            m_usagePromptTokens = 0;
            m_usageCompletionTokens = 0;
            m_usageCachedTokens = 0;
            m_usageModelCalls = 0;
            m_rolloutUsageSeeded = true;
        }
        m_usagePromptTokens =
            int(qMin<qint64>(qint64(m_usagePromptTokens) + prompt, INT_MAX));
        m_usageCompletionTokens =
            int(qMin<qint64>(qint64(m_usageCompletionTokens) + completion, INT_MAX));
        m_usageCachedTokens =
            int(qMin<qint64>(qint64(m_usageCachedTokens) + cached, INT_MAX));
        m_usageModelCalls += calls;
    }
    return m_rolloutUsageSeeded;
}

QString ExternalCommandProvider::traecliRolloutPath(const QString &threadId) const
{
    if (threadId.isEmpty())
        return QString();
    const QString suffix = QStringLiteral("-") + threadId + QStringLiteral(".jsonl");
    const auto findInDay = [&suffix](const QDate &date) -> QString {
        QDirIterator it(traecliSessionDir(date), {QStringLiteral("rollout-*.jsonl")},
                        QDir::Files);
        while (it.hasNext()) {
            const QString path = it.next();
            if (path.endsWith(suffix))
                return path;
        }
        return QString();
    };

    // session_index.jsonl records updated_at per session: locate the date directly from it,
    // with no fixed day window and no recursive scan of the whole sessions directory.
    QDate indexedDate;
    QFile indexFile(
        QDir(QDir::homePath()).filePath(QStringLiteral(".trae/cli/session_index.jsonl")));
    if (indexFile.open(QIODevice::ReadOnly)) {
        while (!indexFile.atEnd()) {
            const QByteArray line = indexFile.readLine();
            if (!line.contains(threadId.toUtf8()))
                continue;
            const QJsonObject entry = QJsonDocument::fromJson(line).object();
            if (entry.value(QStringLiteral("id")).toString() != threadId)
                continue;
            const QDateTime updated = QDateTime::fromString(
                entry.value(QStringLiteral("updated_at")).toString(), Qt::ISODateWithMs);
            if (updated.isValid())
                indexedDate = updated.date();
        }
    }
    if (indexedDate.isValid()) {
        // updated_at is UTC, so the local date can straddle a day: check one day either side
        for (int offset = -1; offset <= 1; ++offset) {
            const QString path = findInDay(indexedDate.addDays(offset));
            if (!path.isEmpty())
                return path;
        }
    }

    // If the index is missing/corrupt, search backwards by date; 30 days covers long sessions
    // still active in the GUI.
    const QDate today = QDate::currentDate();
    for (int daysBack = 0; daysBack < 30; ++daysBack) {
        const QString path = findInDay(today.addDays(-daysBack));
        if (!path.isEmpty())
            return path;
    }
    return QString();
}

// Whether a traecli session can still be resumed: the rollout exists and is non-empty. An empty
// file usually means the last write did not finish, so treating it as valid would fail on
// resume; mark it invalid and fall back to 「新会话 + 文本历史」.
bool ExternalCommandProvider::traecliSessionExists(const QString &threadId) const
{
    const QString path = traecliRolloutPath(threadId);
    return !path.isEmpty() && QFileInfo(path).size() > 0;
}

// Periodically read the newly appended rollout records while running, push token increments to
// the UI and write them into the task store. Only report genuinely new tokens; when nothing is
// new, neither the notice nor the task file is touched.
void ExternalCommandProvider::flushUsageProgress()
{
    if (!m_proc || m_canceled || m_traecliFinishing
        || m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) != 0)
        return;
    QString threadId = m_traecliThreadId;
    if (threadId.isEmpty())
        threadId = m_resumeSessionId;
    if (threadId.isEmpty())
        return;
    loadTraecliRolloutUsage(threadId);

    const int curPrompt = m_usagePromptTokens;
    const int curCompletion = m_usageCompletionTokens;
    const int curCached = m_usageCachedTokens;
    const int curModelCalls = m_usageModelCalls;
    const int deltaPrompt = curPrompt - m_usageReportedPromptTokens;
    const int deltaCompletion = curCompletion - m_usageReportedCompletionTokens;
    if (deltaPrompt <= 0 && deltaCompletion <= 0)
        return;
    const int reportPrompt = qMax(0, deltaPrompt);
    const int reportCompletion = qMax(0, deltaCompletion);
    const int reportCached = qMax(0, curCached - m_usageReportedCachedTokens);
    const int reportModelCalls = qMax(0, curModelCalls - m_usageReportedModelCalls);
    const int deltaToolCalls = qMax(0, m_toolCallCount - m_usageReportedToolCalls);
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 wallMs = m_startedAtMs > 0 ? qMax<qint64>(0, nowMs - m_startedAtMs) : 0;
    const qint64 deltaWallMs = qMax<qint64>(0, wallMs - m_usageReportedWallMs);

    m_usageReportedPromptTokens = curPrompt;
    m_usageReportedCompletionTokens = curCompletion;
    m_usageReportedCachedTokens = curCached;
    m_usageReportedModelCalls = curModelCalls;
    m_usageReportedToolCalls = m_toolCallCount;
    m_usageReportedWallMs = wallMs;

    m_turnPromptTokens += reportPrompt;
    m_turnCompletionTokens += reportCompletion;
    m_turnModelCalls += reportModelCalls;
    m_turnToolCalls += deltaToolCalls;

    recordTaskUsage(reportPrompt, reportCompletion, deltaToolCalls, reportModelCalls,
                    deltaWallMs, !m_taskRunCounted);
    m_taskRunCounted = true;
    emit usageProgress(reportPrompt, reportCompletion, reportCached);
}

void ExternalCommandProvider::emitUsage()
{
    // Final settlement happens once per segment (one traecli process): it is also called before
    // timeout/cancel/auto-resume, so consumed tokens are not lost when the process is cut off;
    // the part already reported incrementally is only topped up to avoid double counting in the
    // session/task totals.
    if (m_usageEmitted)
        return;
    m_usageEmitted = true;
    if (m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) != 0)
        return;

    // The rollout's appended records are the authoritative usage of this run (summed per model
    // call); only when they cannot be read fall back to the event stream's session snapshot,
    // which is too large but better than silently showing 0.
    QString threadId = m_traecliThreadId;
    if (threadId.isEmpty())
        threadId = m_resumeSessionId;
    loadTraecliRolloutUsage(threadId);

    const int segPrompt = m_usagePromptTokens;
    const int segCompletion = m_usageCompletionTokens;
    const int segCached = m_usageCachedTokens;
    const int segModelCalls = m_usageModelCalls;
    const int segToolCalls = m_toolCallCount;

    const int deltaPrompt = qMax(0, segPrompt - m_usageReportedPromptTokens);
    const int deltaCompletion = qMax(0, segCompletion - m_usageReportedCompletionTokens);
    const int deltaModelCalls = qMax(0, segModelCalls - m_usageReportedModelCalls);
    const int deltaToolCalls = qMax(0, segToolCalls - m_usageReportedToolCalls);
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 wallMs = m_startedAtMs > 0 ? qMax<qint64>(0, nowMs - m_startedAtMs) : 0;
    const qint64 deltaWallMs = qMax<qint64>(0, wallMs - m_usageReportedWallMs);

    // Whole-turn totals (across the segments of auto-retry/auto-resume): progress reporting
    // already accumulated part of it, so only top up the difference here
    m_turnPromptTokens += deltaPrompt;
    m_turnCompletionTokens += deltaCompletion;
    m_turnModelCalls += deltaModelCalls;
    m_turnToolCalls += deltaToolCalls;

    m_usageReportedPromptTokens = segPrompt;
    m_usageReportedCompletionTokens = segCompletion;
    m_usageReportedCachedTokens = segCached;
    m_usageReportedModelCalls = segModelCalls;
    m_usageReportedToolCalls = segToolCalls;
    m_usageReportedWallMs = wallMs;

    if (segPrompt == 0 && segCompletion == 0)
        return;

    const int total = segPrompt + segCompletion;
    // Task-level daily accumulation: shares TaskStore with the built-in loop so task budgets stay
    // continuous when switching backends.
    recordTaskUsage(deltaPrompt, deltaCompletion, deltaToolCalls, deltaModelCalls,
                    deltaWallMs, !m_taskRunCounted);
    m_taskRunCounted = true;
    emit usage(segPrompt, segCompletion, total, segToolCalls, wallMs, wallMs, segModelCalls);
}

void ExternalCommandProvider::recordTaskUsage(int promptTokens, int completionTokens,
                                              int toolCalls, int rounds, qint64 activeMs,
                                              bool countRun)
{
    if (m_taskId.isEmpty() || m_projectRoot.isEmpty())
        return;

    TaskStore store(m_projectRoot);
    TaskRecord record;
    QString error;
    if (!store.loadOrStart(m_taskId, m_sessionId, &record, &error)) {
        // Task file corrupt or from a newer version: never overwrite user data, just skip this accumulation
        qWarning() << "traecli task usage skipped:" << error;
        return;
    }
    if (record.sessionId.isEmpty() && !m_sessionId.isEmpty())
        record.sessionId = m_sessionId;
    if (countRun)
        ++record.runs;
    if (record.title.isEmpty())
        record.title = m_taskTitle;
    record.promptTokens += qMax<qint64>(0, promptTokens);
    record.completionTokens += qMax<qint64>(0, completionTokens);
    record.toolCalls += qMax<qint64>(0, toolCalls);
    record.rounds += qMax(0, rounds);
    record.activeMs += qMax<qint64>(0, activeMs);
    record.updatedAt = QDateTime::currentDateTimeUtc();

    if (!store.save(record, &error))
        qWarning() << "traecli task usage save failed:" << error;
}

// traecli mixes plenty of INFO logs into stderr; only pick out the lines that look like errors
QStringList ExternalCommandProvider::stderrErrorLines(int maxCount) const
{
    static const QStringList keywords{QStringLiteral("error"), QStringLiteral("failed"),
                                      QStringLiteral("failure"), QStringLiteral("denied"),
                                      QStringLiteral("not permitted"), QStringLiteral("permission"),
                                      QStringLiteral("sandbox"), QStringLiteral("fatal")};
    const QString text = decode(m_stderrBuffer);
    QStringList hits;
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        for (const QString &keyword : keywords) {
            if (trimmed.contains(keyword, Qt::CaseInsensitive)) {
                hits.append(trimmed.size() > 300 ? trimmed.left(300) + QStringLiteral("...")
                                                 : trimmed);
                break;
            }
        }
    }
    return hits.size() > maxCount ? hits.mid(hits.size() - maxCount) : hits;
}

void ExternalCommandProvider::onFinished(int exitCode, QProcess::ExitStatus status)
{
    if (!m_proc)
        return;

    // Flush the trailing output that has no final newline
    m_stdoutBuffer += m_proc->readAllStandardOutput();
    m_stderrBuffer += m_proc->readAllStandardError();
    if (!m_stdoutBuffer.trimmed().isEmpty())
        parseLine(m_stdoutBuffer);

    const bool canceled = m_canceled;
    const bool failedAlready = m_failed;
    const QString errText = decode(m_stderrBuffer).trimmed();
    const QStringList errorLines = stderrErrorLines(3); // must be taken before teardown clears the buffer
    const QString failureText =
        (errText + QLatin1Char('\n') + errorLines.join(QLatin1Char('\n'))).toLower();
    // resume failed (rollout cleaned up/corrupt): drop the invalid session, so the next turn
    // resends the history in a new one
    const bool resumeBroken = m_resumeTraecli && !m_traecliTurnCompleted && !canceled
        && (failureText.contains(QLatin1String("no rollout"))
            || failureText.contains(QLatin1String("thread/resume"))
            || failureText.contains(QLatin1String("failed to resume"))
            || failureText.contains(QLatin1String("session not found")));

    teardown();

    if (canceled || failedAlready) {
        // Even when an error was already reported in the event stream (e.g. turn.failed), do not
        // lose the tokens already consumed in this segment
        if (failedAlready && !canceled)
            emitUsage();
        return;
    }

    if (resumeBroken) {
        emit notice(tr("Failed to resume the traecli session; the expired session was cleared and the"
                       " context will be resent next round"));
        emit externalSessionExpired(m_resumeSessionId);
    }

    // Report usage first: even if this turn fails or is interrupted, the tokens already spent
    // should still be visible
    emitUsage();

    if (status == QProcess::CrashExit || exitCode != 0) {
        // turn.completed arrived this turn: the answer is complete, and a non-zero exit most
        // likely comes from background task cleanup, so it is not a failure either
        if (m_traecliTurnCompleted) {
            emit finished();
            return;
        }
        QString failure;
        if (!errorLines.isEmpty())
            failure = errorLines.join(QLatin1Char('\n'));
        else
            failure = errText.isEmpty() ? tr("The command terminated abnormally (exit code %1)").arg(exitCode)
                                        : errText.right(500);
        if (maybeRetry(failure, isTransientNetworkError(failureText)))
            return;
        emit failed(failure);
        return;
    }

    // traecli exited normally without turn.completed: this turn broke off during the tool phase
    if (m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) == 0
        && !m_traecliTurnCompleted) {
        // A few sign-in/network errors only appear on stderr while the process still exits 0:
        // give those one automatic retry too
        if (maybeRetry(errText.isEmpty() ? tr("The traecli session ended unexpectedly")
                                         : errText.right(500),
                       isTransientNetworkError(failureText)))
            return;
        emit notice(tr("traecli did not finish this turn; it may have failed during a tool call"));
        for (const QString &line : errorLines)
            emit notice(line);
        if (!m_traecliAnswered) {
            emit notice(tr("traecli returned no final answer (it may be unable to read files because the"
                           " local sandbox is unavailable). Tick \"Attach current file\" and retry."));
        }
    }
    emit finished();
}

// turn.completed has arrived: this turn's result is complete, so 「整体运行时长」 no longer decides
// failure. Swap both timeout timers for a short finish grace and let the process exit on its own;
// if it does not, onTimeout shuts it down.
void ExternalCommandProvider::startFinishGrace()
{
    if (!m_timeout || m_traecliFinishing)
        return;
    m_traecliFinishing = true;
    m_traecliRunningTools = 0;
    m_traecliTimeoutRemainingMs = -1;
    if (m_idleTimeout)
        m_idleTimeout->stop();
    if (m_toolTimeout)
        m_toolTimeout->stop();
    m_timeout->stop();
    m_timeout->start(kFinishGraceMs);
}

// Update the parallel tool count when traecli reports a tool starting/finishing.
// A command running silently (no stdout) is not stuck, so 「多久没输出」 must not decide failure;
// a truly runaway shell is covered by --shell-tool-timeout and the per-turn absolute cap.
void ExternalCommandProvider::noteTraecliToolActivity(bool started)
{
    const bool wasRunning = m_traecliRunningTools > 0;
    if (started)
        ++m_traecliRunningTools;
    else if (m_traecliRunningTools > 0)
        --m_traecliRunningTools;
    const bool running = m_traecliRunningTools > 0;
    if (running == wasRunning)
        return; // still in the tool phase (or still outside one), idle timing state unchanged
    if (m_traecliFinishing || m_canceled)
        return;
    if (running) {
        if (m_idleTimeout)
            m_idleTimeout->stop();
        // If the event stream occasionally loses item.completed, idle and absolute timers are
        // both paused, so a watchdog is needed to wrap up
        if (m_toolTimeout) {
            const int timeoutSec = effectiveShellToolTimeoutSec();
            m_toolTimeout->start(timeoutSec * 1000 + kToolTimeoutGraceMs);
        }
        // Tool execution does not count toward the per-turn absolute cap: a build/flash script must
        // not be cut off halfway. A runaway shell is still covered by --shell-tool-timeout.
        if (m_timeout && m_timeout->isActive()) {
            m_traecliTimeoutRemainingMs = qMax(1, m_timeout->remainingTime());
            m_timeout->stop();
        }
    } else {
        if (m_toolTimeout)
            m_toolTimeout->stop();
        if (m_idleTimeout)
            m_idleTimeout->start(qMax(1, m_config.idleTimeoutSec) * 1000);
        if (m_timeout && m_traecliTimeoutRemainingMs > 0) {
            m_timeout->start(m_traecliTimeoutRemainingMs);
            m_traecliTimeoutRemainingMs = -1;
        }
    }
}

bool ExternalCommandProvider::maybeRetry(const QString &message, bool transient)
{
    if (!transient || m_retryUsed || m_retryPending || m_canceled)
        return false;
    // Only the traecli event stream is handled: other modes may already have invisible side effects
    if (m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) != 0)
        return false;
    // Only safe to replay when this round has not run any tool and delivered no answer yet:
    // otherwise it may write/build twice, or double-count a partial result already shown
    if (m_toolCallCount > 0 || m_traecliRunningTools > 0 || m_traecliAnswered)
        return false;

    m_retryUsed = true;
    m_retryPending = true;
    emit notice(tr("Request hit a transient network/sign-in error; retrying once automatically in"
                   " %1 seconds: %2")
                    .arg(kRetryDelayMs / 1000)
                    .arg(message.simplified().left(200)));
    // Settle this segment's usage before retrying so it is not lost on replay
    emitUsage();
    // The old process may still be around: stop it via the cancel path; m_dying reaps it
    // before it exits. Note the request is replayed below, so this end is not a user cancel.
    if (m_proc)
        stopProcess(false);
    QTimer::singleShot(kRetryDelayMs, this, [this]() {
        if (!m_retryPending)
            return;
        m_retryPending = false;
        if (m_proc)
            return;
        startRequest(m_lastRequest);
    });
    return true;
}

bool ExternalCommandProvider::maybeAutoResume(const QString &reason)
{
    if (m_autoResumeUsed || m_autoResumePending || m_canceled)
        return false;
    // Only traecli mode has a native session to resume; other modes cannot keep the tool trace
    if (m_config.requestMode.compare(QLatin1String("traecli"), Qt::CaseInsensitive) != 0)
        return false;
    // Cannot resume while tools are still running: a new process would race the old tools,
    // writing/building twice
    if (m_traecliRunningTools > 0)
        return false;

    // Resume needs the command line to actually be traecli (only it supports the resume subcommand)
    const QStringList commandParts = splitCommand(m_config.command);
    const bool traecliProgram =
        !commandParts.isEmpty()
        && QFileInfo(commandParts.first())
               .fileName()
               .contains(QStringLiteral("traecli"), Qt::CaseInsensitive);
    if (!traecliProgram)
        return false;

    const QString sessionId =
        m_traecliThreadId.isEmpty() ? m_resumeSessionId : m_traecliThreadId;
    if (sessionId.isEmpty() || !traecliSessionExists(sessionId))
        return false;

    // A lot of consecutive read-only tools with no file change: most likely spinning in place,
    // and resuming would only burn another round of tokens; hand the continue decision back to
    // the user (the notice tells the user they can send "Continue").
    const int toolsSinceWrite = m_toolCallCount - m_toolCallsAtLastWrite;
    if (toolsSinceWrite >= kNoProgressToolThreshold) {
        emit notice(tr("%1 consecutive tool calls with no file changes; treating this as spinning in place and not auto-resuming (to avoid burning more tokens)")
                        .arg(toolsSinceWrite));
        return false;
    }

    m_autoResumeUsed = true;
    m_autoResumePending = true;
    // Only one extra automatic attempt per round: once resumed, transient errors do not stack retries
    m_retryUsed = true;
    emit notice(tr("This round was interrupted by a timeout; resuming the traecli session"
                   " automatically in %1 seconds (%2)")
                    .arg(kRetryDelayMs / 1000)
                    .arg(reason.simplified().left(200)));
    // Settle this segment's usage before resuming so nothing is lost when counters reset on the
    // new segment
    emitUsage();

    // Resume keeps the original project/model/task context but swaps the prompt for a "continue"
    // one, without history or attachments: the resumed CLI session already contains the first
    // turn, so resending it only costs more tokens.
    AiRequest resumeRequest = m_lastRequest;
    resumeRequest.externalSessionId = sessionId;
    resumeRequest.prompt = QStringLiteral(
        "Your previous turn in this session was interrupted by HandHammer because it "
        "timed out. Continue the same task from where you stopped. Do not repeat work that "
        "already completed in this session (file changes and commands already applied are "
        "still in effect). If the task is already finished, reply with a brief summary of "
        "the final result.");
    resumeRequest.history.clear();
    resumeRequest.files.clear();
    // If a transient network error follows, maybeRetry replays this resume request rather
    // than the original one
    m_lastRequest = resumeRequest;

    // The old process may still be around (or held by tool children): end it first while
    // keeping the original session id, then resume
    if (m_proc)
        stopProcess(false);
    QTimer::singleShot(kRetryDelayMs, this, [this, resumeRequest]() {
        if (!m_autoResumePending)
            return;
        m_autoResumePending = false;
        if (m_proc)
            return;
        startRequest(resumeRequest);
    });
    return true;
}

void ExternalCommandProvider::onTimeout()
{
    if (!m_proc)
        return;

    if (m_traecliFinishing) {
        // The answer is fully delivered and the process is only held open by background tasks:
        // finish as a normal completion instead of misreporting the result as 「执行超时」.
        // Only traecli itself is stopped here, not the process group: the background build/log
        // processes the model detached per the prompt should keep running and stay visible in
        // the terminal.
        emitUsage();
        stopProcess(false, false);
        emit finished();
        return;
    }

    // Settle this segment's usage before deciding whether to auto-resume
    emitUsage();
    QString message = tr("Execution timed out (over %1 seconds accumulated outside tool execution;"
                         " last event: %2; %3)")
                          .arg(m_config.timeoutSec)
                          .arg(lastEventLabel(), turnStatsSummary());
    if (maybeAutoResume(message))
        return;
    if (m_autoResumeUsed)
        message += tr("; already auto-resumed once, not resuming again");
    message += tr(". Send \"Continue\" to keep going");
    emit failed(message);
    cancel();
}

// No output at all for a long time (stdout and stderr both count): the command is most likely
// stuck, or the network/CLI hung, so waiting for the absolute cap adds nothing. Except while a
// tool is running: silent long builds are normal.
void ExternalCommandProvider::onIdleTimeout()
{
    if (!m_proc || m_traecliFinishing || m_traecliRunningTools > 0)
        return;

    // Settle this segment's usage before deciding whether to resume/retry
    emitUsage();
    const qint64 waitedSec = m_startedAtMs > 0
        ? (QDateTime::currentMSecsSinceEpoch() - m_startedAtMs) / 1000
        : 0;
    QString message =
        tr("Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools:"
           " %3; %4 seconds elapsed this round; %5)")
            .arg(m_config.idleTimeoutSec)
            .arg(lastEventLabel())
            .arg(m_traecliRunningTools)
            .arg(waitedSec)
            .arg(turnStatsSummary());
    // With a traecli session already established, prefer resuming: continue the same session
    // without replaying completed tool calls. Only when no session exists yet (thread.started
    // has not arrived) fall back to the one retry that replays the same request.
    if (maybeAutoResume(message))
        return;
    if (maybeRetry(message, true))
        return;
    if (m_autoResumeUsed)
        message += tr("; already auto-resumed once, not resuming again");
    message += tr(". Send \"Continue\" to keep going");
    emit failed(message);
    cancel();
}

void ExternalCommandProvider::onToolTimeout()
{
    if (!m_proc || m_canceled || m_traecliFinishing || m_traecliRunningTools <= 0)
        return;

    // A tool still running means it is stuck inside the tool (or the event stream lost the
    // completion event): settle usage first then end; do not auto-resume here, avoiding
    // concurrency with old tools that may still be writing to disk.
    emitUsage();
    QString message =
        tr("Tool execution timed out (no completion event after over %1 seconds; last event: %2; %3)")
            .arg(effectiveShellToolTimeoutSec())
            .arg(lastEventLabel(), turnStatsSummary());
    message += tr(". Send \"Continue\" to keep going");
    emit failed(message);
    cancel();
}

void ExternalCommandProvider::cancel()
{
    // When the user cancels, pending automatic retries/auto-resumes must be cancelled too
    m_retryPending = false;
    m_autoResumePending = false;
    // Settle consumed usage before cancelling, otherwise this segment's tokens vanish from
    // session/task totals
    emitUsage();
    stopProcess(false);
}

// Used on application exit: the event loop stops almost immediately and cancel()'s SIGKILL fallback
// timer never fires, so follow SIGTERM with a synchronous kill to avoid leaving traecli and its
// sandbox children behind.
void ExternalCommandProvider::shutdown()
{
    m_retryPending = false;
    m_autoResumePending = false;
    stopProcess(true);
    reapDying();
}

void ExternalCommandProvider::stopProcess(bool immediate, bool killGroup)
{
    if (!m_proc)
        return;

    m_canceled = true;
    QProcess *proc = m_proc;
    m_proc = nullptr;
    disconnect(proc, nullptr, this, nullptr);
    proc->closeWriteChannel();

    if (m_timeout) {
        m_timeout->stop();
        m_timeout->deleteLater();
        m_timeout = nullptr;
    }
    if (m_idleTimeout) {
        m_idleTimeout->stop();
        m_idleTimeout->deleteLater();
        m_idleTimeout = nullptr;
    }
    if (m_toolTimeout) {
        m_toolTimeout->stop();
        m_toolTimeout->deleteLater();
        m_toolTimeout = nullptr;
    }
    if (m_usageTimer) {
        m_usageTimer->stop();
        m_usageTimer->deleteLater();
        m_usageTimer = nullptr;
    }
    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();

    // Cancel must return immediately: a synchronous waitForFinished here used to block the GUI
    // thread for up to 5 s. Now it escalates: SIGTERM the whole process group first, then SIGKILL
    // if it is still alive after kCancelGraceMs.
    // With killGroup=false only traecli itself is signalled, keeping the background tasks it spawned.
    // Killing only traecli's process group is not enough: the CLI's shell tools/background tasks
    // often open new process groups or even new sessions, so descendants must be collected by
    // PPID tree while traecli is still alive, then ended together.
    ExternalKillTree tree;
#ifdef Q_OS_LINUX
    if (killGroup && proc->processId() > 0)
        tree = collectTraecliDescendants(static_cast<qint64>(proc->processId()),
                                         m_processGroupId);
#endif
    const qint64 pgid = killGroup ? m_processGroupId : 0;
    m_processGroupId = 0;
#ifdef Q_OS_UNIX
    if (pgid > 0)
        ::kill(-static_cast<pid_t>(pgid), immediate ? SIGKILL : SIGTERM);
#endif
#ifdef Q_OS_LINUX
    if (killGroup)
        signalTraecliTree(tree, immediate ? SIGKILL : SIGTERM);
#endif
    if (immediate) {
        // No event loop during exit: after a hard kill the process must be reaped synchronously,
        // not merely signalled. Killing without wait/delete leaves QProcess Running when its parent
        // is destroyed, and Qt prints "Destroyed while process ... is still running".
        proc->kill();
        proc->waitForFinished(kShutdownWaitMs);
        delete proc;
        return;
    }
    proc->terminate();

    // m_proc has already been cleared: register the process so shutdown()/the destructor can still
    // find it and finish it synchronously if the app exits within the 3 s grace period.
    m_dying.append(proc);
    if (killGroup)
        m_dyingTrees.insert(proc, tree);
    Q_UNUSED(killGroup)
    Q_UNUSED(pgid)
    Q_UNUSED(tree)

    // The fallback timer is hung on this: traecli often exits and triggers deleteLater within a few
    // hundred ms, and if proc were the context the timer would be destroyed with it, leaving
    // descendants detached from the original process group without SIGKILL.
    QPointer<QProcess> dying(proc);
    QTimer::singleShot(kCancelGraceMs, this, [this, dying, pgid, tree, killGroup]() {
#ifdef Q_OS_UNIX
        Q_UNUSED(killGroup)
        Q_UNUSED(tree)
        if (pgid > 0)
            ::kill(-static_cast<pid_t>(pgid), SIGKILL);
#else
        Q_UNUSED(pgid)
        Q_UNUSED(killGroup)
        Q_UNUSED(tree)
#endif
#ifdef Q_OS_LINUX
        if (killGroup)
            signalTraecliTree(tree, SIGKILL);
#endif
        if (!dying)
            return;
        m_dyingTrees.remove(dying.data());
        if (dying->state() != QProcess::NotRunning)
            dying->kill();
    });

    // Freed once the process has really exited; one already exiting is scheduled for deletion to avoid a leak
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, proc]() {
                m_dying.removeAll(proc);
                m_dyingTrees.remove(proc);
                proc->deleteLater();
            });
    if (proc->state() == QProcess::NotRunning) {
        m_dying.removeAll(proc);
        m_dyingTrees.remove(proc);
        proc->deleteLater();
    }
}

void ExternalCommandProvider::teardown()
{
    if (m_timeout) {
        m_timeout->stop();
        m_timeout->deleteLater();
        m_timeout = nullptr;
    }
    if (m_idleTimeout) {
        m_idleTimeout->stop();
        m_idleTimeout->deleteLater();
        m_idleTimeout = nullptr;
    }
    if (m_toolTimeout) {
        m_toolTimeout->stop();
        m_toolTimeout->deleteLater();
        m_toolTimeout = nullptr;
    }
    if (m_usageTimer) {
        m_usageTimer->stop();
        m_usageTimer->deleteLater();
        m_usageTimer = nullptr;
    }
    m_processGroupId = 0;
    if (m_proc) {
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();
}

void ExternalCommandProvider::reapDying()
{
    const QVector<QProcess *> dying = m_dying;
    m_dying.clear();
    for (QProcess *proc : dying) {
        if (!proc)
            continue;
#ifdef Q_OS_LINUX
        if (m_dyingTrees.contains(proc))
            signalTraecliTree(m_dyingTrees.value(proc), SIGKILL);
#endif
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(kShutdownWaitMs);
        }
        delete proc;
    }
    m_dyingTrees.clear();
}
