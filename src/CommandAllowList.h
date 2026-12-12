// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef COMMANDALLOWLIST_H
#define COMMANDALLOWLIST_H

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

// Command allow scope: this time only / this session / permanent (written to the local config file)
enum class CommandAllowScope {
    Once = 0,
    Session = 1,
    Persistent = 2,
};

// Match granularity: the whole command / a read-only subcommand
//
// Why a second level: programs like git carry their semantics in the subcommand while arguments
// change almost every turn (git log -n 20, git log --oneline, git status --short). If only the exact
// whole command counted, the user would confirm every single variant and quickly fall into the habit
// of clicking through every prompt, which is more dangerous than no allowlist at all.
// So read-only subcommands are relaxed to subcommand granularity, while options that may execute
// external programs, write files or relocate the repository are excluded (see
// CommandAllowList::isUnsafeArg): as soon as one appears, matching falls back to an exact
// whole-command comparison, which amounts to asking for confirmation again.
enum class CommandMatch {
    Exact = 0,      // Program name + args item by item (original order) + working directory, all identical
    Subcommand = 1, // Program name + subcommand identical, and the working directory belongs to the same project
};

// Command risk: read-only / may write the project / destructive or networked.
// The levels only drive local policy on whether to prompt; a model-supplied hint can raise but never lower them.
enum class CommandRisk {
    Low = 0,    // Read-only: no file writes, no network, no project scripts
    Medium = 1, // Writes files or runs project code, but usually recoverable locally
    High = 2,   // May destroy data, reach network/credentials or execute arbitrary code
};

struct CommandRiskAssessment
{
    CommandRisk level = CommandRisk::High;
    QString reason;
};

// One allowed command. The default credential is "program name + args (item by item, original order) +
// working directory", and all three must match: those are exactly what the user confirmed in the dialog,
// so the credential must agree. Only entries with match == Subcommand (read-only git subcommands)
// relax to subcommand granularity, and their match scope stays within the same project directory.
struct CommandAllowEntry
{
    QString program;         // Program name (basename, e.g. git)
    QStringList args;        // Split arguments, original order preserved
    QString workDir;         // Absolute working directory path (normalized)
    QString commandLine;     // Original command line, for display only
    QString resolvedProgram; // Last resolved executable path, for verification
    CommandAllowScope scope = CommandAllowScope::Session;
    CommandMatch match = CommandMatch::Exact; // Granularity recorded at save time (persisted, never drifts with rule changes)
    QDateTime addedAt;
    QDateTime lastUsedAt;
    int useCount = 0;

    QString key() const; // Match key for the whole command (program name + args + working directory)

    // Whether this entry covers the request "program + args + workDir".
    // projectRoot: current project root, used at Subcommand granularity to tell whether two directories
    // belong to the same project.
    bool covers(const QString &program, const QStringList &args, const QString &workDir,
                const QString &projectRoot) const;
};

// AI command allowlist: session entries live in memory only, permanent ones are written to
// QStandardPaths::AppDataLocation/command_allowlist.json (grouped by project).
//
// Deliberately not stored inside the project: project config gets committed with the repository,
// so opening a repo that already contains a .handhammer/command_allowlist.json would grant
// permissions to yourself. Session history may live in the project; permission lists may not.
class CommandAllowList
{
public:
    // Permanent entries unused for this many days are dropped, avoiding "grant once, exempt forever"
    static constexpr int kExpireDays = 30;

    // Match key: program name + args + working directory, separated by control characters
    // (otherwise {"a b"} and {"a","b"} would produce the same key)
    static QString makeKey(const QString &program, const QStringList &args,
                           const QString &workDir);
    // Programs that run scripts or build files inside the project: the same command line can mean
    // something entirely different after repo content changes, so the UI offers no permanent allow, session only
    static bool isScriptHostingProgram(const QString &program);

    // How far this request may be relaxed: only a "clearly read-only git subcommand without dangerous
    // options" returns Subcommand, everything else is Exact
    static CommandMatch matchKind(const QString &program, const QStringList &args);
    // Whether a single argument could make the command execute external programs, touch files outside
    // the project or switch repositories: a hit blocks relaxation (execution is not refused, it is just confirmed item by item)
    static bool isUnsafeArg(const QString &arg);

    // Deterministic local risk assessment: decides whether the command can run directly (low risk) or must prompt.
    // A risk_hint from the model can only raise the level, never turn High into Low.
    static CommandRiskAssessment assessRisk(const QString &program, const QStringList &args);

    // Destructive commands: confirmed one by one even with "allow all commands" enabled.
    // Only covers programs and git subcommands that can delete data or change system state in a single
    // command; routine operations such as builds, tests and queries are excluded, otherwise the allow-all
    // mode would mean no supervision at all. A non-empty reason is shown in the UI as the rationale.
    static bool isDangerousCommand(const QString &program, const QStringList &args,
                                   QString *reason = nullptr);

    // "Allow all commands": no per-command confirmation except for destructive commands, and no program
    // allowlist restriction either. A global switch stored in QSettings (survives project changes).
    bool allowAllCommands() const;
    void setAllowAllCommands(bool on);

    static QString storagePath();

    // Switch project: session entries are dropped immediately and that project's permanent entries are loaded
    // (an empty path means no project)
    void setProjectRoot(const QString &root);
    QString projectRoot() const { return m_projectRoot; }

    void clearSession(); // Drop all session entries
    void clearAll();     // Drop all entries of the current project (permanent ones are also removed from disk)

    bool isAllowed(const QString &program, const QStringList &args,
                   const QString &workDir) const;
    // Update usage stats on a hit, so the management UI can sort and expire by "recently used"
    void touch(const QString &program, const QStringList &args, const QString &workDir);
    void remember(const QString &program, const QStringList &args, const QString &workDir,
                  const QString &commandLine, const QString &resolvedProgram,
                  CommandAllowScope scope);
    void removeAt(int index); // Index refers to entries()

    QVector<CommandAllowEntry> entries() const; // Session entries first, permanent entries after
    int sessionCount() const { return m_session.size(); }
    int persistentCount() const { return m_persistent.size(); }

    void load();        // Load permanent entries for the current project, dropping expired ones
    bool save() const;  // Read-modify-write: keeps other projects' entries in the file

private:
    // Index of the first entry covering the request (-1 when none)
    int indexCovering(const QVector<CommandAllowEntry> &list, const QString &program,
                      const QStringList &args, const QString &workDir) const;

    QString m_projectRoot;
    QVector<CommandAllowEntry> m_session;
    QVector<CommandAllowEntry> m_persistent;
};

#endif // COMMANDALLOWLIST_H
