// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "OpenAiCompatProvider.h"

#include "AgentLoop.h"
#include "CommandRunner.h"
#include "Diagnostics.h"
#include "EditProposal.h"
#include "GitTools.h"
#include "HttpStreamTransport.h"
#include "IndexTools.h"
#include "PatchApplier.h"
#include "ProjectTools.h"
#include "PromptBuilder.h"
#include "RepoMap.h"
#include "RunStore.h"
#include "SystemInfo.h"
#include "TlsPolicy.h"
#include "WorkspaceCheckpoint.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

Q_LOGGING_CATEGORY(lcProvider, "handhammer.ai.provider")

namespace {

constexpr int kMaxAnswerBytes = 16 * 1024 * 1024;  // 16 MiB
// Request body limit: attached files/selection go into the request in full, and the server would
// most likely reject an oversized body anyway, so block it locally with a clear message instead.
constexpr int kMaxRequestBytes = 8 * 1024 * 1024;  // 8 MiB
// Amount added to the task's daily budget when the user chooses "继续执行".
constexpr qint64 kTaskExtraPromptTokens = 1000000;
constexpr int kTaskExtraRounds = 128;
constexpr qint64 kTaskExtraActiveMs = 60LL * 60 * 1000;

} // namespace

OpenAiCompatProvider::OpenAiCompatProvider(QObject *parent)
    : AiProvider(parent)
    , m_agent(new AgentLoop(this))
    , m_patches(new PatchApplier(m_agent, this))
    , m_commands(new CommandRunner(m_agent, this))
    , m_transport(new HttpStreamTransport(this))
{
    // commitApprovalRequested uses a queued connection: the confirmation dialog must appear outside
    // the tool callback, so no event loop is nested inside the AgentLoop response-parsing stack.
    qRegisterMetaType<QVector<EditProposal>>("QVector<EditProposal>");

    m_patches->setInvalidateCache([this]() { invalidateToolCache(); });
    m_commands->setPatchApplier(m_patches);
    // The run snapshot records the backend that produced it, so the resume entry point can decide whether to continue.
    m_agent->setProviderId(QStringLiteral("openai"));

    // Extend the run snapshot with tool-side state: evidence, read coverage, staged patches and pending approvals.
    m_agent->setRunStateAugment([this](RunRecord &record) {
        record.evidence = evidenceJson();
        record.readRanges = readCoverageJson();
        record.pendingPatches = m_patches->stagedSnapshot();
        record.approvals = m_pendingApprovals;
        record.readBytes = m_readStats.totalBytes;
        record.rereadBytes = m_readStats.rereadBytes;
        record.forcedReads = m_readStats.forceReasons.size();
        record.refetchBytes = m_readStats.refetchBytes;
        record.refetchRounds = m_readStats.refetchRounds;
        record.externalWrites = m_patches->externalWriteCount();
        record.patchVerifyCalls = m_patches->verifyCalls();
        record.patchVerifyFailures = m_patches->verifyFailures();
        record.patchVerifyFixes = m_patches->verifyFixes();
        record.privilegedCalls = m_privilegedCalls;
    });

    // Tool-layer signals are all surfaced through the Provider, so the UI depends only on the Provider interface.
    connect(m_patches, &PatchApplier::commitApprovalRequested, this,
            [this](const QVector<EditProposal> &edits, const QString &summary,
                   const QString &reason) {
                // Time spent waiting for human approval does not count as active time, so long tasks do not hit the limit while waiting
                m_agent->pauseForApproval();
                QJsonArray paths;
                for (const EditProposal &edit : edits)
                    paths.append(edit.path);
                m_pendingApprovals.append(QJsonObject{
                    {QStringLiteral("kind"), QStringLiteral("commit")},
                    {QStringLiteral("summary"), summary},
                    {QStringLiteral("reason"), reason},
                    {QStringLiteral("paths"), paths}});
                ++m_privilegedCalls;
                emit commitApprovalRequested(edits, summary, reason);
            });
    connect(m_patches, &PatchApplier::editsProposed, this, &AiProvider::editsProposed);
    connect(m_patches, &PatchApplier::notice, this, &AiProvider::notice);
    connect(m_commands, &CommandRunner::commandApprovalRequested, this,
            [this](const QString &command, const QString &workingDir, const QString &program,
                   int riskLevel, const QString &riskReason, const QString &purpose) {
                // Same as above: pause active timing and the total limit while the command dialog is open
                m_agent->pauseForApproval();
                m_pendingApprovals.append(QJsonObject{
                    {QStringLiteral("kind"), QStringLiteral("command")},
                    {QStringLiteral("command"), command},
                    {QStringLiteral("program"), program},
                    {QStringLiteral("risk_level"), riskLevel},
                    {QStringLiteral("risk_reason"), riskReason},
                    {QStringLiteral("purpose"), purpose}});
                ++m_privilegedCalls;
                emit commandApprovalRequested(command, workingDir, program, riskLevel,
                                              riskReason, purpose);
            });
    connect(m_commands, &CommandRunner::notice, this, &AiProvider::notice);

    // ---- Single request in non-tool mode: HttpStreamTransport handles the network and parsing ----
    connect(m_transport, &HttpStreamTransport::textChunk, this, [this](const QString &text) {
        m_fullText += text;
        emit chunk(text);
    });
    connect(m_transport, &HttpStreamTransport::completed, this, [this](bool truncated) {
        m_active = false;
        const bool editsDiscarded = extractEditProposalsIfComplete(truncated);
        if (AgentLoop::looksLikeToolCallLeak(m_fullText))
            notifyToolCallLeak();
        if (truncated && !editsDiscarded)
            emit notice(tr("The reply was truncated at the length limit and may be incomplete"));
        emit finished();
    });
    connect(m_transport, &HttpStreamTransport::requestFailed, this,
            [this](const QString &message) {
        if (!m_active)
            return; // Do not report anything once canceled
        m_active = false;
        // Answer failed: staged patches are not applied, leaving the workspace untouched
        m_patches->reset();
        m_commands->stopAll(false); // Failure paths such as a total timeout: do not leave commands running in the background
        emit failed(message);
    });
    connect(m_transport, &HttpStreamTransport::notice, this, &AiProvider::notice);
    connect(m_transport, &HttpStreamTransport::tlsPinLearned, this,
            [this](const QString &host, const QString &pinSha256,
                   const QSslCertificate &certificate) {
        m_config.tlsPinHost = host;
        m_config.tlsPins = TlsPolicy::appendPin(m_config.tlsPins, pinSha256);
        emit tlsPinLearned(host, pinSha256, certificate);
    });
    connect(m_transport, &HttpStreamTransport::tlsPinMismatch, this,
            &OpenAiCompatProvider::tlsPinMismatch);
    connect(m_transport, &HttpStreamTransport::tlsTrustRequired, this,
            &OpenAiCompatProvider::tlsTrustRequired);

    // AgentLoop reports the terminal state of the tool-call loop; convert it into a Provider state here
    connect(m_agent, &AgentLoop::chunk, this, [this](const QString &text) {
        if (m_fullText.size() + text.size() > kMaxAnswerBytes) {
            m_active = false;
            m_agent->cancel();
            emit failed(tr("Response too large (over %1 MB), aborted").arg(kMaxAnswerBytes / (1024 * 1024)));
            return;
        }
        m_fullText += text;
        emit chunk(text);
    });
    connect(m_agent, &AgentLoop::streamReset, this, [this](int chars) {
        if (chars > 0)
            m_fullText.chop(qMin(chars, m_fullText.size()));
        emit streamReset(chars);
    });
    connect(m_agent, &AgentLoop::status, this, &AiProvider::status);
    connect(m_agent, &AgentLoop::toolEvent, this, &AiProvider::toolEvent);
    // Accumulate this run's delta into the task record before forwarding to the UI, so the task totals are current when usage arrives.
    connect(m_agent, &AgentLoop::usage, this,
            [this](int promptTokens, int completionTokens, int totalTokens, int toolCalls,
                   qint64 activeMs, qint64 wallMs, int rounds) {
                recordTaskUsage(promptTokens, completionTokens, toolCalls, rounds, activeMs);
                emit usage(promptTokens, completionTokens, totalTokens, toolCalls, activeMs,
                           wallMs, rounds);
            });
    connect(m_agent, &AgentLoop::contextOverflow, this, &AiProvider::contextOverflow);
    // In tool mode the first handshake happens inside AgentLoop: merge the learned pin into this
    // object's config before reporting it to the settings layer, so later direct requests use the same set.
    connect(m_agent, &AgentLoop::tlsPinLearned, this,
            [this](const QString &host, const QString &pinSha256,
                   const QSslCertificate &certificate) {
        m_config.tlsPinHost = host;
        m_config.tlsPins = TlsPolicy::appendPin(m_config.tlsPins, pinSha256);
        emit tlsPinLearned(host, pinSha256, certificate);
    });
    connect(m_agent, &AgentLoop::tlsPinMismatch, this, &OpenAiCompatProvider::tlsPinMismatch);
    connect(m_agent, &AgentLoop::tlsTrustRequired, this,
            &OpenAiCompatProvider::tlsTrustRequired);
    // Cross-answer evidence summary: record every successful on-disk file read so the next answer can reuse it
    connect(m_agent, &AgentLoop::evidenceObserved, this,
            &OpenAiCompatProvider::recordEvidence);
    // Once turn aging drops lines from the context, the read coverage must be invalidated too: otherwise
    // the next plain read hits the "already read" stub and the model can only re-read the same page with force=true.
    connect(m_agent, &AgentLoop::readCoverageDropped, this,
            &OpenAiCompatProvider::dropReadCoverage);
    // Budget exhausted: forward to the UI for confirmation. Without a UI receiver (probe / headless
    // callers) treat it as "stop and wrap up" automatically, otherwise AgentLoop waits forever.
    connect(m_agent, &AgentLoop::budgetLimitReached, this,
            [this](const QString &reason, int round, qint64 promptTokens,
                   int extensionsUsed, int maxExtensions) {
        static const QMetaMethod budgetSignal =
            QMetaMethod::fromSignal(&OpenAiCompatProvider::budgetApprovalRequested);
        if (!isSignalConnected(budgetSignal)) {
            QTimer::singleShot(0, this, [this]() { resolveBudget(false); });
            return;
        }
        emit budgetApprovalRequested(reason, round, promptTokens, extensionsUsed,
                                     maxExtensions);
    });
    connect(m_agent, &AgentLoop::budgetExhausted, this,
            &OpenAiCompatProvider::budgetExhausted);
    connect(m_agent, &AgentLoop::responseTruncated, this, [this]() {
        // Answer truncated by the length limit: discard all staged edits that are not yet confirmed, so
        // half-finished reasoning never reaches the workspace. A pending commit_edits approval is voided too.
        m_patches->onResponseTruncated();
    });
    connect(m_agent, &AgentLoop::finished, this, [this]() {
        m_lastRunId = m_agent->runId();
        m_lastRunSuspended = m_agent->stagedCommitSuppressed();
        m_active = false;
        extractEditProposalsIfComplete(false);
        if (m_agent->stagedCommitSuppressed()) {
            // A timeout wrap-up only keeps edits awaiting confirmation; a half-done result must not be written to the workspace
            emit notice(tr("The cumulative active-time limit was reached; this answer was wrapped up and"
                           " staged edits were not committed."));
        } else {
            m_patches->commitStagedEdits();
        }
        qCInfo(lcProvider,
               "event=read_amplification total_bytes=%lld reread_bytes=%lld ratio=%.3f "
               "forced=%lld",
               static_cast<long long>(m_readStats.totalBytes),
               static_cast<long long>(m_readStats.rereadBytes), double(lastRereadRatio()),
               static_cast<long long>(m_readStats.forceReasons.size()));
        emit finished();
    });
    connect(m_agent, &AgentLoop::failed, this, [this](const QString &message) {
        if (!m_active)
            return; // AgentLoop reports nothing after cancel; this fallback avoids duplicates
        m_lastRunId = m_agent->runId();
        m_lastRunSuspended = false;
        m_active = false;
        // Answer failed: staged patches are not applied, leaving the workspace untouched
        m_patches->reset();
        m_commands->stopAll(false); // Failure paths such as a total timeout: do not leave commands running in the background
        emit failed(message);
    });
}

