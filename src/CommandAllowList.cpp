// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "CommandAllowList.h"

#include "LegacyPaths.h"
#include "SafeFileWriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

namespace {

// Internal key separator: a control character that practically never appears in command arguments
const QChar kArgSep(0x1f);
const QChar kWorkDirSep(0x1e);

// git subcommands that may be approved at "subcommand" granularity: all read-only, never write the
// work tree, never touch the network, never run hooks. Write operations (commit/merge/push/checkout/clean/...)
// always require an exact whole-command match.
// Listing them one by one is safer than "exclude writers": subcommands added by newer git versions then
// default to the untrusted side.
const QStringList &readOnlyGitSubcommands()
{
    static const QStringList list = {
        QStringLiteral("status"),     QStringLiteral("log"),          QStringLiteral("diff"),
        QStringLiteral("show"),       QStringLiteral("blame"),        QStringLiteral("rev-parse"),
        QStringLiteral("rev-list"),   QStringLiteral("describe"),     QStringLiteral("ls-files"),
        QStringLiteral("ls-tree"),    QStringLiteral("cat-file"),     QStringLiteral("shortlog"),
        QStringLiteral("grep"),       QStringLiteral("show-ref"),     QStringLiteral("for-each-ref"),
        QStringLiteral("cherry"),     QStringLiteral("whatchanged"),  QStringLiteral("count-objects"),
        QStringLiteral("check-ignore"),
    };
    return list;
}

QString normalizedDir(const QString &dir)
{
    if (dir.isEmpty())
        return QString();
    return QDir::cleanPath(dir);
}

bool isInsideProject(const QString &projectRoot, const QString &dir)
{
    if (projectRoot.isEmpty() || dir.isEmpty())
        return false;
    if (dir == projectRoot)
        return true;
    const QString prefix = projectRoot.endsWith(QLatin1Char('/'))
                               ? projectRoot
                               : projectRoot + QLatin1Char('/');
    return dir.startsWith(prefix);
}

// Working-directory comparison at Subcommand granularity: either identical, or both inside the same project.
// Running a git query from a subdirectory means the same as from the root and should not prompt again;
// directories outside the project never match (an outside directory may be another repository or any
// arbitrary system path).
bool sameProjectScope(const QString &projectRoot, const QString &a, const QString &b)
{
    if (a == b)
        return true;
    return isInsideProject(projectRoot, a) && isInsideProject(projectRoot, b);
}

QJsonObject entryToJson(const CommandAllowEntry &entry)
{
    QJsonObject object;
    object.insert(QStringLiteral("program"), entry.program);
    object.insert(QStringLiteral("args"), QJsonArray::fromStringList(entry.args));
    object.insert(QStringLiteral("workdir"), entry.workDir);
    object.insert(QStringLiteral("command"), entry.commandLine);
    object.insert(QStringLiteral("resolved_program"), entry.resolvedProgram);
    object.insert(QStringLiteral("match"), entry.match == CommandMatch::Subcommand
                                               ? QStringLiteral("subcommand")
                                               : QStringLiteral("exact"));
    object.insert(QStringLiteral("added_at"), entry.addedAt.toString(Qt::ISODate));
    object.insert(QStringLiteral("last_used_at"), entry.lastUsedAt.toString(Qt::ISODate));
    object.insert(QStringLiteral("use_count"), entry.useCount);
    return object;
}

CommandAllowEntry entryFromJson(const QJsonObject &object)
{
    CommandAllowEntry entry;
    entry.program = object.value(QStringLiteral("program")).toString();
    const QJsonArray args = object.value(QStringLiteral("args")).toArray();
    for (const QJsonValue &value : args)
        entry.args.append(value.toString());
    entry.workDir = object.value(QStringLiteral("workdir")).toString();
    entry.commandLine = object.value(QStringLiteral("command")).toString();
    entry.resolvedProgram = object.value(QStringLiteral("resolved_program")).toString();
    // Entries written by older versions have no match field: read them as "whole command"; upgrading must never widen permissions
    entry.match = object.value(QStringLiteral("match")).toString() == QLatin1String("subcommand")
                      ? CommandMatch::Subcommand
                      : CommandMatch::Exact;
    entry.addedAt = QDateTime::fromString(object.value(QStringLiteral("added_at")).toString(),
                                          Qt::ISODate);
    entry.lastUsedAt = QDateTime::fromString(
        object.value(QStringLiteral("last_used_at")).toString(), Qt::ISODate);
    entry.useCount = object.value(QStringLiteral("use_count")).toInt();
    entry.scope = CommandAllowScope::Persistent; // Anything read from disk is a persistent entry
    return entry;
}

// Read the whole file: entries of other projects must be written back unchanged on save, never overwritten wholesale
QJsonObject readStore()
{
    QFile file(CommandAllowList::storagePath());
    if (!file.open(QIODevice::ReadOnly))
        return QJsonObject();
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    return doc.isObject() ? doc.object() : QJsonObject();
}

bool hasAnyArg(const QStringList &args, const QStringList &values)
{
    for (const QString &arg : args) {
        if (values.contains(arg))
            return true;
    }
    return false;
}

CommandRiskAssessment gitRisk(const QStringList &args)
{
    if (args.isEmpty())
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","git subcommand is missing")};
    if (args.first() == QLatin1String("--version") || args.first() == QLatin1String("--help"))
        return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")};

    // Skip global options without side effects to find the real subcommand; global options that switch
    // repositories or inject config are treated as high risk right away
    int subIndex = -1;
    for (int i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QLatin1String("--no-pager") || arg == QLatin1String("--no-optional-locks")
            || arg == QLatin1String("--literal-pathspecs")
            || arg == QLatin1String("--glob-pathspecs")
            || arg == QLatin1String("--noglob-pathspecs")
            || arg == QLatin1String("--icase-pathspecs")) {
            continue;
        }
        if (arg == QLatin1String("-C") || arg == QLatin1String("--git-dir")
            || arg == QLatin1String("--work-tree") || arg == QLatin1String("-c")
            || arg == QLatin1String("--config-env")) {
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Switches the repository or injects configuration; needs manual confirmation")};
        }
        if (arg.startsWith(QLatin1Char('-')))
            return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Contains an unrecognized git global option")};
        subIndex = i;
        break;
    }
    if (subIndex < 0)
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","No git subcommand specified")};

