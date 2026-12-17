// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef COMMANDRUNNER_H
#define COMMANDRUNNER_H

#include "CommandAllowList.h"

#include "AgentLoop.h"

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

class AgentLoop;
class PatchApplier;
class QJsonObject;
class QTimer;

// Local command execution layer: registration of run_command / run_build / run_tests,
// allow list and risk assessment, user confirmation queue, process lifecycle. Command
// results go back to AgentLoop through the done callback; when user confirmation is
// needed, commandApprovalRequested notifies the UI. The module has no UI dependency.
class CommandRunner : public QObject
{
    Q_OBJECT

public:
    explicit CommandRunner(AgentLoop *agent, QObject *parent = nullptr);

    void setProjectRoot(const QString &root) { m_projectRoot = root; }
    void setAllowList(CommandAllowList *list) { m_allowList = list; }
    // Stay clear of staged files before running a command, and invalidate staged files
    // the command changed on disk (matched by fingerprint) afterwards.
    void setPatchApplier(PatchApplier *applier) { m_patchApplier = applier; }

    void registerTools();

    // Diagnostic exit-code interpretation: an empty result means exit code 0 or nothing
    // special. Static and public so probes can assert each tool's semantics without
    // actually spawning a process.
    static QString interpretExitCode(const QString &program, const QString &command,
                                     int exitCode);

    // Result of the command confirmation: when denied, the reason is returned to the model as the tool result.
    void resolveCommand(bool allowed);
    // Same, with an allow scope: when scope is not Once, the command is added to the allow list.
    void resolveCommand(bool allowed, CommandAllowScope scope);

    void stopAll(bool immediate); // cancel or destruct: kill every command's process group, no results returned
    // Synchronously reap commands that were canceled but are still exiting. Use only on
    // exit paths without an event loop.
    void reapDyingProcesses();

signals:
    void commandApprovalRequested(const QString &command, const QString &workingDir,
                                  const QString &program, int riskLevel,
                                  const QString &riskReason, const QString &purpose);
    void notice(const QString &message);

private:
    void registerCommandTool();
    void registerBuildTools();

    // Full state of one command execution. Each command owns its process, timeout timer,
    // output buffers and done callback, so no global "one command at a time" mutex is needed.
    struct CommandRun
    {
        QString line;               // raw command line, for display and echo back
        QString program;            // allow-list program name
        QString resolvedProgram;    // program actually launched (gradlew resolves to a script in the work dir)
        QString workingDir;
        QStringList args;
        int timeoutSec = 120;
        QString purpose;            // purpose supplied by the model, shown only in the confirmation dialog
        int riskLevel = 0;          // risk level (after any model upgrade), shown in the confirmation dialog
        QString riskReason;
        qint64 processGroupId = 0;
        QByteArray stdoutBuf;
        QByteArray stderrBuf;
        // Once over the in-memory cap, the full output of that stream spills to a temporary
        // file; the result carries the path for paged reading
        QSharedPointer<QFile> stdoutSpill;
        QSharedPointer<QFile> stderrSpill;
        bool outputTruncated = false;
        bool canceled = false;
        bool timedOut = false;
        QString pythonKey;          // session approval key for python calls (changing args needs no prompt)
        bool dangerous = false;     // destructive: skips the allow list / 「本次运行」 memory, always confirmed one by one
        bool readOnly = false;      // judged read-only locally: no need to invalidate upper-layer tool caches afterwards
        bool autoApproved = false;  // ran without a prompt, allowed by local rules / the allow list (for review)
        QProcess *process = nullptr;
        QTimer *timer = nullptr;
        std::function<void(const QJsonObject &)> done;
    };

    // Validate and prepare one command execution; when user confirmation is needed the id is
    // pushed onto the pending queue and startCommandProcess launches it once confirmed; when
    // no confirmation is needed (allow list / low risk / "allow all commands") it starts at once.
    // purpose / riskHint come from the model: purpose is only shown in the dialog, riskHint
    // can only raise the locally assessed risk.
    void runCommand(const QString &commandLine, const QString &relativeWorkDir, int timeoutSec,
                    AgentLoop::CancelToken token,
                    std::function<void(const QJsonObject &)> done,
                    const QString &purpose = QString(), const QString &riskHint = QString());

    CommandRun *commandRun(const QString &id);
    void startCommandProcess(const QString &id);
    void appendCommandOutput(const QString &id);
    void finishCommand(const QString &id, int exitCode, QProcess::ExitStatus status);
    void onCommandTimeout(const QString &id);
    void stopCommand(const QString &id, bool immediate);
    void showNextCommandApproval(); // one dialog at a time: the next appears after the head one is confirmed

    AgentLoop *m_agent = nullptr;
    PatchApplier *m_patchApplier = nullptr;
    CommandAllowList *m_allowList = nullptr; // command allow list (injected by the main window, may be null)
    QString m_projectRoot;

    // Concurrent command table + pending confirmation queue.
    QHash<QString, CommandRun> m_commandRuns;
    // Between stopCommand() and the actual process exit the entry is already gone from
    // m_commandRuns; track it here so destruction can still find and finish it synchronously.
    QVector<QProcess *> m_dyingProcesses;
    QStringList m_commandApprovalQueue;  // ids of commands awaiting confirmation (FIFO)
    QString m_commandApprovalHead;       // id of the command whose dialog is open (empty if none)
    int m_commandRunSeq = 0;             // command id counter
    // Python call keys approved in this session (in-project script = path + content hash;
    // pytest/unittest = module name). After the user picks 「本次运行」, the same script with
    // different args no longer prompts; once the content changes the hash stops matching
    // and confirmation is required again.
    QSet<QString> m_approvedPythonKeys;
};

#endif // COMMANDRUNNER_H