AiCapabilities OpenAiCompatProvider::capabilities() const
{
    AiCapabilities caps;
    // Only tool mode runs tools and stages patches in this process; in non-tool mode the UI writes whole-file rewrites.
    caps.inProcessTools = m_config.enableTools;
    caps.suspendResume = true;
    caps.usageReport = true;
    caps.structuredHistory = true;
    // In non-tool mode the model can still propose whole-file rewrites (applied by the UI), which also
    // needs a per-request checkpoint; tool mode depends on whether edits or commands are allowed.
    caps.writesWorkspace =
        m_config.allowEdits || (m_config.enableTools && m_config.allowCommands);
    // In tool mode this backend checkpoints over the run lifetime; in non-tool mode AiController still checkpoints per request.
    caps.checkpoint = m_config.enableTools ? AiCapabilities::Checkpoint::SelfManaged
                                           : AiCapabilities::Checkpoint::PerRequest;
    return caps;
}

OpenAiCompatProvider::~OpenAiCompatProvider()
{
    // The teardown path must wrap up synchronously: the 3-second fallback timer left by a non-immediate cancel never fires during destruction.
    shutdown();
}

void OpenAiCompatProvider::shutdown()
{
    cancel();
    // cancel() returns early when !m_active; abort a tool loop that may still be running
    if (m_agent && m_agent->isRunning())
        m_agent->cancel();
    // cancel() stops non-immediately: the command process got SIGTERM but may not have exited yet.
    // There is no event loop during teardown, so kill + wait + delete synchronously here to keep QProcess
    // from being destroyed by its parent while still Running.
    m_commands->stopAll(true);
    m_commands->reapDyingProcesses();
}

QString OpenAiCompatProvider::chatCompletionsUrl(const QString &baseUrl)
{
    return HttpStreamTransport::chatCompletionsUrl(baseUrl);
}

void OpenAiCompatProvider::setCommandAllowList(CommandAllowList *list)
{
    m_commands->setAllowList(list);
}

void OpenAiCompatProvider::setDirtyChecker(DirtyChecker checker)
{
    m_dirtyChecker = std::move(checker);
    m_patches->setDirtyChecker(m_dirtyChecker);
}

void OpenAiCompatProvider::setEditorReloader(EditorReloader reloader)
{
    m_editorReloader = std::move(reloader);
    m_patches->setEditorReloader(m_editorReloader);
}

QJsonArray OpenAiCompatProvider::buildMessages(const AiRequest &request) const
{
    return PromptBuilder(promptOptions(request.projectRoot)).buildMessages(request);
}

PromptBuilder::Options OpenAiCompatProvider::promptOptions(const QString &projectRoot) const
{
    const QString root = projectRoot.isEmpty() ? m_projectRoot : projectRoot;
    const bool hasGit = !root.isEmpty()
                        && QFileInfo(QDir(root).filePath(QStringLiteral(".git"))).exists();
    return PromptBuilder::Options{
        m_config.model,
        m_config.systemPrompt,
        m_config.stream,
        m_config.enableTools,
        m_config.allowCommands,
        canEdit(),
        m_index && !m_index->records.isEmpty(),
        m_config.enableTools ? evidenceLedgerText() : QString(),
        m_config.enableTools ? repoMapText() : QString(),
        hasGit,
        PromptBuilder::loadProjectRules(root)};
}

