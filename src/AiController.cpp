// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiController.h"

#include "AiEditDialog.h"
#include "AiProvider.h"
#include "ContextPolicy.h"
#include "ExternalCommandProvider.h"
#include "FileEditHistory.h"
#include "OpenAiCompatProvider.h"
#include "WorkspaceCheckpoint.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QtConcurrent/QtConcurrentRun>

namespace {

// Files attached per request and the character cap for a single file
constexpr int kAiMaxFileChars = 200 * 1024;
constexpr int kAiMaxFiles = 20;
// Character cap for the selected text attached per request
constexpr int kMaxSelectionChars = 64 * 1024;

} // namespace

AiController::AiController(QObject *parent)
    : QObject(parent)
{
    m_external = new ExternalCommandProvider(this);
    m_http = new OpenAiCompatProvider(this);
    m_current = m_external;
    // The built-in tool loop manages checkpoint timing itself (once on first send / on resume).
    m_http->setWorkspaceCheckpointEnabled(true);
    connect(m_http, &AiProvider::checkpointCreated, this,
            &AiController::onProviderCheckpointCreated);
    connect(m_external, &AiProvider::checkpointCreated, this,
            &AiController::onProviderCheckpointCreated);
}

void AiController::setBackend(const QString &id)
{
    m_backendId = id == QLatin1String("openai") ? QStringLiteral("openai")
                                                : QStringLiteral("external");
    m_current = m_backendId == QLatin1String("openai") ? static_cast<AiProvider *>(m_http)
                                                       : static_cast<AiProvider *>(m_external);
}

bool AiController::isRunning() const
{
    // The preparation step (creating the checkpoint) also counts as running: the send button stays
    // disabled and stop can cancel a request that has not been sent yet
    return m_preparing || (m_current && m_current->isRunning());
}

bool AiController::sendInput(const AiRequestInput &input)
{
    // The caller has already confirmed no request is running; check once more to avoid
    // concurrent writes to the same backend
    if (!m_current || m_current->isRunning())
        return false;

    AiRequest request;
    request.prompt = input.prompt;
    request.projectRoot = m_projectRoot;
    request.promptTokenBudget = input.promptTokenBudget;
    request.taskId = input.taskId;
    request.sessionId = input.sessionId;
    request.externalSessionId = input.externalSessionId;
    request.history = input.history;
    request.activeFile = input.activeFile;
    request.selectionStartLine = input.selectionStartLine;
    request.selectionEndLine = input.selectionEndLine;
    request.selectionText = input.selectionText;
    request.activeFileText = input.activeFileText;

    if (request.selectionText.size() > kMaxSelectionChars) {
        request.selectionText.truncate(kMaxSelectionChars);
        request.selectionTruncated = true;
    }

    if (!input.activeFile.isEmpty()) {
        // The checkbox only forces an override; by default hard rules decide: small selections are
        // inlined, everything else gets pointers only
        ContextPolicyInput policy;
        policy.forceSelection = input.includeSelection;
        policy.forceFile = input.includeCurrentFile;
        policy.hasSelection = input.hasSelection;
        policy.hasActiveFile = true;
        policy.selectionChars = input.selectionChars;
        const ContextPlan plan = planContext(policy);

        if (plan.inlineSelection && !request.selectionText.isEmpty()) {
            appendContextFile(request, input.activeFile + QStringLiteral("#selection"),
                              request.selectionText);
        }
        if (plan.inlineFile && request.activeFileText) {
            const QString text = request.activeFileText();
            if (!text.isEmpty())
                appendContextFile(request, input.activeFile, text);
        }
    }

    // P2-5: snapshot the workspace before the AI modifies files, so any turn can be reverted from
    // the 「AI → 检查点回滚」 entry.
    // Timing depends on backend capabilities: the external command provider checkpoints before
    // each request, while the built-in tool loop checkpoints inside the run lifecycle (including
    // resume from a snapshot), so the workspace is not rescanned here.
    // Read-only backends (traecli's explicit read-only mode) cannot modify the workspace, so
    // checkpoints are skipped to avoid re-walking the tree on every turn in large projects;
    // traecli's default workspace-write can modify files and must checkpoint.
    const AiCapabilities caps = m_current->capabilities();
    if (caps.checkpoint == AiCapabilities::Checkpoint::PerRequest && caps.writesWorkspace
        && !m_projectRoot.isEmpty() && WorkspaceCheckpoint(m_projectRoot).isAvailable()) {
        beginCheckpointAndSend(request);
        return true;
    }

    if (m_host.busyStatus)
        m_host.busyStatus(QString()); // No checkpoint preparation step: restore the default waiting text
    m_current->send(request);
    return true;
}