    const QString sub = args.at(subIndex);
    const QStringList rest = args.mid(subIndex + 1);
    const QString first = rest.isEmpty() ? QString() : rest.first();

    if (readOnlyGitSubcommands().contains(sub)) {
        for (const QString &arg : rest) {
            if (CommandAllowList::isUnsafeArg(arg))
                return {CommandRisk::Medium,
                        QCoreApplication::translate("CommandAllowList","Contains options that may run external programs or read/write files outside the"
                                                                       " project")};
        }
        return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only query; writes no files and uses no network")};
    }

    if (sub == QLatin1String("branch")) {
        if (hasAnyArg(rest, {QStringLiteral("-d"), QStringLiteral("-D"),
                             QStringLiteral("--delete"), QStringLiteral("-m"),
                             QStringLiteral("-M"), QStringLiteral("--move"),
                             QStringLiteral("-c"), QStringLiteral("-C"),
                             QStringLiteral("--copy"), QStringLiteral("-f"),
                             QStringLiteral("--force"), QStringLiteral("-u"),
                             QStringLiteral("--set-upstream-to"),
                             QStringLiteral("--unset-upstream"),
                             QStringLiteral("--edit-description")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes or rewrites branches")};
        const bool listing =
            rest.isEmpty()
            || hasAnyArg(rest, {QStringLiteral("-l"), QStringLiteral("--list"),
                                 QStringLiteral("-a"), QStringLiteral("--all"),
                                 QStringLiteral("-r"), QStringLiteral("--remotes"),
                                 QStringLiteral("-v"), QStringLiteral("-vv"),
                                 QStringLiteral("--verbose"), QStringLiteral("--show-current"),
                                 QStringLiteral("--merged"), QStringLiteral("--no-merged"),
                                 QStringLiteral("--contains"), QStringLiteral("--no-contains"),
                                 QStringLiteral("--points-at"), QStringLiteral("--format")});
        return listing ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only branch query")}
                       : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Creates a branch")};
    }

    if (sub == QLatin1String("tag")) {
        if (hasAnyArg(rest, {QStringLiteral("-d"), QStringLiteral("--delete")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes tags")};
        const bool listing =
            rest.isEmpty()
            || hasAnyArg(rest, {QStringLiteral("-l"), QStringLiteral("--list"),
                                 QStringLiteral("-n"), QStringLiteral("--contains"),
                                 QStringLiteral("--no-contains"), QStringLiteral("--merged"),
                                 QStringLiteral("--no-merged"), QStringLiteral("--points-at"),
                                 QStringLiteral("--format"), QStringLiteral("--sort")});
        return listing ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only tag query")}
                       : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Creates a tag")};
    }

    if (sub == QLatin1String("remote")) {
        if (rest.isEmpty()
            || hasAnyArg(rest, {QStringLiteral("-v"), QStringLiteral("--verbose")})
            || first == QLatin1String("get-url"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only remote configuration query")};
        if (first == QLatin1String("show"))
            return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Contacts the remote repository")};
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Modifies the remote configuration")};
    }

    if (sub == QLatin1String("config")) {
        if (hasAnyArg(rest, {QStringLiteral("--global"), QStringLiteral("--system"),
                             QStringLiteral("--unset"), QStringLiteral("--unset-all"),
                             QStringLiteral("--replace-all"), QStringLiteral("--add"),
                             QStringLiteral("--edit"), QStringLiteral("-e")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Modifies the local or global git configuration")};
        if (hasAnyArg(rest, {QStringLiteral("--get"), QStringLiteral("--get-all"),
                             QStringLiteral("--get-regexp"), QStringLiteral("--list"),
                             QStringLiteral("-l")}))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only git configuration query")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Writes the repository configuration")};
    }

    if (sub == QLatin1String("stash")) {
        if (first == QLatin1String("list") || first == QLatin1String("show"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only stash query")};
        if (first == QLatin1String("drop") || first == QLatin1String("clear"))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Discards stash contents")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Modifies the stash")};
    }

    if (sub == QLatin1String("reflog")) {
        if (rest.isEmpty() || first == QLatin1String("show"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only reflog query")};
        if (first == QLatin1String("expire") || first == QLatin1String("delete"))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes reflog entries")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Modifies the reflog")};
    }

    if (sub == QLatin1String("worktree")) {
        if (rest.isEmpty() || first == QLatin1String("list"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only worktree query")};
        if (first == QLatin1String("add"))
            return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Creates a worktree")};
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes or rewrites worktrees")};
    }

    if (sub == QLatin1String("submodule")) {
        if (first == QLatin1String("status") || first == QLatin1String("summary"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only submodule query")};
        if (first == QLatin1String("foreach")
            || (first == QLatin1String("update")
                && hasAnyArg(rest, {QStringLiteral("--remote")})))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Runs commands or contacts remote submodules")};
        if (first == QLatin1String("deinit"))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Removes the submodule working tree")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Modifies the submodule configuration")};
    }

    if (sub == QLatin1String("notes")) {
        if (first == QLatin1String("list") || first == QLatin1String("show"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only git notes query")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Modifies git notes")};
    }

    if (sub == QLatin1String("push") || sub == QLatin1String("clone")
        || sub == QLatin1String("filter-branch") || sub == QLatin1String("filter-repo")
        || sub == QLatin1String("gc") || sub == QLatin1String("prune")
        || sub == QLatin1String("credential") || sub == QLatin1String("send-email")
        || sub == QLatin1String("daemon") || sub == QLatin1String("instaweb")
        || sub == QLatin1String("lfs"))
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Uses the network, rewrites history or handles credentials")};

    if (sub == QLatin1String("clean")) {
        if (hasAnyArg(rest, {QStringLiteral("-n"), QStringLiteral("--dry-run")}))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Only previews what clean would remove; deletes nothing")};
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes untracked files")};
    }

    if (sub == QLatin1String("reset")) {
        if (hasAnyArg(rest, {QStringLiteral("--hard"), QStringLiteral("--keep"),
                             QStringLiteral("--merge")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Discards workspace changes")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Moves branches or the index")};
    }

    if (sub == QLatin1String("checkout")) {
        if (hasAnyArg(rest, {QStringLiteral("--"), QStringLiteral("."),
                             QStringLiteral("-f"), QStringLiteral("--force"),
                             QStringLiteral("-B"), QStringLiteral("--orphan")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","May overwrite or discard workspace changes")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Switches branches or restores files")};
    }

    if (sub == QLatin1String("restore"))
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Overwrites workspace files")};
    if (sub == QLatin1String("switch")) {
        if (hasAnyArg(rest, {QStringLiteral("-f"), QStringLiteral("--force"),
                             QStringLiteral("--discard-changes")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Discards workspace changes")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Switches branches")};
    }
    if (sub == QLatin1String("rm")) {
        if (hasAnyArg(rest, {QStringLiteral("--cached")}))
            return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Modifies the index")};
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes workspace files")};
    }
    if (sub == QLatin1String("mv") || sub == QLatin1String("add")
        || sub == QLatin1String("commit") || sub == QLatin1String("merge")
        || sub == QLatin1String("rebase") || sub == QLatin1String("cherry-pick")
        || sub == QLatin1String("revert") || sub == QLatin1String("am")
        || sub == QLatin1String("apply") || sub == QLatin1String("init"))
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Modifies the repository or workspace")};

    if (sub == QLatin1String("fetch") || sub == QLatin1String("pull"))
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Contacts the remote and updates local refs")};

    return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Unrecognized git subcommand, treated as high risk")};
}

CommandRiskAssessment pythonRisk(const QStringList &args)
{
    if (args.isEmpty())
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","An interactive interpreter may stay open for a long time")};

    bool scriptSeen = false;
    bool onlyHelp = true;
    for (int i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QLatin1String("-V") || arg == QLatin1String("--version")
            || arg == QLatin1String("-h") || arg == QLatin1String("--help")) {
            continue;
        }
        onlyHelp = false;
        if (arg == QLatin1String("-c"))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Runs arbitrary Python code")};
        if (arg == QLatin1String("-m")) {
            const QString module = i + 1 < args.size() ? args.at(i + 1) : QString();
            if (module == QLatin1String("pytest") || module == QLatin1String("unittest"))
                return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Runs test code from the project")};
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Loads and runs an arbitrary Python module")};
        }
        if (arg == QLatin1String("-"))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Runs code from standard input")};
        if (!arg.startsWith(QLatin1Char('-')))
            scriptSeen = true;
    }
    if (onlyHelp)
        return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")};
    if (scriptSeen)
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Runs a script from the project")};
    return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Cannot tell what Python will run")};
}

CommandRiskAssessment adbRisk(const QStringList &args)
{
    if (args.isEmpty())
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","No adb subcommand specified")};
    const QString sub = args.first();
    if (sub == QLatin1String("version") || sub == QLatin1String("devices")
        || sub == QLatin1String("get-state") || sub == QLatin1String("wait-for-device"))
        return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only device status query")};
    if (sub == QLatin1String("logcat")) {
        if (hasAnyArg(args, {QStringLiteral("-d")}))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Reads the log once")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Streams the log continuously and may not exit")};
    }
    if (sub == QLatin1String("shell") || sub == QLatin1String("root")
        || sub == QLatin1String("unroot") || sub == QLatin1String("remount")
        || sub == QLatin1String("reboot") || sub == QLatin1String("sideload")
        || sub == QLatin1String("install") || sub == QLatin1String("uninstall")
        || sub == QLatin1String("push") || sub == QLatin1String("pull")
        || sub == QLatin1String("disable-verity") || sub == QLatin1String("enable-verity"))
        return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Modifies the device or runs commands on it")};
    return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Operates on the device")};
}

CommandRiskAssessment buildToolRisk(const QString &program, const QStringList &args)
{
    const QString p = program.toLower();
    const bool help = hasAnyArg(args, {QStringLiteral("--version"), QStringLiteral("-version"),
                                       QStringLiteral("--help"), QStringLiteral("-h")});
    if (p == QLatin1String("cmake")) {
        if (hasAnyArg(args, {QStringLiteral("-P"), QStringLiteral("--script"),
                             QStringLiteral("-E"), QStringLiteral("--install")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Runs scripts or installs files")};
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Configures or builds the project")}};
    }
    if (p == QLatin1String("ninja")) {
        if (hasAnyArg(args, {QStringLiteral("-t")})) {
            if (hasAnyArg(args, {QStringLiteral("clean")}))
                return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Deletes build artifacts")};
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only build graph query")};
        }
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Builds the project")}};
    }
    if (p == QLatin1String("make")) {
        if (hasAnyArg(args, {QStringLiteral("install"), QStringLiteral("uninstall")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Writes to system directories")};
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Builds the project")}};
    }
    if (p == QLatin1String("ctest")) {
        if (hasAnyArg(args, {QStringLiteral("-N"), QStringLiteral("--show-only")}))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Only lists test cases")};
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Runs tests")}};
    }
    if (p == QLatin1String("gradle") || p == QLatin1String("gradlew"))
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Runs build tasks")}};
    if (p == QLatin1String("cargo")) {
        if (hasAnyArg(args, {QStringLiteral("install"), QStringLiteral("publish"),
                             QStringLiteral("add"), QStringLiteral("remove"),
                             QStringLiteral("update"), QStringLiteral("login"),
                             QStringLiteral("logout")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Uses the network or modifies dependencies")};
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Builds or tests the project")}};
    }
    if (p == QLatin1String("go")) {
        if (args.isEmpty() || args.first() == QLatin1String("version"))
            return {CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version query")};
        if (args.first() == QLatin1String("run") || args.first() == QLatin1String("generate")
            || args.first() == QLatin1String("install") || args.first() == QLatin1String("get"))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Runs code or accesses the network")};
        return {CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Builds or tests the project")};
    }
    if (p == QLatin1String("npm")) {
        if (hasAnyArg(args, {QStringLiteral("install"), QStringLiteral("ci"),
                             QStringLiteral("add"), QStringLiteral("remove"),
                             QStringLiteral("update"), QStringLiteral("publish"),
                             QStringLiteral("exec")}))
            return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Uses the network or runs install scripts")};
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Runs project scripts")}};
    }
    if (p == QLatin1String("node") || p == QLatin1String("java"))
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version/help query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Runs project code")}};
    if (p == QLatin1String("gcc") || p == QLatin1String("g++")
        || p == QLatin1String("clang") || p == QLatin1String("clang++"))
        return {help ? CommandRiskAssessment{CommandRisk::Low, QCoreApplication::translate("CommandAllowList","Read-only version query")}
                     : CommandRiskAssessment{CommandRisk::Medium, QCoreApplication::translate("CommandAllowList","Compiles and writes output files")}};
    return {CommandRisk::High, QCoreApplication::translate("CommandAllowList","Unrecognized program, treated as high risk")};
}

} // namespace

constexpr int CommandAllowList::kExpireDays;

QString CommandAllowEntry::key() const
{
    return CommandAllowList::makeKey(program, args, normalizedDir(workDir));
}

bool CommandAllowEntry::covers(const QString &program, const QStringList &args,
                              const QString &workDir, const QString &projectRoot) const
{
    if (program != this->program)
        return false;

    const QString candidateDir = normalizedDir(workDir);

    if (match != CommandMatch::Subcommand) {
        // Exact match: program name, every argument, and working directory must all be identical
        return key() == CommandAllowList::makeKey(program, args, candidateDir);
    }

    // Subcommand matching. Both sides must still satisfy the "may be relaxed" conditions:
    // if the rule was later tightened (some option turned out unsafe), old entries expire too and fall
    // back to per-command confirmation.
    if (CommandAllowList::matchKind(program, this->args) != CommandMatch::Subcommand)
        return false;
    if (CommandAllowList::matchKind(program, args) != CommandMatch::Subcommand)
        return false;
    if (this->args.first() != args.first())
        return false; // matchKind already guarantees both sides have non-empty arguments
    return sameProjectScope(projectRoot, normalizedDir(this->workDir), candidateDir);
}

QString CommandAllowList::makeKey(const QString &program, const QStringList &args,
                                 const QString &workDir)
{
    QString key = program;
    for (const QString &arg : args)
        key += kArgSep + arg;
    key += kWorkDirSep + workDir;
    return key;
}

bool CommandAllowList::isScriptHostingProgram(const QString &program)
{
    // These programs really execute build files or scripts inside the project: the same command line can
    // behave completely differently once repository content changes (branch switch, pull), so they are
    // never permanently approved
    static const QStringList programs = {
        QStringLiteral("make"),    QStringLiteral("cmake"),  QStringLiteral("ninja"),
        QStringLiteral("ctest"),   QStringLiteral("gradle"), QStringLiteral("gradlew"),
        QStringLiteral("python"),  QStringLiteral("python3"), QStringLiteral("node"),
        QStringLiteral("npm"),     QStringLiteral("cargo"),  QStringLiteral("go"),
        QStringLiteral("java"),
    };
    return programs.contains(program);
}

CommandMatch CommandAllowList::matchKind(const QString &program, const QStringList &args)
{
    // Only git has a clear, stable "subcommand" level. For make, adb, gradle and the like the argument
    // meaning depends on position, so relaxing to the subcommand has no reliable basis and they always
    // keep exact whole-command matching.
    if (program != QLatin1String("git") || args.isEmpty())
        return CommandMatch::Exact;

    // The subcommand must be the first argument. git global options may precede the subcommand
    // (git -C /elsewhere status, git -c alias.x='!sh' status, git --exec-path=... status);
    // such forms are never relaxed, since they can switch repositories, inject config, or run arbitrary commands.
    if (!readOnlyGitSubcommands().contains(args.first()))
        return CommandMatch::Exact;

    for (int i = 1; i < args.size(); ++i) {
        if (isUnsafeArg(args.at(i)))
            return CommandMatch::Exact;
    }
    return CommandMatch::Subcommand;
}

bool CommandAllowList::isUnsafeArg(const QString &arg)
{
    // Reject only options that make git run external programs, read or write files outside the project,
    // write project files, or switch repositories.
    //
    // Short options are deliberately not blocked: after a subcommand -c means combined diff (git log -c),
    // -C means copy detection, -p means patch output, and -o is read-only in grep/ls-files. They are global
    // options only before the subcommand, and that form has a non-subcommand first argument that matchKind already rejects.
    static const QStringList unsafe = {
        QStringLiteral("--config-env"),          // Injects config
        QStringLiteral("--exec-path"),           // Switches git's internal command directory
        QStringLiteral("--upload-pack"),         // Specifies a remote-side program
        QStringLiteral("--receive-pack"),        // Same as above
        QStringLiteral("--git-dir"),             // Switches repository
        QStringLiteral("--work-tree"),           // Switches work tree
        QStringLiteral("--template"),            // Specifies a template directory
        QStringLiteral("--output"),              // Writes a file
        QStringLiteral("--paginate"),            // Hands off to an external pager
        QStringLiteral("--open-files-in-pager"), // Hands off to an external pager
        QStringLiteral("--ext-diff"),            // Runs diff.external
        QStringLiteral("--textconv"),            // Runs the textconv driver
        QStringLiteral("--show-signature"),      // Runs gpg
        QStringLiteral("--no-index"),            // Reads arbitrary files outside the project
    };
    for (const QString &option : unsafe) {
        if (arg == option)
            return true;
        if (arg.startsWith(option + QLatin1Char('='))) // --opt=value form
            return true;
    }
    return false;
}

CommandRiskAssessment CommandAllowList::assessRisk(const QString &program, const QStringList &args)
{
    const QString p = program.toLower();
    if (p == QLatin1String("git"))
        return gitRisk(args);
    if (p.startsWith(QLatin1String("python")))
        return pythonRisk(args);
    if (p == QLatin1String("adb"))
        return adbRisk(args);
    // Programs outside the whitelist never reach here anyway; still treat them as high risk so a future
    // whitelist expansion does not silently approve them.
    return buildToolRisk(p, args);
}

bool CommandAllowList::isDangerousCommand(const QString &program, const QStringList &args,
                                          QString *reason)
{
    const QString p = QFileInfo(program).fileName().toLower();
    const auto hit = [reason](const QString &text) {
        if (reason)
            *reason = text;
        return true;
    };
    const auto hasArg = [&args](const QStringList &candidates) {
        for (const QString &arg : args) {
            if (candidates.contains(arg))
                return true;
        }
        return false;
    };

    // A single command can delete/overwrite files, destroy a device, kill processes, or change system state
    static const QStringList destructivePrograms = {
        QStringLiteral("rm"),       QStringLiteral("rmdir"),   QStringLiteral("unlink"),
        QStringLiteral("shred"),    QStringLiteral("dd"),      QStringLiteral("truncate"),
        QStringLiteral("wipefs"),   QStringLiteral("blkdiscard"),
        QStringLiteral("fdisk"),    QStringLiteral("sfdisk"),  QStringLiteral("gdisk"),
        QStringLiteral("parted"),   QStringLiteral("mkswap"),
        QStringLiteral("kill"),     QStringLiteral("killall"), QStringLiteral("pkill"),
        QStringLiteral("shutdown"), QStringLiteral("reboot"),  QStringLiteral("poweroff"),
        QStringLiteral("halt"),     QStringLiteral("sudo"),    QStringLiteral("su"),
        QStringLiteral("doas"),     QStringLiteral("pkexec"),
    };
    if (destructivePrograms.contains(p) || p.startsWith(QLatin1String("mkfs")))
        return hit(QCoreApplication::translate("CommandAllowList","Deletes or overwrites files, destroys devices or changes system state"));

    if ((p == QLatin1String("chmod") || p == QLatin1String("chown")
         || p == QLatin1String("chgrp"))
        && hasArg({QStringLiteral("-R"), QStringLiteral("--recursive")}))
        return hit(QCoreApplication::translate("CommandAllowList","Recursively changes permissions or ownership, possibly affecting files outside"
                                                                  " the project"));

    if (p == QLatin1String("find")
        && hasArg({QStringLiteral("-delete"), QStringLiteral("-exec"),
                   QStringLiteral("-execdir"), QStringLiteral("-ok")}))
        return hit(QCoreApplication::translate("CommandAllowList","find deletes files or runs external programs"));

    if (p == QLatin1String("rsync")
        && hasArg({QStringLiteral("--delete"), QStringLiteral("--delete-before"),
                   QStringLiteral("--delete-after"), QStringLiteral("--delete-delay")}))
        return hit(QCoreApplication::translate("CommandAllowList","rsync --delete removes extra files at the destination"));

    if (p != QLatin1String("git") || args.isEmpty())
        return false;

    // Only look at arguments after the subcommand: any f in a short option means force (-f, -fd, -fdx)
    const auto forceFlag = [&args]() {
        for (int i = 1; i < args.size(); ++i) {
            const QString &arg = args.at(i);
            if (arg == QLatin1String("--force") || arg == QLatin1String("-f")
                || arg.startsWith(QLatin1String("--force-with-lease")))
                return true;
            if (arg.startsWith(QLatin1Char('-')) && !arg.startsWith(QLatin1String("--"))
                && arg.contains(QLatin1Char('f')))
                return true;
        }
        return false;
    };

    const QString sub = args.first();
    if (sub == QLatin1String("rm"))
        return hit(QCoreApplication::translate("CommandAllowList","git rm deletes workspace files"));
    if (sub == QLatin1String("reset") && hasArg({QStringLiteral("--hard")}))
        return hit(QCoreApplication::translate("CommandAllowList","git reset --hard discards workspace changes"));
    if (sub == QLatin1String("clean")
        && !hasArg({QStringLiteral("-n"), QStringLiteral("--dry-run")}) && forceFlag())
        return hit(QCoreApplication::translate("CommandAllowList","git clean deletes untracked files"));
    if (sub == QLatin1String("push") && forceFlag())
        return hit(QCoreApplication::translate("CommandAllowList","Force push rewrites the remote history"));
    if (sub == QLatin1String("branch")
        && hasArg({QStringLiteral("-D"), QStringLiteral("-d"), QStringLiteral("--delete")}))
        return hit(QCoreApplication::translate("CommandAllowList","Deletes a branch"));
    if (sub == QLatin1String("checkout")
        && hasArg({QStringLiteral("--"), QStringLiteral("."), QStringLiteral("-f"),
                   QStringLiteral("--force")}))
        return hit(QCoreApplication::translate("CommandAllowList","git checkout overwrites workspace files"));
    if (sub == QLatin1String("restore"))
        return hit(QCoreApplication::translate("CommandAllowList","git restore overwrites workspace files"));
    if (sub == QLatin1String("stash")
        && hasArg({QStringLiteral("drop"), QStringLiteral("clear")}))
        return hit(QCoreApplication::translate("CommandAllowList","Discards stash entries"));
    return false;
}

bool CommandAllowList::allowAllCommands() const
{
    return QSettings().value(QStringLiteral("ai/allowAllCommands"), false).toBool();
}

void CommandAllowList::setAllowAllCommands(bool on)
{
    QSettings().setValue(QStringLiteral("ai/allowAllCommands"), on);
}

QString CommandAllowList::storagePath()
{
    const QString dir = LegacyPaths::appDataDir();
    if (dir.isEmpty())
        return QString();
    return dir + QStringLiteral("/command_allowlist.json");
}

void CommandAllowList::setProjectRoot(const QString &root)
{
    // Normalization: the same project opened through different spellings such as symlinks must still hit the same persistent entries
    QString canonical;
    if (!root.isEmpty()) {
        canonical = QFileInfo(root).canonicalFilePath();
        if (canonical.isEmpty())
            canonical = QDir(root).absolutePath();
    }

    // Session entries are valid only for the current project: a project switch discards them
    m_session.clear();
    if (canonical == m_projectRoot)
        return;
    m_projectRoot = canonical;
    load();
}

void CommandAllowList::clearSession()
{
    m_session.clear();
}

void CommandAllowList::clearAll()
{
    m_session.clear();
    m_persistent.clear();
    save(); // An empty list removes this project from the file
}

int CommandAllowList::indexCovering(const QVector<CommandAllowEntry> &list,
                                    const QString &program, const QStringList &args,
                                    const QString &workDir) const
{
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).covers(program, args, workDir, m_projectRoot))
            return i;
    }
    return -1;
}

bool CommandAllowList::isAllowed(const QString &program, const QStringList &args,
                                 const QString &workDir) const
{
    return indexCovering(m_session, program, args, workDir) >= 0
        || indexCovering(m_persistent, program, args, workDir) >= 0;
}

void CommandAllowList::touch(const QString &program, const QStringList &args,
                             const QString &workDir)
{
    QVector<CommandAllowEntry> *list = &m_session;
    int index = indexCovering(m_session, program, args, workDir);
    if (index < 0) {
        list = &m_persistent;
        index = indexCovering(m_persistent, program, args, workDir);
    }
    if (index < 0)
        return;
    CommandAllowEntry &entry = (*list)[index];
    entry.lastUsedAt = QDateTime::currentDateTime();
    ++entry.useCount;
}

void CommandAllowList::remember(const QString &program, const QStringList &args,
                                const QString &workDir, const QString &commandLine,
                                const QString &resolvedProgram, CommandAllowScope scope)
{
    // Without a project there is no "same directory" semantics, so nothing is approved
    if (scope == CommandAllowScope::Once || m_projectRoot.isEmpty())
        return;

    CommandAllowEntry entry;
    entry.program = program;
    entry.args = args;
    entry.workDir = workDir;
    entry.commandLine = commandLine;
    entry.resolvedProgram = resolvedProgram;
    entry.scope = scope;
    entry.match = matchKind(program, args);
    entry.addedAt = QDateTime::currentDateTime();
    entry.lastUsedAt = entry.addedAt;
    entry.useCount = 1;

    // Old records covered by the new one are removed too: one subcommand keeps a single entry, and
    // promoting "本次运行" to permanent leaves no residue. Only covered (narrower or equal) old records
    // are merged away, so permissions are never widened: when a wider old record matched the new command,
    // isAllowed already hit and this code is never reached.
    for (int i = m_session.size() - 1; i >= 0; --i) {
        if (entry.covers(m_session.at(i).program, m_session.at(i).args,
                         m_session.at(i).workDir, m_projectRoot))
            m_session.remove(i);
    }
    bool persistentPruned = false;
    for (int i = m_persistent.size() - 1; i >= 0; --i) {
        if (entry.covers(m_persistent.at(i).program, m_persistent.at(i).args,
                         m_persistent.at(i).workDir, m_projectRoot)) {
            m_persistent.remove(i);
            persistentPruned = true;
        }
    }

    if (scope == CommandAllowScope::Persistent) {
        m_persistent.append(entry);
        save();
    } else {
        m_session.append(entry);
        // Covered persistent entries must be persisted too, or they reappear from disk on next launch
        if (persistentPruned)
            save();
    }
}

void CommandAllowList::removeAt(int index)
{
    if (index < 0)
        return;
    if (index < m_session.size()) {
        m_session.remove(index);
        return;
    }
    const int persistentIndex = index - m_session.size();
    if (persistentIndex >= m_persistent.size())
        return;
    m_persistent.remove(persistentIndex);
    save();
}

QVector<CommandAllowEntry> CommandAllowList::entries() const
{
    QVector<CommandAllowEntry> all = m_session;
    all += m_persistent;
    return all;
}

void CommandAllowList::load()
{
    m_persistent.clear();
    if (m_projectRoot.isEmpty())
        return;

    const QJsonObject store = readStore();
    const QJsonObject projects = store.value(QStringLiteral("projects")).toObject();
    const QJsonArray entries = projects.value(m_projectRoot).toObject()
                                   .value(QStringLiteral("entries"))
                                   .toArray();

    const QDateTime now = QDateTime::currentDateTime();
    for (const QJsonValue &value : entries) {
        CommandAllowEntry entry = entryFromJson(value.toObject());
        if (entry.program.isEmpty() || entry.workDir.isEmpty())
            continue;
        // Long-unused entries expire automatically: the allow list must not become a "permanent free pass"
        const QDateTime last = entry.lastUsedAt.isValid() ? entry.lastUsedAt : entry.addedAt;
        if (last.isValid() && last.daysTo(now) > kExpireDays)
            continue;
        m_persistent.append(entry);
    }
}

bool CommandAllowList::save() const
{
    const QString path = storagePath();
    if (path.isEmpty() || m_projectRoot.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonObject store = readStore();
    store.insert(QStringLiteral("version"), 1);
    QJsonObject projects = store.value(QStringLiteral("projects")).toObject();

    QJsonArray entries;
    for (const CommandAllowEntry &entry : m_persistent)
        entries.append(entryToJson(entry));

    QJsonObject project;
    project.insert(QStringLiteral("root"), m_projectRoot);
    project.insert(QStringLiteral("entries"), entries);
    projects.insert(m_projectRoot, project);
    store.insert(QStringLiteral("projects"), projects);

    // The allow list is config shared across projects: write the whole JSON atomically, since a truncated file would invalidate every project's list
    return safeWriteFile(path, QJsonDocument(store).toJson(QJsonDocument::Indented));
}