bool OpenAiCompatProvider::resumeRun(const AiRequest &request, const QString &runId,
                                     QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (m_active)
        return fail(tr("The previous request is still running"));
    const QString endpoint = chatCompletionsUrl(m_config.baseUrl);
    if (endpoint.isEmpty())
        return fail(tr("No endpoint URL configured; set one in AI Settings"));
    const QString root = request.projectRoot.isEmpty()
                             ? QString()
                             : QFileInfo(request.projectRoot).canonicalFilePath();
    if (root.isEmpty())
        return fail(tr("No project to resume"));

    RunStore store(root);
    RunRecord record;
    if (!store.load(runId, &record, error))
        return false;
    if (record.status == QLatin1String("finished"))
        return fail(tr("This run already finished normally; no resume is needed"));
    if (record.history.isEmpty())
        return fail(tr("This run has no resumable history"));

    // Resume reuses the task_id from the snapshot first: follow-up questions and resumes share one task total.
    // Snapshots without a task_id fall back to the session task id from the request (may be empty, then created anew).
    AiRequest resumeRequest = request;
    if (!record.taskId.isEmpty())
        resumeRequest.taskId = record.taskId;
    if (m_sessionId.isEmpty())
        m_sessionId = record.sessionId;

    m_fullText.clear();
    m_usingAgent = true;
    m_projectRoot = root;
    m_evidenceRoot = root;
    m_evidence.clear();
    m_readCoverage.clear();
    m_droppedCoverage.clear();
    m_readStats = ReadStats{};
    m_privilegedCalls = 0;
    for (const QJsonValue &value : record.evidence) {
        const QJsonObject item = value.toObject();
        EvidenceEntry entry;
        entry.path = item.value(QStringLiteral("path")).toString();
        entry.tool = item.value(QStringLiteral("tool")).toString();
        entry.totalLines = item.value(QStringLiteral("total_lines")).toInt();
        entry.fileTime =
            QDateTime::fromString(item.value(QStringLiteral("file_time")).toString(), Qt::ISODate);
        entry.verifiedAt = QDateTime::fromString(
            item.value(QStringLiteral("verified_at")).toString(), Qt::ISODate);
        for (const QJsonValue &rangeValue : item.value(QStringLiteral("ranges")).toArray()) {
            const QJsonArray range = rangeValue.toArray();
            if (range.size() >= 2)
                entry.ranges.append({range.at(0).toInt(), range.at(1).toInt()});
        }
        if (!entry.path.isEmpty())
            m_evidence.insert(entry.path, entry);
    }
    // Rebuild read coverage from the snapshot evidence, so a resume after a kill also returns stubs for already-read ranges.
    rebuildCoverageFromEvidence();

    m_patches->setProjectRoot(root);
    m_commands->setProjectRoot(root);
    m_patches->reset();
    if (!m_patches->restoreStaged(record.pendingPatches, error))
        return false;
    // The disk may have been changed by an external command or editor while suspended: staged content
    // whose baseline no longer matches must be discarded, otherwise the resume would commit old content
    // as a patch and overwrite the newer changes made meanwhile.
    const QStringList staleStaged = m_patches->discardChangedStagedFiles();
    if (!staleStaged.isEmpty()) {
        emit notice(tr("The staging base changed while suspended for these files, so their staged edits"
                       " were discarded: %1")
                        .arg(staleStaged.join(QStringLiteral(", "))));
    }
    m_pendingApprovals = record.approvals;

    m_active = true;
    m_lastRunId.clear();
    m_lastRunSuspended = false;
    m_runStore = std::make_unique<RunStore>(root);
    m_agent->setRunStore(m_runStore.get());
    QString pruneError;
    const int pruned = m_runStore->prune(100, 30, &pruneError);
    if (pruned > 0)
        qCInfo(lcProvider, "event=run_prune removed=%d", pruned);
    m_agent->setSessionId(m_sessionId.isEmpty() ? record.sessionId : m_sessionId);
    m_toolStateSession = m_sessionId;
    if (m_checkpointEnabled && !m_projectRoot.isEmpty() && capabilities().writesWorkspace) {
        m_pendingResumeRecord = record;
        beginRunCheckpoint(resumeRequest, true);
        return true;
    }
    QString taskError;
    if (!prepareTaskBudget(resumeRequest, &taskError, &record)) {
        m_active = false;
        return fail(taskError);
    }
    setTaskUsageBase(record);
    configureAgent(resumeRequest);
    if (!m_agent->resumeFrom(record)) {
        m_active = false;
        return fail(tr("Failed to resume the run"));
    }
    // An old snapshot may have no task_id: keep using the id of this task's totals so the snapshot and the task record agree.
    if (!m_taskId.isEmpty())
        m_agent->setTaskId(m_taskId);
    m_lastRunId = m_agent->runId();
    return true;
}

void OpenAiCompatProvider::beginRunCheckpoint(const AiRequest &request, bool resume)
{
    m_checkpointPending = true;
    m_checkpointResume = resume;
    m_pendingRequest = request;
    emit status(tr("Preparing the workspace checkpoint…"));

    if (!m_checkpointWatcher) {
        m_checkpointWatcher = new QFutureWatcher<RunCheckpointResult>(this);
        connect(m_checkpointWatcher, &QFutureWatcher<RunCheckpointResult>::finished, this,
                &OpenAiCompatProvider::onRunCheckpointFinished);
    }

    QString label = request.prompt.simplified();
    if (label.size() > 40)
        label = label.left(40) + QStringLiteral("…");
    if (label.isEmpty())
        label = resume ? tr("Resume run") : tr("AI request");
    const QString caption = tr("Before AI request: %1").arg(label);
    const QString root = m_projectRoot;
    m_checkpointWatcher->setFuture(QtConcurrent::run([root, caption]() {
        RunCheckpointResult result;
        WorkspaceCheckpoint checkpoint(root);
        result.id = checkpoint.create(caption, &result.error);
        return result;
    }));
}

void OpenAiCompatProvider::onRunCheckpointFinished()
{
    if (!m_checkpointPending)
        return; // Canceled during checkpoint creation: discard the result
    m_checkpointPending = false;
    emit status(QString());

    if (!m_active)
        return;

    const RunCheckpointResult result = m_checkpointWatcher->result();
    if (!result.id.isEmpty()) {
        emit checkpointCreated(result.id);
    } else {
        // A failed checkpoint does not block the run: same as the UI path, this turn just cannot be rolled back in one step.
        emit notice(tr("Failed to create the workspace checkpoint: %1").arg(result.error.simplified()));
    }

    if (m_checkpointResume) {
        m_checkpointResume = false;
        QString taskError;
        if (!prepareTaskBudget(m_pendingRequest, &taskError, &m_pendingResumeRecord)) {
            m_active = false;
            emit failed(taskError);
            return;
        }
        setTaskUsageBase(m_pendingResumeRecord);
        configureAgent(m_pendingRequest);
        if (!m_agent->resumeFrom(m_pendingResumeRecord)) {
            m_active = false;
            emit failed(tr("Failed to resume the run"));
            return;
        }
        if (!m_taskId.isEmpty())
            m_agent->setTaskId(m_taskId);
        m_lastRunId = m_agent->runId();
        return;
    }
    startAgentRequest(m_pendingRequest);
}

QByteArray OpenAiCompatProvider::buildRequestBody(const AiRequest &request) const
{
    return PromptBuilder(promptOptions(request.projectRoot)).buildRequestBody(request);
}

QString OpenAiCompatProvider::repoMapText() const
{
    if (!m_index || m_index->records.isEmpty())
        return QString();
    const CodeIndexSnapshot *key = m_index.data();
    if (m_repoMapKey == key)
        return m_repoMapCache;
    m_repoMapCache = buildRepoMap(*m_index, 4000);
    m_repoMapKey = key;
    return m_repoMapCache;
}