void AiController::beginCheckpointAndSend(const AiRequest &request)
{
    m_preparing = true;
    m_cancelPreparing = false;
    m_pendingRequest = std::make_shared<AiRequest>(request);

    QString label = request.prompt.simplified();
    if (label.size() > 40)
        label = label.left(40) + QStringLiteral("…");
    if (label.isEmpty())
        label = tr("AI request");
    const QString caption = tr("Before AI request: %1").arg(label);
    const QString root = m_projectRoot;

    if (m_host.busyStatus)
        m_host.busyStatus(tr("Preparing the workspace checkpoint…"));

    if (!m_checkpointWatcher) {
        m_checkpointWatcher = new QFutureWatcher<CheckpointResult>(this);
        connect(m_checkpointWatcher, &QFutureWatcher<CheckpointResult>::finished, this,
                &AiController::onCheckpointFinished);
    }
    m_checkpointWatcher->setFuture(QtConcurrent::run([root, caption]() {
        CheckpointResult result;
        WorkspaceCheckpoint checkpoint(root);
        result.id = checkpoint.create(caption, &result.error);
        return result;
    }));
}

void AiController::onCheckpointFinished()
{
    const CheckpointResult result = m_checkpointWatcher->result();
    m_preparing = false;
    const bool canceled = m_cancelPreparing;
    m_cancelPreparing = false;

    if (m_host.busyStatus)
        m_host.busyStatus(QString());

    if (canceled || !m_pendingRequest) {
        m_pendingRequest.reset();
        return;
    }

    reportCheckpointResult(result);

    // A failed checkpoint does not block the request: send anyway, this turn just cannot be
    // rolled back in one click.
    AiRequest request = std::move(*m_pendingRequest);
    m_pendingRequest.reset();
    m_current->send(request);
}

void AiController::reportCheckpointResult(const CheckpointResult &result)
{
    if (!result.id.isEmpty() && m_host.checkpointCreated)
        m_host.checkpointCreated(result.id);

    if (!m_host.statusMessage)
        return;

    if (result.id.isEmpty()) {
        QString error = result.error.simplified();
        if (error.size() > 200)
            error = error.left(200) + QStringLiteral("…");
        m_host.statusMessage(tr("Failed to create the workspace checkpoint: %1").arg(error), 8000);
    } else {
        m_host.statusMessage(tr("Workspace checkpoint created: %1").arg(result.id), 5000);
    }
}

void AiController::onProviderCheckpointCreated(const QString &id)
{
    if (id.isEmpty())
        return;
    if (m_host.checkpointCreated)
        m_host.checkpointCreated(id);
    if (m_host.statusMessage)
        m_host.statusMessage(tr("Workspace checkpoint created: %1").arg(id), 5000);
}

void AiController::cancel()
{
    // Still creating the checkpoint: drop the pending request so nothing is sent once the worker
    // finishes
    if (m_preparing) {
        m_cancelPreparing = true;
        return;
    }
    if (m_current)
        m_current->cancel();
}

void AiController::invalidateToolCache()
{
    if (m_current)
        m_current->invalidateToolCache();
}

void AiController::shutdown()
{
    // The checkpoint thread cannot be interrupted: just flag the cancel so no request is sent
    // after it finishes
    if (m_preparing)
        m_cancelPreparing = true;
    if (m_external)
        m_external->shutdown();
    if (m_current && m_current != m_external)
        m_current->shutdown();
}

void AiController::appendContextFile(AiRequest &request, const QString &label,
                                     const QString &content) const
{
    if (request.files.size() >= kAiMaxFiles)
        return;

    QString text = content;
    if (text.size() > kAiMaxFileChars) {
        text.truncate(kAiMaxFileChars);
        text += QStringLiteral("\n…(已截断)");
    }
    request.files.append(qMakePair(label, text));
}

bool AiController::applyEditInternal(const QString &path, const QString &content,
                                     bool rejectLargeFullRewrite, QString *error)
{
    auto reject = [&](const QString &message) {
        if (error)
            *error = message;
        if (m_host.notify)
            m_host.notify(message);
        return false;
    };

    const QString trimmedPath = path.trimmed();
    if (trimmedPath.isEmpty())
        return reject(tr("The change suggested by the AI has no file path"));

    // Reject paths with no file name: placeholders like ., .. or ... usually mean the model
    // quoted the edit format itself in its prose and it was misparsed as a proposal; such a name
    // must never be written to disk.
    const QString fileName = QFileInfo(trimmedPath).fileName();
    if (fileName.isEmpty() || fileName == QLatin1String(".")
        || fileName == QLatin1String("..")
        || fileName.count(QLatin1Char('.')) == fileName.size()) {
        qWarning("event=edit_path_rejected path=%s", qPrintable(trimmedPath));
        return reject(tr("The change suggested by the AI has an invalid path: %1").arg(trimmedPath));
    }

    // Resolve relative paths against the current project root
    QString absolute = trimmedPath;
    if (QFileInfo(trimmedPath).isRelative()) {
        const QString base = m_projectRoot.isEmpty() ? QDir::currentPath() : m_projectRoot;
        absolute = QDir(base).absoluteFilePath(trimmedPath);
    }
    absolute = QDir::cleanPath(absolute);

    const QString display = m_host.displayPath ? m_host.displayPath(absolute) : absolute;
    const QString oldText = m_host.readFile ? m_host.readFile(absolute) : QString();

    const bool inProject = !m_projectRoot.isEmpty()
        && (absolute == m_projectRoot
            || absolute.startsWith(m_projectRoot + QLatin1Char('/')));
    const bool exists = m_host.fileExists ? m_host.fileExists(absolute) : false;

    // With unsaved editor content the on-disk version is not what the user sees, so writing
    // directly would discard their input
    if (exists && m_host.isFileDirty && m_host.isFileDirty(absolute))
        return reject(tr("%1 has unsaved changes in the editor and was skipped. Save or discard the"
                         " changes and retry")
                          .arg(display));

    // No whole-file rewrite for large files: above kMaxFullRewriteLines only local apply_patch
    // edits are accepted. A truncated file on disk is worse than "cannot change it", so let the
    // model retry instead.
    // New files are exempt: apply_patch can only touch existing files, so a full write is the only way.
    if (rejectLargeFullRewrite && exists) {
        const int oldLines = editContentLines(oldText);
        const int newLines = editContentLines(content);
        if (qMax(oldLines, newLines) > kMaxFullRewriteLines) {
            return reject(tr("Ignored the whole-file rewrite of %1 (%2 lines → %3 lines): for large files,"
                             " edit in chunks with apply_patch")
                              .arg(display)
                              .arg(oldLines)
                              .arg(newLines));
        }
    }

    if (oldText == content)
        return reject(tr("The change suggested by the AI matches the current content; nothing to apply: %1").arg(display));

    bool textFile = true;
    if (exists && m_host.isTextFile)
        textFile = m_host.isTextFile(absolute);

    QString applyError;
    if (inProject && exists && textFile) {
        // Existing text file inside the project: open it and replace the whole content in an
        // undoable way, and write it to disk at the same time
        if (!m_host.applyContent || !m_host.applyContent(absolute, content, true, &applyError))
            return reject(applyError);
    } else {
        // New file, file outside the project, or binary file: ask the user first
        const bool accepted =
            !m_host.confirmSingleEdit || m_host.confirmSingleEdit(absolute, oldText, content);
        if (!accepted)
            return reject(tr("Discarded the change suggested by the AI: %1").arg(display));
        if (!m_host.applyContent || !m_host.applyContent(absolute, content, false, &applyError))
            return reject(applyError);
        // A new file has no open tab, so open it for the user after writing
        if (!exists && m_host.showFile)
            m_host.showFile(absolute);
    }

    // File content changed: invalidate the backend's tool result cache for this turn so later
    // read_file/search calls see the new content
    invalidateToolCache();

    // Keep a record: store the full before/after content so this change can be reverted later
    if (m_history) {
        const QVector<DiffLine> diff = TextDiff::compute(oldText, content);
        int added = 0;
        int removed = 0;
        for (const DiffLine &line : diff) {
            if (line.kind == DiffLine::Added)
                ++added;
            else if (line.kind == DiffLine::Removed)
                ++removed;
        }
        m_history->add(absolute, QStringLiteral("ai"), oldText, content, added, removed, !exists);
    }
    if (m_host.refreshActions)
        m_host.refreshActions(); // Once a record exists (even without a project dir) 「修改历史」 must become enabled

    if (m_host.notify)
        m_host.notify(tr("Applied the change suggested by the AI: %1").arg(display));
    if (m_host.statusMessage) {
        m_host.statusMessage(
            tr("Applied the AI change: %1 (undo with Ctrl+Z, or roll it back from \"Edit"
               " history\")").arg(display), 6000);
    }
    return true;
}