void OpenAiCompatProvider::send(const AiRequest &request)
{
    if (m_active) {
        emit failed(tr("The previous request is still running"));
        return;
    }

    const QString endpoint = chatCompletionsUrl(m_config.baseUrl);
    if (endpoint.isEmpty()) {
        emit failed(tr("No endpoint URL configured; set one in AI Settings"));
        return;
    }
    // Belt and braces: the settings dialog already rejects plain HTTP, this stops old configs or
    // hand-edited config files from bypassing that check
    const QString endpointError = TlsPolicy::endpointError(QUrl(endpoint));
    if (!endpointError.isEmpty()) {
        emit failed(endpointError);
        return;
    }

    m_fullText.clear();
    m_usingAgent = m_config.enableTools;
    m_active = true;
    m_lastRunId.clear();
    m_lastRunSuspended = false;
    m_readStats = ReadStats{};
    m_privilegedCalls = 0;
    // Always use a canonical project root: resolveInsideProject resolves symlinks of existing files, so
    // if root is itself a symlink the staged keys would land on the real path while dirtyChecker and
    // relative paths still join against the link path, making commit_edits miss staged content or flag
    // clean files as dirty.
    m_projectRoot = request.projectRoot.isEmpty()
                        ? QString()
                        : QFileInfo(request.projectRoot).canonicalFilePath();
    // Evidence and read coverage are reused within a session only: with a new session (no history) or
    // after a project switch the old state no longer applies; when the session id changes the state last
    // persisted is restored from ai_sessions.json. The canonical project root plus the relative paths in
    // tool results yields stable absolute paths.
    const QString evidenceRoot = m_projectRoot;
    if (request.history.isEmpty()) {
        m_evidence.clear();
        m_readCoverage.clear();
        m_droppedCoverage.clear();
        m_evidenceRoot = evidenceRoot;
        m_toolStateSession = m_sessionId;
    } else if (m_sessionId != m_toolStateSession) {
        loadToolState(m_sessionToolState, evidenceRoot);
        m_toolStateSession = m_sessionId;
    } else if (evidenceRoot != m_evidenceRoot) {
        m_evidence.clear();
        m_readCoverage.clear();
        m_droppedCoverage.clear();
        m_evidenceRoot = evidenceRoot;
    }

    m_patches->setProjectRoot(m_projectRoot);
    m_commands->setProjectRoot(m_projectRoot);
    // Each answer starts clean: staged/committed records left from the previous turn must not leak in,
    // otherwise old changes would be committed as this turn's patch or unrelated files reported as index_stale.
    m_patches->reset();

    // With tool calling enabled, take the multi-round AgentLoop; otherwise keep the single request
    if (m_config.enableTools) {
        m_runStore = std::make_unique<RunStore>(m_projectRoot);
        m_agent->setRunStore(m_runStore.get());
        QString pruneError;
        const int pruned = m_runStore->prune(100, 30, &pruneError);
        if (pruned > 0)
            qCInfo(lcProvider, "event=run_prune removed=%d", pruned);
        // This backend creates the checkpoint at the run start (SelfManaged): AgentLoop starts only after
        // the checkpoint exists, so there is a rollback point before the model touches any file. The
        // external-command backend still checkpoints per request in AiController.
        if (m_checkpointEnabled && !m_projectRoot.isEmpty() && capabilities().writesWorkspace) {
            beginRunCheckpoint(request, false);
            return;
        }
        startAgentRequest(request);
        return;
    }

    // The request body is built once in send() and reused on retries (the content cannot change)
    const QByteArray body = buildRequestBody(request);
    if (body.size() > kMaxRequestBytes) {
        m_active = false;
        emit failed(tr("Request too large (%1 MB, limit %2 MB); please attach fewer files or less"
                       " selected text")
                        .arg(body.size() / 1024.0 / 1024.0, 0, 'f', 1)
                        .arg(kMaxRequestBytes / (1024 * 1024)));
        return;
    }

    HttpStreamTransport::Config config;
    config.baseUrl = m_config.baseUrl;
    config.apiKey = m_config.apiKey;
    config.stream = m_config.stream;
    config.timeoutSec = m_config.timeoutSec;
    config.maxRetries = m_config.maxRetries;
    config.tlsPinHost = m_config.tlsPinHost;
    config.tlsPins = m_config.tlsPins;
    m_transport->setConfig(config);
    m_transport->start(body, endpoint);
}

bool OpenAiCompatProvider::canEdit() const
{
    // Explicit capability probe: the switch being on is necessary but not sufficient, the project root must
    // resolve to an absolute path. Without this, apply_patch / create_file / delete_file would all answer
    // "no project open" at runtime, i.e. register tools that always fail and make the model retry forever.
    if (!m_config.allowEdits || m_projectRoot.trimmed().isEmpty())
        return false;
    return !QFileInfo(m_projectRoot).canonicalFilePath().isEmpty();
}

bool OpenAiCompatProvider::prepareTaskBudget(const AiRequest &request, QString *error,
                                             const RunRecord *resumeRecord)
{
    m_taskId.clear();
    m_taskRecord = TaskRecord{};
    m_taskLimits = TaskLimits{};
    setTaskUsageBase(RunRecord{});

    // The task-level budget only serves continuous cross-run tasks in tool mode; non-tool mode has no run snapshot.
    if (!m_config.enableTools || m_projectRoot.isEmpty())
        return true;

    QString taskId = request.taskId.trimmed();
    if (taskId.isEmpty())
        taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    TaskStore store(m_projectRoot);
    TaskRecord record;
    if (!store.loadOrStart(taskId, m_sessionId, &record, error))
        return false;
    if (record.sessionId.isEmpty() && !m_sessionId.isEmpty())
        record.sessionId = m_sessionId;
    if (record.title.isEmpty()) {
        QString title = request.prompt.simplified();
        if (title.size() > 80)
            title = title.left(80) + QStringLiteral("…");
        record.title = title;
    }
    ++record.runs;
    record.updatedAt = QDateTime::currentDateTimeUtc();
    QString saveError;
    if (!store.save(record, &saveError)) {
        if (error)
            *error = saveError;
        return false;
    }

    m_taskId = taskId;
    m_taskRecord = record;
    m_taskLimits = TaskLimits::forRecord(
        record, TaskLimits::forModel(m_config.maxPromptTokens, m_config.maxToolRounds));
    m_agent->setTaskId(m_taskId);

    // On resume this run's m_usagePromptTokens / m_round continue from the parent snapshot, while the task
    // record already includes the parent run's totals; subtract the parent part here so the gate does not
    // count the same usage twice. Active time is not inherited by a resume (this run starts at zero), so it is not subtracted.
    const qint64 basePromptTokens = resumeRecord ? resumeRecord->promptTokens : 0;
    const qint64 baseCompletionTokens = resumeRecord ? resumeRecord->completionTokens : 0;
    const int baseRounds = resumeRecord ? resumeRecord->round : 0;
    AgentLoop::TaskBudget budget;
    budget.usedPromptTokens = qMax<qint64>(0, record.promptTokens - basePromptTokens);
    budget.usedCompletionTokens =
        qMax<qint64>(0, record.completionTokens - baseCompletionTokens);
    budget.usedActiveMs = record.activeMs;
    budget.usedRounds = qMax(0, record.rounds - baseRounds);
    budget.maxPromptTokens = m_taskLimits.promptTokens;
    budget.maxRounds = m_taskLimits.rounds;
    budget.maxActiveMs = m_taskLimits.activeMs;
    m_agent->setTaskBudget(budget);

    qCInfo(lcProvider,
           "event=task_budget task_id=%s runs=%d input=%lld/%lld rounds=%d/%d active_ms=%lld/%lld",
           qUtf8Printable(m_taskId), record.runs,
           static_cast<long long>(record.promptTokens),
           static_cast<long long>(m_taskLimits.promptTokens), record.rounds,
           m_taskLimits.rounds, static_cast<long long>(record.activeMs),
           static_cast<long long>(m_taskLimits.activeMs));
    return true;
}

void OpenAiCompatProvider::setTaskUsageBase(const RunRecord &record)
{
    m_taskUsageBasePromptTokens = record.promptTokens;
    m_taskUsageBaseCompletionTokens = record.completionTokens;
    m_taskUsageBaseToolCalls = int(record.toolCalls);
    m_taskUsageBaseRounds = record.round;
    m_taskUsageBaseActiveMs = 0; // active_ms is not inherited by a resume; this run starts counting from zero
}

void OpenAiCompatProvider::recordTaskUsage(int promptTokens, int completionTokens, int toolCalls,
                                           int rounds, qint64 activeMs)
{
    if (m_taskId.isEmpty() || m_projectRoot.isEmpty())
        return;

    TaskStore store(m_projectRoot);
    TaskRecord record;
    if (!store.load(m_taskId, &record)) {
        // The task file was just deleted externally or is corrupt: fall back to the in-memory snapshot so at least this delta survives.
        record = m_taskRecord;
        if (record.taskId.isEmpty())
            return;
    }
    TaskStore::rollWindow(&record);

    record.promptTokens += qMax<qint64>(0, qint64(promptTokens) - m_taskUsageBasePromptTokens);
    record.completionTokens +=
        qMax<qint64>(0, qint64(completionTokens) - m_taskUsageBaseCompletionTokens);
    record.toolCalls += qMax(0, toolCalls - m_taskUsageBaseToolCalls);
    record.rounds += qMax(0, rounds - m_taskUsageBaseRounds);
    record.activeMs += qMax<qint64>(0, activeMs - m_taskUsageBaseActiveMs);
    record.updatedAt = QDateTime::currentDateTimeUtc();

    QString error;
    if (!store.save(record, &error)) {
        qCWarning(lcProvider, "event=task_budget_save_failed task_id=%s error=%s",
                  qUtf8Printable(m_taskId), qUtf8Printable(error));
        return;
    }
    m_taskRecord = record;
    // If the same usage is reported twice (retry/fallback paths), the delta should come out as zero.
    m_taskUsageBasePromptTokens = promptTokens;
    m_taskUsageBaseCompletionTokens = completionTokens;
    m_taskUsageBaseToolCalls = toolCalls;
    m_taskUsageBaseRounds = rounds;
    m_taskUsageBaseActiveMs = activeMs;
}