// Delete a single file: same path validation as rewrites, but confirmation is mandatory and the
// full old content is kept in the edit history so 「回退」 can restore the file later.
bool AiController::applyDeletionInternal(const QString &path, QString *error)
{
    auto reject = [&](const QString &message) {
        if (error)
            *error = message;
        if (m_host.notify)
            m_host.notify(message);
        return false;
    };

    const QString trimmedPath = path.trimmed();
    if (trimmedPath.isEmpty())
        return reject(tr("The deletion suggested by the AI has no file path"));
    const QString fileName = QFileInfo(trimmedPath).fileName();
    if (fileName.isEmpty() || fileName == QLatin1String(".")
        || fileName == QLatin1String("..")
        || fileName.count(QLatin1Char('.')) == fileName.size()) {
        return reject(tr("The deletion suggested by the AI has an invalid path: %1").arg(trimmedPath));
    }

    QString absolute = trimmedPath;
    if (QFileInfo(trimmedPath).isRelative()) {
        const QString base = m_projectRoot.isEmpty() ? QDir::currentPath() : m_projectRoot;
        absolute = QDir(base).absoluteFilePath(trimmedPath);
    }
    absolute = QDir::cleanPath(absolute);

    const QString display = m_host.displayPath ? m_host.displayPath(absolute) : absolute;
    const bool exists = m_host.fileExists ? m_host.fileExists(absolute) : false;
    if (!exists || !QFileInfo(absolute).isFile())
        return reject(tr("Cannot delete %1: the file does not exist or is not a regular file").arg(display));
    if (m_host.isFileDirty && m_host.isFileDirty(absolute))
        return reject(tr("%1 has unsaved changes in the editor, so the deletion was skipped. Save or"
                         " discard the changes first")
                          .arg(display));
    if (!m_host.removeCreatedFile)
        return reject(tr("This interface does not support deleting files"));

    if (m_host.confirm) {
        const QString text =
            tr("Delete %1?\n\nThe file contents are recorded in \"Edit history\", so they can be"
               " restored later.").arg(display);
        if (!m_host.confirm(tr("Delete file"), text))
            return reject(tr("Discarded the deletion: %1").arg(display));
    }

    const QString oldText = m_host.readFile ? m_host.readFile(absolute) : QString();
    m_host.removeCreatedFile(absolute);
    if (m_host.fileExists && m_host.fileExists(absolute))
        return reject(tr("Failed to delete: %1").arg(display));

    invalidateToolCache();

    if (m_history) {
        const int removed = editContentLines(oldText);
        m_history->add(absolute, QStringLiteral("ai"), oldText, QString(), 0, removed, false);
    }
    if (m_host.refreshActions)
        m_host.refreshActions();
    if (m_host.statusMessage)
        m_host.statusMessage(tr("Deleted %1 (can be rolled back from \"Edit history\")").arg(display), 6000);
    return true;
}

// Multiple file changes in one answer: validate everything first, ask for confirmation once, then
// write file by file; if any write fails, the files already written are restored, guaranteeing
// "all or nothing".
void AiController::applyEdits(const QVector<EditProposal> &edits)
{
    if (edits.isEmpty())
        return;

    // A single file keeps the original write flow (in-project text files need no confirmation)
    if (edits.size() == 1) {
        QString ignored;
        if (edits.first().deleted)
            applyDeletionInternal(edits.first().path, &ignored);
        else
            applyEditInternal(edits.first().path, edits.first().content,
                              !edits.first().stagedPatch, &ignored);
        return;
    }

    applyEditsPlanned(edits, true, nullptr);
}