RunRecord OpenAiCompatProvider::lastRunRecord() const
{
    RunRecord record;
    if (m_runStore && !m_lastRunId.isEmpty())
        m_runStore->load(m_lastRunId, &record);
    return record;
}

int OpenAiCompatProvider::lastCachedTokens() const
{
    return m_agent ? m_agent->usageCachedTokens() : 0;
}

void OpenAiCompatProvider::startAgentRequest(const AiRequest &request)
{
    QString taskError;
    if (!prepareTaskBudget(request, &taskError)) {
        m_active = false;
        emit failed(taskError);
        return;
    }

    const QJsonArray messages = buildMessages(request);
    if (QJsonDocument(QJsonObject{{QStringLiteral("messages"), messages}}).toJson(
            QJsonDocument::Compact).size() > kMaxRequestBytes) {
        m_active = false;
        emit failed(tr("Request content is too large (limit %1 MB); reduce attached files or the"
                       " selection")
                        .arg(kMaxRequestBytes / (1024 * 1024)));
        return;
    }

    // Stable prefix measurement: measure cache gains before promising them -- log the prefix byte count
    // and hash; cached_tokens in the server usage is recorded by AgentLoop as event=usage.
    QString systemContent;
    for (const QJsonValue &value : messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("role")).toString() == QLatin1String("system")) {
            systemContent = message.value(QStringLiteral("content")).toString();
            break;
        }
    }
    if (!systemContent.isEmpty()) {
        const QByteArray stableBytes =
            PromptBuilder(promptOptions(request.projectRoot)).stablePrefix().toUtf8();
        const int totalBytes = systemContent.toUtf8().size();
        qCInfo(lcProvider,
               "event=prompt_prefix stable_bytes=%d volatile_bytes=%d stable_hash=%u",
               int(stableBytes.size()), qMax(0, totalBytes - int(stableBytes.size())),
               uint(qHash(stableBytes)));
    }

    m_agent->setMessages(messages);
    m_agent->setSessionId(m_sessionId);
    configureAgent(request);
    m_agent->start();
    // start() resets the previous run state (task_id included); reattach this task's identity here so
    // the snapshot and the task totals use the same id.
    m_agent->setTaskId(m_taskId);
}

// Tool registration plus endpoint/budget configuration: shared by new answers and resumes from a suspended snapshot.
void OpenAiCompatProvider::configureAgent(const AiRequest &request)
{
    m_agent->clearTools();
    m_agent->registerTaskStateTool();
    registerFileTools(request);
    if (canEdit())
        m_patches->registerTools();
    registerContextTools(request);
    registerSystemInfoTool();
    registerIndexTools();
    registerDiagnosticsTool();
    registerGitTools();
    if (m_config.allowCommands)
        m_commands->registerTools();
    m_agent->setEndpoint(QUrl(chatCompletionsUrl(m_config.baseUrl)), m_config.apiKey,
                         m_config.model, m_config.tlsPinHost, m_config.tlsPins);
    m_agent->setContextTokens(m_config.contextTokens);
    m_agent->setTokenizerSpec(tokenizerSpecFromName(m_config.tokenizer));
    // Whole-file rewrites are limited to small files: AgentLoop can then check the target file's line
    // count within the round, and a full rewrite of a large file is dropped right away, telling the model
    // to use apply_patch instead of rejecting it only when writing to disk.
    if (canEdit()) {
        const QString root = QFileInfo(request.projectRoot).canonicalFilePath();
        m_agent->setFileLineResolver([root](const QString &path) -> int {
            if (root.isEmpty())
                return -1;
            const QString canonical = QFileInfo(QDir(root).absoluteFilePath(path))
                                          .canonicalFilePath();
            if (canonical.isEmpty() || !canonical.startsWith(root + QLatin1Char('/')))
                return -1;
            QFile file(canonical);
            if (!file.open(QIODevice::ReadOnly))
                return -1;
            // Only need to know whether it exceeds 200 lines, so stop after reading line 201
            int lines = 0;
            while (lines <= 200 && !file.atEnd()) {
                file.readLine();
                ++lines;
            }
            return lines;
        });
    } else {
        m_agent->setFileLineResolver(nullptr);
    }
    m_agent->setMaxRounds(m_config.maxToolRounds);
    // A session resume budget takes precedence over the model default; 0 means follow the model config.
    m_agent->setMaxPromptTokens(request.promptTokenBudget > 0 ? request.promptTokenBudget
                                                              : m_config.maxPromptTokens);
    // Tool rounds use SSE: this is a first-byte/prefill limit, and once streaming starts the 90-second
    // idle timeout of AgentLoop takes over. Prefilling a 300 KB context exceeds the default 120 s, so
    // relax the limit to at least 4 minutes.
    m_agent->setRequestTimeout(qMax(m_config.timeoutSec, 240));
}

// Register read-only file tools. Every path must stay inside the project root; escaping paths return an error to the model.
void OpenAiCompatProvider::registerFileTools(const AiRequest &request)
{
    // AgentLoop is the ToolRegistry sink; the file tools themselves do not depend on AgentLoop,
    // so a fake registry can drive them standalone.
    struct AgentLoopToolRegistry : ToolRegistry
    {
        AgentLoop *agent = nullptr;
        using ToolRegistry::addTool;
        void addTool(const ToolSpec &spec, SyncToolFn fn) override
        {
            agent->registerTool(spec.name, spec.description, spec.parameters, fn, spec.readOnly);
        }
    } registry;
    registry.agent = m_agent;

    ProjectTools::Context context;
    context.root = QFileInfo(request.projectRoot).canonicalFilePath();
    context.activeFile = request.activeFile;
    context.activeFileText = request.activeFileText;
    context.dirtyChecker = m_dirtyChecker;
    context.stagedEdits = m_patches->stagedEdits();
    context.stagedDeletes = m_patches->stagedDeletes();
    context.committedFiles = m_patches->committedFiles();
    context.index = m_index;
    context.readCoverage = &m_readCoverage;
    context.readStats = &m_readStats;
    context.droppedCoverage = &m_droppedCoverage;
    context.currentRound = [this] { return m_agent ? m_agent->currentRound() : -1; };
    ProjectTools(context).registerTools(registry);
}

// Register the "current editing state" tools: the request carries only a light pointer (which file, how
// many lines selected, a one-line digest), and the model pulls the body on demand through these two
// zero-argument tools, keeping whole files out of every request.
void OpenAiCompatProvider::registerContextTools(const AiRequest &request)
{
    const AiRequest snapshot = request;
    const QJsonObject emptyParams{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"), QJsonObject{}},
                                  {QStringLiteral("required"), QJsonArray{}}};

    m_agent->registerTool(
        QStringLiteral("read_current_file"),
        QStringLiteral("Read the file the user currently has open in the editor. Use it when the "
                       "answer depends on the code the user is looking at. Returns live editor "
                       "content including unsaved changes."),
        emptyParams, [snapshot](const QJsonObject &) {
            if (snapshot.activeFile.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("no file is open in the editor")}};

            QString text = snapshot.activeFileText ? snapshot.activeFileText() : QString();
            bool fromDisk = false;
            if (text.isEmpty()) {
                QFile file(QDir(snapshot.projectRoot).absoluteFilePath(snapshot.activeFile));
                if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                    return QJsonObject{{QStringLiteral("error"),
                                        QStringLiteral("cannot read the active file")}};
                text = QString::fromUtf8(file.readAll());
                fromDisk = true;
            }

            constexpr int kMaxChars = 48 * 1024; // AgentLoop also caps each whole result at 64 KiB
            const QString content = text.size() > kMaxChars ? text.left(kMaxChars) : text;
            return QJsonObject{{QStringLiteral("file"), snapshot.activeFile},
                               {QStringLiteral("lines"), text.count(QLatin1Char('\n')) + 1},
                               {QStringLiteral("chars"), text.size()},
                               {QStringLiteral("truncated"), content.size() < text.size()},
                               {QStringLiteral("source"),
                                fromDisk ? QStringLiteral("disk") : QStringLiteral("editor")},
                               {QStringLiteral("content"), content}};
        },
        false); // Reads live editor content: changes with editing and must be called on the UI thread only

    m_agent->registerTool(
        QStringLiteral("read_selection"),
        QStringLiteral("Read the text the user has selected in the editor. Use it when the user "
                       "asks about the selection or refers to \"this code\"."),
        emptyParams, [snapshot](const QJsonObject &) {
            if (snapshot.selectionStartLine <= 0 || snapshot.selectionText.isEmpty())
                return QJsonObject{{QStringLiteral("error"),
                                    QStringLiteral("nothing is selected in the editor")}};
            return QJsonObject{{QStringLiteral("file"), snapshot.activeFile},
                               {QStringLiteral("start_line"), snapshot.selectionStartLine},
                               {QStringLiteral("end_line"), snapshot.selectionEndLine},
                               {QStringLiteral("truncated"), snapshot.selectionTruncated},
                               {QStringLiteral("text"), snapshot.selectionText}};
        },
        false); // Reads the live selection: changes with editing and must be called on the UI thread only
}