bool AiController::applyEditsSync(const QVector<EditProposal> &edits, QString *error,
                                  int *addedLines, int *removedLines)
{
    // Same-turn commit: the user already clicked "apply" in the confirmation dialog, so do not
    // ask a second time.
    return applyEditsPlanned(edits, false, error, addedLines, removedLines);
}

bool AiController::applyEditsPlanned(const QVector<EditProposal> &edits, bool askConfirmation,
                                     QString *error, int *addedLines, int *removedLines)
{
    if (addedLines)
        *addedLines = 0;
    if (removedLines)
        *removedLines = 0;

    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (edits.isEmpty())
        return fail(tr("There are no changes to apply"));

    struct PlannedEdit
    {
        QString absolute;
        QString display;
        QString oldText;
        QString content;
        bool exists = false;
        bool deleted = false;
        int added = 0;
        int removed = 0;
    };

    QVector<PlannedEdit> plan;
    QStringList problems;
    QSet<QString> seen;
    for (const EditProposal &proposal : edits) {
        const QString trimmedPath = proposal.path.trimmed();
        if (trimmedPath.isEmpty()) {
            problems.append(tr("Missing file path"));
            continue;
        }
        // Same rejection rule as single-file paths: placeholders like . / .. / ... are not file names
        const QString fileName = QFileInfo(trimmedPath).fileName();
        if (fileName.isEmpty() || fileName == QLatin1String(".")
            || fileName == QLatin1String("..")
            || fileName.count(QLatin1Char('.')) == fileName.size()) {
            problems.append(tr("Invalid path: %1").arg(trimmedPath));
            continue;
        }

        QString absolute = trimmedPath;
        if (QFileInfo(trimmedPath).isRelative()) {
            const QString base = m_projectRoot.isEmpty() ? QDir::currentPath() : m_projectRoot;
            absolute = QDir(base).absoluteFilePath(trimmedPath);
        }
        absolute = QDir::cleanPath(absolute);
        if (seen.contains(absolute)) {
            problems.append(tr("The same file was changed more than once: %1").arg(trimmedPath));
            continue;
        }
        seen.insert(absolute);

        const QString display = m_host.displayPath ? m_host.displayPath(absolute) : absolute;
        const bool exists = m_host.fileExists ? m_host.fileExists(absolute) : false;
        const QString oldText = m_host.readFile ? m_host.readFile(absolute) : QString();

        if (proposal.deleted) {
            if (!exists || !QFileInfo(absolute).isFile()) {
                problems.append(tr("%1 does not exist and cannot be deleted").arg(display));
                continue;
            }
            if (m_host.isFileDirty && m_host.isFileDirty(absolute)) {
                problems.append(tr("%1 has unsaved changes in the editor; the deletion was skipped").arg(display));
                continue;
            }
            PlannedEdit item;
            item.absolute = absolute;
            item.display = display;
            item.oldText = oldText;
            item.exists = true;
            item.deleted = true;
            item.removed = editContentLines(oldText);
            plan.append(item);
            continue;
        }

        if (exists) {
            // A whole-file rewrite of a large file is expensive and tends to be cut off at the
            // output cap, so apply_patch is required instead. Staged patch content comes from a
            // local patch, is complete and reliable, and is exempt from this rule.
            const int oldLines = editContentLines(oldText);
            const int newLines = editContentLines(proposal.content);
            if (!proposal.stagedPatch && qMax(oldLines, newLines) > kMaxFullRewriteLines) {
                problems.append(tr("%1 is over %2 lines; edit it in chunks with apply_patch")
                                    .arg(display)
                                    .arg(kMaxFullRewriteLines));
                continue;
            }
            if (m_host.isTextFile && !m_host.isTextFile(absolute)) {
                problems.append(tr("%1 is not a text file; the rewrite was refused").arg(display));
                continue;
            }
            // Same-turn commits must also avoid unsaved editor content, otherwise the disk baseline
            // would overwrite text the user is still writing
            if (m_host.isFileDirty && m_host.isFileDirty(absolute)) {
                problems.append(tr("%1 has unsaved changes in the editor; save them first").arg(display));
                continue;
            }
        }

        if (oldText == proposal.content)
            continue; // Identical content: no confirmation and no write needed

        PlannedEdit item;
        item.absolute = absolute;
        item.display = display;
        item.oldText = oldText;
        item.content = proposal.content;
        item.exists = exists;
        const QVector<DiffLine> diff = TextDiff::compute(oldText, proposal.content);
        for (const DiffLine &line : diff) {
            if (line.kind == DiffLine::Added)
                ++item.added;
            else if (line.kind == DiffLine::Removed)
                ++item.removed;
        }
        plan.append(item);
    }

    if (!problems.isEmpty()) {
        // One invalid file aborts the whole batch, so nothing is applied halfway
        const QString message = problems.join(QLatin1Char('\n'));
        if (m_host.notify) {
            m_host.notify(tr("Canceled this multi-file change (no file was written):\n%1").arg(message));
        }
        return fail(message);
    }
    if (plan.isEmpty()) {
        if (m_host.notify)
            m_host.notify(tr("The change suggested by the AI matches the current content; nothing to apply"));
        return fail(tr("The change matches the current content; nothing to apply"));
    }

    // Single confirmation: list every file with its line delta
    QStringList lines;
    for (const PlannedEdit &item : plan) {
        lines.append(tr("  %1    +%2 -%3%4")
                         .arg(item.display)
                         .arg(item.added)
                         .arg(item.removed)
                         .arg(item.deleted ? tr("(deleted)")
                                           : (item.exists ? QString() : tr("(new)"))));
    }
    const QString confirmText =
        tr("The AI suggests changing %1 files at once:\n\n%2\n\nOnce confirmed, all of them are"
           " written at the same time.")
            .arg(plan.size())
            .arg(lines.join(QLatin1Char('\n')));
    if (askConfirmation && m_host.confirm && !m_host.confirm(tr("Apply AI changes"), confirmText)) {
        if (m_host.notify)
            m_host.notify(tr("Discarded the multi-file change suggested by the AI (%1 files)").arg(plan.size()));
        return fail(tr("The user canceled the apply"));
    }

    QVector<PlannedEdit> applied;
    for (const PlannedEdit &item : plan) {
        QString applyError;
        bool ok = false;
        if (item.deleted) {
            if (m_host.removeCreatedFile) {
                m_host.removeCreatedFile(item.absolute);
                ok = !(m_host.fileExists && m_host.fileExists(item.absolute));
                if (!ok)
                    applyError = tr("The file still exists");
            } else {
                applyError = tr("This interface does not support deleting files");
            }
        } else {
            ok = m_host.applyContent
                && m_host.applyContent(item.absolute, item.content, true, &applyError);
        }
        if (!ok) {
            // Roll back the files already written: restore old content for existing files, and
            // delete plus close the tab for newly created ones
            for (int i = applied.size() - 1; i >= 0; --i) {
                const PlannedEdit &done = applied.at(i);
                if (done.exists) {
                    QString ignored;
                    if (m_host.applyContent)
                        m_host.applyContent(done.absolute, done.oldText, true, &ignored);
                    continue;
                }
                if (m_host.removeCreatedFile)
                    m_host.removeCreatedFile(done.absolute);
            }
            if (m_host.notify) {
                m_host.notify(tr("Failed to write %1; rolled back every change from this operation: %2")
                                  .arg(item.display, applyError));
            }
            return fail(applyError.isEmpty() ? tr("Write failed") : applyError);
        }
        applied.append(item);
    }

    // File content changed: invalidate the backend's tool result cache for this turn
    invalidateToolCache();

    int totalAdded = 0;
    int totalRemoved = 0;
    for (const PlannedEdit &item : applied) {
        totalAdded += item.added;
        totalRemoved += item.removed;
    }
    if (addedLines)
        *addedLines = totalAdded;
    if (removedLines)
        *removedLines = totalRemoved;

    // Records from the same commit share a groupId so the history can roll them back together
    if (m_history) {
        const QString groupId =
            QStringLiteral("group-") + QString::number(QDateTime::currentMSecsSinceEpoch());
        for (const PlannedEdit &item : applied) {
            m_history->add(item.absolute, QStringLiteral("ai"), item.oldText, item.content,
                           item.added, item.removed, !item.exists, groupId);
        }
    }
    if (m_host.refreshActions)
        m_host.refreshActions();

    if (m_host.notify) {
        m_host.notify(tr("Applied the AI changes to %1 files (roll the whole set back from the edit"
                         " history)")
                          .arg(applied.size()));
    }
    if (m_host.statusMessage)
        m_host.statusMessage(tr("Applied AI changes: %1 files").arg(applied.size()), 6000);
    return true;
}

bool AiController::rollbackRecords(const QStringList &ids)
{
    if (!m_history || ids.isEmpty())
        return false;

    QVector<FileEditRecord> records;
    for (const QString &id : ids) {
        const FileEditRecord record = m_history->recordById(id);
        if (record.id.isEmpty() || !record.hasSnapshot)
            continue;
        records.append(record);
    }
    if (records.isEmpty()) {
        if (m_host.statusMessage)
            m_host.statusMessage(tr("The snapshot for this change record is unavailable"), 4000);
        return false;
    }

    struct AppliedRollback
    {
        FileEditRecord record;
        QString current;
        QString target;
    };
    QVector<AppliedRollback> applied;
    QStringList failures;
    for (const FileEditRecord &record : records) {
        const QString current = m_host.readFile ? m_host.readFile(record.path) : QString();
        const QString target = m_history->textBefore(record);
        if (current == target)
            continue; // Already at the target version, skip

        QString error;
        // The target version is non-empty but the file was deleted (e.g. rolling back a deletion):
        // it must be written back to disk right away; merely opening an unsaved editor is not a restore.
        const bool targetMissing =
            m_host.fileExists ? !m_host.fileExists(record.path) : false;
        const bool ok = m_host.applyContent
            && m_host.applyContent(record.path, target, targetMissing, &error);
        if (!ok) {
            const QString display =
                m_host.displayPath ? m_host.displayPath(record.path) : record.path;
            failures.append(display + QStringLiteral(": ") + error);
            // Whole-group rollback: restore the files already reverted to their pre-operation content
            if (records.size() > 1 && m_host.applyContent) {
                for (int i = applied.size() - 1; i >= 0; --i) {
                    QString ignored;
                    m_host.applyContent(applied.at(i).record.path, applied.at(i).current, false,
                                        &ignored);
                }
            }
            if (m_host.notify) {
                if (records.size() > 1) {
                    m_host.notify(tr("Rollback failed; every rollback from this operation was undone:\n%1")
                                      .arg(failures.join(QLatin1Char('\n'))));
                } else {
                    m_host.notify(error);
                }
            }
            return false;
        }
        AppliedRollback item;
        item.record = record;
        item.current = current;
        item.target = target;
        applied.append(item);
    }

    if (applied.isEmpty()) {
        if (m_host.statusMessage)
            m_host.statusMessage(tr("The file contents already match the target version"), 4000);
        return false;
    }

    // The rollback itself is recorded too, so it can be rolled back again (records of one group
    // share a fresh groupId)
    const QString groupId = applied.size() > 1
        ? QStringLiteral("group-") + QString::number(QDateTime::currentMSecsSinceEpoch())
        : QString();
    QStringList rolledBack;
    for (const AppliedRollback &item : applied) {
        const QVector<DiffLine> diff = TextDiff::compute(item.current, item.target);
        int added = 0;
        int removed = 0;
        for (const DiffLine &line : diff) {
            if (line.kind == DiffLine::Added)
                ++added;
            else if (line.kind == DiffLine::Removed)
                ++removed;
        }
        m_history->add(item.record.path, QStringLiteral("rollback"), item.current, item.target,
                       added, removed, false, groupId);
        rolledBack.append(m_host.displayPath ? m_host.displayPath(item.record.path)
                                             : item.record.path);
    }

    if (m_host.notify) {
        m_host.notify(
            tr("Rolled back the AI change: %1").arg(rolledBack.join(QStringLiteral(", "))));
    }
    if (m_host.statusMessage)
        m_host.statusMessage(tr("Rolled back to the version before the change: %1 files").arg(applied.size()), 6000);
    return true;
}