// Register the local environment query tool: the model calls it when it needs details, instead of stuffing
// everything into the system prompt. Collection only runs fixed read-only commands and accepts no model-supplied arguments.
void OpenAiCompatProvider::registerSystemInfoTool()
{
    const QString root = m_projectRoot;
    m_agent->registerTool(
        QStringLiteral("system_info"),
        QStringLiteral("Read the local machine's hardware and toolchain information: OS, CPU, "
                       "RAM, disk space, GPU models with VRAM and driver version, and CUDA "
                       "version. Use it whenever the answer depends on the user's hardware "
                       "(e.g. whether a model can be trained or served locally)."),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                    {QStringLiteral("properties"), QJsonObject{}},
                    {QStringLiteral("required"), QJsonArray{}}},
        [root](const QJsonObject &) { return systemInfoJson(collectSystemInfo(root)); },
        true); // Read-only
}

// Register read-only tools backed by the code index. Queries run entirely on the in-memory index;
// a single file is read only when a function body is needed, keeping the whole project out of the context.
void OpenAiCompatProvider::registerIndexTools()
{
    const CodeIndexSnapshotPtr index = m_index;
    if (!index || index->root.isEmpty())
        return;

    // AgentLoop is the ToolRegistry sink: the adapter only forwards, and the index tools themselves
    // do not depend on AgentLoop / QtNetwork, so a fake registry can drive them standalone.
    struct AgentLoopToolRegistry : ToolRegistry
    {
        AgentLoop *agent = nullptr;
        void addTool(const ToolSpec &spec, SyncToolFn fn) override
        {
            agent->registerTool(spec.name, spec.description, spec.parameters, fn, spec.readOnly);
        }
    } registry;
    registry.agent = m_agent;

    IndexTools::Context context;
    context.index = index;
    context.indexStale = [this]() { return m_patches->indexStale(); };
    context.stagedOverlay = m_patches->stagedEdits();
    IndexTools(context).registerTools(registry);
}

// Register the single-file syntax check tool: it invokes the local compiler with -fsyntax-only directly,
// bypassing the run_build allowlist and confirmation flow. Staged patches are first written to a temp file
// in the same directory and then compiled, so compile errors surface right after apply_patch without
// waiting for the write to disk.
void OpenAiCompatProvider::registerDiagnosticsTool()
{
    QString root = QFileInfo(m_projectRoot).canonicalFilePath();
    if (root.isEmpty())
        root = QFileInfo(m_projectRoot).absoluteFilePath();
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return;

    struct AgentLoopToolRegistry : ToolRegistry
    {
        AgentLoop *agent = nullptr;
        void addTool(const ToolSpec &spec, SyncToolFn fn) override
        {
            agent->registerTool(spec.name, spec.description, spec.parameters, fn, spec.readOnly);
        }
    } registry;
    registry.agent = m_agent;

    Diagnostics::Context context;
    context.root = root;
    context.stagedOverlay = m_patches->stagedEdits();
    Diagnostics(context).registerTools(registry);

    // C4-1: the same -fsyntax-only check is hooked into the PatchApplier staging success path, so
    // apply_patch can return errors to the model within the same round without waiting for a full build.
    m_patches->setVerifyPatches(m_config.patchVerify);
    m_patches->setSyntaxChecker([context](const QString &relative) {
        return Diagnostics(context).check(relative);
    });
}

void OpenAiCompatProvider::registerGitTools()
{
    QString root = QFileInfo(m_projectRoot).canonicalFilePath();
    if (root.isEmpty())
        root = QFileInfo(m_projectRoot).absoluteFilePath();
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return;
    // Not registered for non-git repositories: a tool that always errors only makes the model retry forever
    if (!QFileInfo(QDir(root).filePath(QStringLiteral(".git"))).exists())
        return;

    struct AgentLoopToolRegistry : ToolRegistry
    {
        AgentLoop *agent = nullptr;
        void addTool(const ToolSpec &spec, SyncToolFn fn) override
        {
            agent->registerTool(spec.name, spec.description, spec.parameters, fn, spec.readOnly);
        }
    } registry;
    registry.agent = m_agent;

    GitTools::Context context;
    context.root = root;
    // This round's staged patches overlay the disk content: reading a diff shows the state about to be written
    context.stagedOverlay = m_patches->stagedEdits();
    context.stagedDeletes = m_patches->stagedDeletes();
    GitTools(context).registerTools(registry);
}

void OpenAiCompatProvider::invalidateToolCache()
{
    if (m_agent)
        m_agent->invalidateToolCache();
}

void OpenAiCompatProvider::cancel()
{
    if (!m_active)
        return;
    m_active = false;
    // The checkpoint is still being created: clear pending so the worker does not start a run when it finishes
    m_checkpointPending = false;
    // Discard every staged edit on cancel: better to change nothing this time than leave a half-applied set
    m_patches->reset();
    if (m_agent && m_agent->isRunning())
        m_agent->cancel(); // Tool-call mode: abort the current round and do not start another
    m_commands->stopAll(false); // End running commands together with their child processes
    m_transport->cancel();
}

void OpenAiCompatProvider::resolveTlsTrust(bool accepted)
{
    if (m_usingAgent && m_agent) {
        m_agent->resolveTlsTrust(accepted);
        return;
    }
    m_transport->resolveTlsTrust(accepted);
}

void OpenAiCompatProvider::resolveTlsPinUpdate(bool accepted)
{
    if (m_usingAgent && m_agent) {
        m_agent->resolveTlsPinUpdate(accepted);
        return;
    }
    m_transport->resolveTlsPinUpdate(accepted);
}

void OpenAiCompatProvider::setSessionContext(const QString &sessionId, const QString &toolState)
{
    m_sessionId = sessionId;
    m_sessionToolState = toolState;
}

QJsonArray OpenAiCompatProvider::evidenceJson() const
{
    QJsonArray evidence;
    for (auto it = m_evidence.cbegin(); it != m_evidence.cend(); ++it) {
        const EvidenceEntry &entry = it.value();
        QJsonArray ranges;
        for (const QPair<int, int> &range : entry.ranges)
            ranges.append(QJsonArray{range.first, range.second});
        QJsonObject item;
        item.insert(QStringLiteral("path"), entry.path);
        item.insert(QStringLiteral("tool"), entry.tool);
        item.insert(QStringLiteral("total_lines"), entry.totalLines);
        item.insert(QStringLiteral("file_time"), entry.fileTime.toUTC().toString(Qt::ISODate));
        item.insert(QStringLiteral("verified_at"),
                    entry.verifiedAt.toUTC().toString(Qt::ISODate));
        item.insert(QStringLiteral("ranges"), ranges);
        evidence.append(item);
    }
    return evidence;
}

QJsonArray OpenAiCompatProvider::readCoverageJson() const
{
    QJsonArray coverage;
    for (auto it = m_readCoverage.cbegin(); it != m_readCoverage.cend(); ++it) {
        const ReadCoverage &entry = it.value();
        QJsonArray ranges;
        for (const QPair<int, int> &range : entry.ranges)
            ranges.append(QJsonArray{range.first, range.second});
        coverage.append(QJsonObject{
            {QStringLiteral("path"), it.key()},
            {QStringLiteral("size"), static_cast<double>(entry.size)},
            {QStringLiteral("last_modified"), static_cast<double>(entry.lastModified)},
            {QStringLiteral("total_lines"), entry.totalLines},
            {QStringLiteral("ranges"), ranges}});
    }
    return coverage;
}

void OpenAiCompatProvider::dropReadCoverage(const QString &path, const QJsonArray &ranges)
{
    if (path.isEmpty())
        return;
    const QString relative = QDir::fromNativeSeparators(QDir::cleanPath(path));
    auto entry = m_readCoverage.find(relative);
    if (entry == m_readCoverage.end())
        return;

    QVector<QPair<int, int>> dropped;
    for (const QJsonValue &value : ranges) {
        const QJsonArray range = value.toArray();
        if (range.size() < 2)
            continue;
        const int first = range.at(0).toInt();
        const int last = range.at(1).toInt();
        if (first > 0 && last >= first)
            dropped.append(qMakePair(first, last));
    }
    if (dropped.isEmpty()) {
        // The whole coverage was aged out: record the original ranges so later re-reads are recognized as refetch.
        recordDroppedCoverage(relative, entry.value(), entry.value().ranges);
        m_readCoverage.erase(entry);
        return;
    }
    std::sort(dropped.begin(), dropped.end());

    // Subtract the aged-out line ranges from the covered ranges; the rest can still be answered with a stub.
    QVector<QPair<int, int>> remaining;
    QVector<QPair<int, int>> removed;
    for (const QPair<int, int> &kept : entry.value().ranges) {
        int start = kept.first;
        for (const QPair<int, int> &drop : dropped) {
            if (drop.second < start || drop.first > kept.second)
                continue;
            if (drop.first > start)
                remaining.append(qMakePair(start, drop.first - 1));
            removed.append(qMakePair(qMax(kept.first, drop.first),
                                     qMin(kept.second, drop.second)));
            start = qMax(start, drop.second + 1);
            if (start > kept.second)
                break;
        }
        if (start <= kept.second)
            remaining.append(qMakePair(start, kept.second));
    }
    recordDroppedCoverage(relative, entry.value(), removed);

    if (remaining.isEmpty())
        m_readCoverage.erase(entry);
    else
        entry.value().ranges = remaining;
}

void OpenAiCompatProvider::recordDroppedCoverage(const QString &relative,
                                                 const ReadCoverage &coverage,
                                                 QVector<QPair<int, int>> ranges)
{
    if (ranges.isEmpty())
        return;
    DroppedCoverage &record = m_droppedCoverage[relative];
    record.size = coverage.size;
    record.lastModified = coverage.lastModified;
    record.totalLines = coverage.totalLines;
    record.ranges += ranges;
    std::sort(record.ranges.begin(), record.ranges.end());
    QVector<QPair<int, int>> merged;
    for (const QPair<int, int> &range : record.ranges) {
        if (!merged.isEmpty() && range.first <= merged.last().second + 1)
            merged.last().second = qMax(merged.last().second, range.second);
        else
            merged.append(range);
    }
    record.ranges = merged;
}

QString OpenAiCompatProvider::currentRunId() const
{
    return m_agent ? m_agent->runId() : QString();
}

QString OpenAiCompatProvider::toolStateJson() const
{
    if (!m_config.enableTools || m_evidenceRoot.isEmpty())
        return QString();
    if (m_evidence.isEmpty() && m_readCoverage.isEmpty())
        return QString();
    const QJsonObject state{
        {QStringLiteral("version"), 1},
        {QStringLiteral("root"), m_evidenceRoot},
        {QStringLiteral("evidence"), evidenceJson()},
        {QStringLiteral("read_coverage"), readCoverageJson()}};
    return QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
}

qreal OpenAiCompatProvider::lastRereadRatio() const
{
    if (m_readStats.totalBytes <= 0)
        return 0.0;
    return qreal(m_readStats.rereadBytes) / qreal(m_readStats.totalBytes);
}

void OpenAiCompatProvider::loadToolState(const QString &json, const QString &root)
{
    m_evidence.clear();
    m_readCoverage.clear();
    m_droppedCoverage.clear();
    m_evidenceRoot = root;
    if (json.isEmpty() || root.isEmpty())
        return;

    const QJsonObject state = QJsonDocument::fromJson(json.toUtf8()).object();
    // After a project switch the relative paths in the old state no longer point at the same files; drop them all
    if (state.value(QStringLiteral("root")).toString() != root)
        return;

    for (const QJsonValue &value : state.value(QStringLiteral("evidence")).toArray()) {
        const QJsonObject item = value.toObject();
        EvidenceEntry entry;
        entry.path = item.value(QStringLiteral("path")).toString();
        entry.tool = item.value(QStringLiteral("tool")).toString();
        entry.totalLines = item.value(QStringLiteral("total_lines")).toInt();
        entry.fileTime =
            QDateTime::fromString(item.value(QStringLiteral("file_time")).toString(), Qt::ISODate);
        entry.verifiedAt = QDateTime::fromString(
            item.value(QStringLiteral("verified_at")).toString(), Qt::ISODate);
        for (const QJsonValue &rangeValue : item.value(QStringLiteral("ranges")).toArray()) {
            const QJsonArray range = rangeValue.toArray();
            if (range.size() >= 2)
                entry.ranges.append({range.at(0).toInt(), range.at(1).toInt()});
        }
        if (!entry.path.isEmpty())
            m_evidence.insert(entry.path, entry);
    }

    for (const QJsonValue &value : state.value(QStringLiteral("read_coverage")).toArray()) {
        const QJsonObject item = value.toObject();
        const QString path = item.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        ReadCoverage entry;
        entry.size = static_cast<qint64>(item.value(QStringLiteral("size")).toDouble(-1));
        entry.lastModified = static_cast<qint64>(
            item.value(QStringLiteral("last_modified")).toDouble());
        entry.totalLines = item.value(QStringLiteral("total_lines")).toInt();
        for (const QJsonValue &rangeValue : item.value(QStringLiteral("ranges")).toArray()) {
            const QJsonArray range = rangeValue.toArray();
            if (range.size() >= 2)
                entry.ranges.append({range.at(0).toInt(), range.at(1).toInt()});
        }
        m_readCoverage.insert(path, entry);
    }
}

void OpenAiCompatProvider::rebuildCoverageFromEvidence()
{
    m_readCoverage.clear();
    m_droppedCoverage.clear();
    for (auto it = m_evidence.cbegin(); it != m_evidence.cend(); ++it) {
        if (it->ranges.isEmpty())
            continue;
        const QFileInfo info(QDir(m_evidenceRoot).absoluteFilePath(it.key()));
        if (!info.isFile())
            continue;
        // The file changed while suspended, so the old line ranges are no longer reusable; let read_file cover it again
        if (it->fileTime.isValid() && info.lastModified() != it->fileTime)
            continue;
        ReadCoverage coverage;
        coverage.size = info.size();
        coverage.lastModified = info.lastModified().toMSecsSinceEpoch();
        coverage.totalLines = it->totalLines;
        coverage.ranges = it->ranges;
        m_readCoverage.insert(it.key(), coverage);
    }
}

void OpenAiCompatProvider::recordEvidence(const QJsonObject &evidence)
{
    if (!m_config.enableTools || m_evidenceRoot.isEmpty())
        return;

    const QString rawPath = evidence.value(QStringLiteral("path")).toString();
    if (rawPath.isEmpty())
        return;
    const QString relative = QDir::fromNativeSeparators(QDir::cleanPath(rawPath));
    if (relative.isEmpty() || QDir::isAbsolutePath(relative)
        || relative == QLatin1String("..") || relative.startsWith(QLatin1String("../"))) {
        return;
    }

    const QFileInfo info(QDir(m_evidenceRoot).absoluteFilePath(relative));
    if (!info.isFile())
        return;
    // Keep ../ or symlinks from carrying the path outside the project
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || !canonical.startsWith(m_evidenceRoot + QLatin1Char('/')))
        return;

    const QDateTime mtime = info.lastModified();
    EvidenceEntry entry = m_evidence.value(relative);
    if (entry.fileTime != mtime) {
        // The file changed between answers, so the earlier line ranges can no longer be relied on
        entry.ranges.clear();
        entry.totalLines = 0;
    }
    entry.path = relative;
    entry.tool = evidence.value(QStringLiteral("tool")).toString();
    entry.fileTime = mtime;
    entry.verifiedAt = QDateTime::currentDateTimeUtc();

    const int totalLines = evidence.value(QStringLiteral("total_lines")).toInt();
    if (totalLines > 0)
        entry.totalLines = totalLines;
    const int startLine = evidence.value(QStringLiteral("start_line")).toInt();
    const int endLine = evidence.value(QStringLiteral("end_line")).toInt();
    if (startLine > 0 && endLine >= startLine) {
        entry.ranges.append(qMakePair(startLine, endLine));
        std::sort(entry.ranges.begin(), entry.ranges.end(),
                  [](const QPair<int, int> &left, const QPair<int, int> &right) {
                      return left.first < right.first;
                  });
        QVector<QPair<int, int>> merged;
        for (const QPair<int, int> &range : entry.ranges) {
            if (!merged.isEmpty() && range.first <= merged.last().second + 1)
                merged.last().second = qMax(merged.last().second, range.second);
            else
                merged.append(range);
        }
        entry.ranges = merged;
    }

    m_evidence.insert(relative, entry);

    // The summary only serves the "read less" goal; too many entries become a new context burden instead
    while (m_evidence.size() > 64) {
        auto oldest = std::min_element(
            m_evidence.begin(), m_evidence.end(),
            [](const EvidenceEntry &left, const EvidenceEntry &right) {
                return left.verifiedAt < right.verifiedAt;
            });
        if (oldest == m_evidence.end())
            break;
        m_evidence.erase(oldest);
    }
}

QString OpenAiCompatProvider::evidenceLedgerText() const
{
    if (m_evidence.isEmpty() || m_evidenceRoot.isEmpty())
        return {};

    QVector<EvidenceEntry> entries;
    entries.reserve(m_evidence.size());
    for (auto it = m_evidence.constBegin(); it != m_evidence.constEnd(); ++it)
        entries.append(it.value());
    std::sort(entries.begin(), entries.end(),
              [](const EvidenceEntry &left, const EvidenceEntry &right) {
                  return left.verifiedAt > right.verifiedAt;
              });
    if (entries.size() > 30)
        entries.resize(30);

    QStringList lines;
    for (const EvidenceEntry &entry : entries) {
        const QFileInfo info(QDir(m_evidenceRoot).absoluteFilePath(entry.path));
        QString state;
        if (!info.exists())
            state = QStringLiteral("missing now");
        else if (info.lastModified() != entry.fileTime)
            state = QStringLiteral("modified since it was read");
        else
            state = QStringLiteral("unchanged");

        QString coverage;
        if (entry.tool == QLatin1String("file_outline")) {
            coverage = QStringLiteral("its symbol outline was listed");
        } else if (entry.totalLines > 0 && !entry.ranges.isEmpty()) {
            QStringList ranges;
            const int shown = qMin(entry.ranges.size(), 4);
            for (int i = 0; i < shown; ++i) {
                ranges << QStringLiteral("%1-%2")
                              .arg(entry.ranges.at(i).first)
                              .arg(entry.ranges.at(i).second);
            }
            if (entry.ranges.size() > shown)
                ranges << QStringLiteral("and %1 more range(s)").arg(entry.ranges.size() - shown);
            coverage = QStringLiteral("already read lines %1 (of %2)")
                           .arg(ranges.join(QStringLiteral(", ")))
                           .arg(entry.totalLines);
        } else {
            coverage = QStringLiteral("already read");
        }

        lines << QStringLiteral("- %1: %2; %3 (last verified %4 UTC)")
                     .arg(entry.path, state, coverage,
                          entry.verifiedAt.toString(Qt::ISODate));
    }

    QString text = QStringLiteral(
        "Evidence ledger from earlier answers in this conversation (do not re-derive these "
        "facts):\n");
    text += lines.join(QLatin1Char('\n'));
    text += QStringLiteral(
        "\n\nReuse the conclusions already established above. Do not read files marked "
        "\"unchanged\" again and do not repeat searches for facts you already confirmed; "
        "re-read only files marked \"modified since it was read\" or \"missing now\", or when "
        "you need exact current lines to build a patch. When you must read, use one larger "
        "window (limit up to 2000) instead of many small offset slices. If the previous answer "
        "ended with an automatic budget/stop summary, continue from its pending items instead "
        "of starting the investigation over.");
    return text;
}

void OpenAiCompatProvider::resolveBudget(bool continueAnswer)
{
    // Only tool-call mode reaches the budget; non-tool mode has no pending confirmation, so ignore it
    if (!m_usingAgent || !m_agent)
        return;

    if (continueAnswer && !m_taskId.isEmpty() && !m_projectRoot.isEmpty()) {
        // The user explicitly chose to continue: add the extra daily budget and persist it, otherwise the next
        // budget check blocks again immediately with the old quota.
        TaskStore store(m_projectRoot);
        TaskRecord record;
        if (!store.load(m_taskId, &record))
            record = m_taskRecord;
        if (!record.taskId.isEmpty()) {
            TaskStore::rollWindow(&record);
            record.extraPromptTokens += kTaskExtraPromptTokens;
            record.extraRounds += kTaskExtraRounds;
            record.extraActiveMs += kTaskExtraActiveMs;
            record.updatedAt = QDateTime::currentDateTimeUtc();
            QString error;
            if (store.save(record, &error)) {
                m_taskRecord = record;
                m_taskLimits = TaskLimits::forRecord(
                    record,
                    TaskLimits::forModel(m_config.maxPromptTokens, m_config.maxToolRounds));
                m_agent->extendTaskBudget(kTaskExtraPromptTokens, kTaskExtraRounds,
                                          kTaskExtraActiveMs);
            } else {
                qCWarning(lcProvider, "event=task_budget_extend_failed task_id=%s error=%s",
                          qUtf8Printable(m_taskId), qUtf8Printable(error));
            }
        }
    }
    m_agent->resolveBudget(continueAnswer);
}

void OpenAiCompatProvider::notifyToolCallLeak()
{
    emit notice(tr("The model wrote a tool call as plain text, so no tools were run this turn. To"
                   " let the AI read files or query the index, enable \"Allow AI to use project"
                   " tools\" in AI settings and retry; if this keeps happening, switch to another"
                   " model."));
}

bool OpenAiCompatProvider::extractEditProposalsIfComplete(bool truncated)
{
    if (!truncated) {
        extractEditProposals();
        return false;
    }

    // finish_reason=length: the body is incomplete. Drop whole-file rewrite fences entirely,
    // sparing the user from judging whether a half-written file is usable.
    if (!hasEditProposalStart(m_fullText))
        return false;
    emit notice(tr("The answer was truncated at the length limit and its whole-file rewrite"
                   " suggestions were discarded; retry, or ask the model to edit in chunks with"
                   " apply_patch"));
    return true;
}

void OpenAiCompatProvider::extractEditProposals()
{
    if (!canEdit() || m_fullText.isEmpty())
        return;
    // Most answers carry no rewrite proposal, so do a cheap line-start match first rather than splitting the whole text
    if (!hasEditProposalStart(m_fullText))
        return;

    // Legacy text rewrites are still proposed one file at a time, preserving the original "single-file silent apply" behavior
    for (const EditProposal &proposal : parseEditProposals(m_fullText))
        emit editsProposed({proposal});
}

void OpenAiCompatProvider::resolveCommand(bool allowed)
{
    m_pendingApprovals = QJsonArray();
    m_agent->resumeAfterApproval();
    m_commands->resolveCommand(allowed);
}

void OpenAiCompatProvider::resolveCommand(bool allowed, CommandAllowScope scope)
{
    m_pendingApprovals = QJsonArray();
    m_agent->resumeAfterApproval();
    m_commands->resolveCommand(allowed, scope);
}

void OpenAiCompatProvider::resolveCommit(bool applied, const QString &error, int addedLines,
                                         int removedLines)
{
    m_pendingApprovals = QJsonArray();
    m_agent->resumeAfterApproval();
    m_patches->resolveCommit(applied, error, addedLines, removedLines);
}

void OpenAiCompatProvider::setTotalTimeoutForTesting(int ms)
{
    m_agent->setTotalTimeoutMs(ms);
}

bool OpenAiCompatProvider::hasPendingCommit() const
{
    return m_patches->hasPendingCommit();
}
