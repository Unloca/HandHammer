// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiHistoryDialog.h"

#include "AiEditDialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>

AiHistoryDialog::AiHistoryDialog(FileEditHistory *history, const QString &projectRoot,
                                 QWidget *parent)
    : QDialog(parent)
    , m_history(history)
    , m_projectRoot(projectRoot)
{
    setWindowTitle(tr("Edit history"));

    auto *layout = new QVBoxLayout(this);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    m_list = new QListWidget(splitter);
    m_list->setMinimumWidth(320);

    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);

    m_summary = new QLabel(right);
    m_summary->setWordWrap(true);
    rightLayout->addWidget(m_summary);

    m_view = new DiffView(right);
    rightLayout->addWidget(m_view, 1);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    layout->addWidget(splitter, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_rollbackButton = buttons->addButton(tr("Roll back to this version"), QDialogButtonBox::AcceptRole);
    m_clearButton = buttons->addButton(tr("Clear"), QDialogButtonBox::ActionRole);
    m_clearAllButton = buttons->addButton(tr("Clear all"), QDialogButtonBox::ActionRole);
    m_deleteFileButton = buttons->addButton(tr("Delete file"), QDialogButtonBox::ActionRole);
    buttons->button(QDialogButtonBox::Close)->setText(tr("Close"));
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_rollbackButton, &QPushButton::clicked, this, &AiHistoryDialog::confirmRollback);
    connect(m_clearButton, &QPushButton::clicked, this, &AiHistoryDialog::clearSelected);
    connect(m_clearAllButton, &QPushButton::clicked, this, &AiHistoryDialog::clearAll);
    connect(m_deleteFileButton, &QPushButton::clicked, this, &AiHistoryDialog::deleteFile);
    connect(m_list, &QListWidget::currentItemChanged, this, &AiHistoryDialog::refreshPreview);

    reloadList();

    layout->activate();
    const QSize needed = layout->sizeHint();
    resize(qMax(900, needed.width()), qMax(520, needed.height()));
    setMinimumSize(qMin(760, needed.width()), qMin(400, needed.height()));
}

void AiHistoryDialog::reloadList()
{
    m_list->clear();
    if (m_history) {
        for (const FileEditRecord &record : m_history->records()) {
            auto *item = new QListWidgetItem(
                tr("%1    %2    +%3 -%4    %5")
                    .arg(record.time)
                    .arg(displayPath(record.path))
                    .arg(record.addedLines)
                    .arg(record.removedLines)
                    .arg(sourceLabel(record.source)),
                m_list);
            item->setData(Qt::UserRole, record.id);
            item->setToolTip(record.path);
        }
    }

    const bool hasRecords = m_list->count() > 0;
    m_clearAllButton->setEnabled(hasRecords);
    if (hasRecords)
        m_list->setCurrentRow(0);
    else
        refreshPreview();
}

QString AiHistoryDialog::displayPath(const QString &absolutePath) const
{
    if (m_projectRoot.isEmpty())
        return absolutePath;
    const QString relative = QDir(m_projectRoot).relativeFilePath(absolutePath);
    return relative.startsWith(QLatin1String("..")) ? absolutePath : relative;
}

bool AiHistoryDialog::canDeleteFile(const FileEditRecord &record) const
{
    if (!record.created || record.path.isEmpty() || m_projectRoot.isEmpty())
        return false;

    const QFileInfo info(record.path);
    if (!info.isAbsolute() || !info.isFile())
        return false;

    const QString relative = QDir(m_projectRoot).relativeFilePath(record.path);
    return relative != QLatin1String("..")
           && !relative.startsWith(QLatin1String("../"))
           && !QDir::isAbsolutePath(relative);
}

QString AiHistoryDialog::sourceLabel(const QString &source) const
{
    if (source == QLatin1String("ai"))
        return tr("AI edit");
    if (source == QLatin1String("rollback"))
        return tr("Rollback");
    return tr("Manual save");
}

QString AiHistoryDialog::selectedRecordId() const
{
    return m_selectedIds.value(0);
}

void AiHistoryDialog::refreshPreview()
{
    m_selectedIds.clear();
    m_summary->clear();
    m_view->clear();
    m_clearButton->setEnabled(m_list->currentItem() != nullptr);
    m_deleteFileButton->setEnabled(false);

    if (!m_history) {
        m_summary->setText(tr("No edit history yet"));
        m_rollbackButton->setEnabled(false);
        return;
    }

    QListWidgetItem *item = m_list->currentItem();
    if (!item) {
        m_summary->setText(tr("No edit history yet"));
        m_rollbackButton->setEnabled(false);
        return;
    }

    const FileEditRecord record = m_history->recordById(item->data(Qt::UserRole).toString());
    // Only AI-created regular files still inside the current project can be deleted
    m_deleteFileButton->setEnabled(canDeleteFile(record));
    if (record.id.isEmpty() || !record.hasSnapshot) {
        m_summary->setText(tr("Snapshot for this record is unavailable: %1 (content too large or already"
                              " pruned)")
                               .arg(displayPath(record.path)));
        m_rollbackButton->setEnabled(false);
        return;
    }

    m_view->setDiff(m_history->textBefore(record), m_history->textAfter(record));
    m_summary->setText(tr("Time: %1    File: %2    Change: %3 line(s) added, %4 line(s) removed")
                           .arg(record.time)
                           .arg(displayPath(record.path))
                           .arg(record.addedLines)
                           .arg(record.removedLines));
    m_rollbackButton->setEnabled(true);
}

void AiHistoryDialog::confirmRollback()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;

    const FileEditRecord record = m_history ? m_history->recordById(item->data(Qt::UserRole).toString())
                                            : FileEditRecord();
    if (record.id.isEmpty() || !record.hasSnapshot)
        return;

    // One multi-file commit shares a groupId: selecting any member rolls back the whole group,
    // so a half rollback cannot happen
    QVector<FileEditRecord> group;
    if (!record.groupId.isEmpty()) {
        for (const FileEditRecord &candidate : m_history->records()) {
            if (candidate.groupId == record.groupId)
                group.append(candidate);
        }
    }
    if (group.isEmpty())
        group.append(record);

    QStringList files;
    for (const FileEditRecord &member : group) {
        if (!member.hasSnapshot) {
            QMessageBox::warning(this, tr("Edit history"),
                                 tr("The snapshot of \"%1\" in this commit is unavailable, so the whole set cannot be"
                                    " rolled back.")
                                     .arg(displayPath(member.path)));
            return;
        }
        files.append(displayPath(member.path));
    }

    QString message;
    if (group.size() > 1) {
        message = tr("This commit changed %1 files at once:\n%2\n\nRoll all of them back to the state"
                     " before the change?\nThe rollback itself is recorded in the history, so you can"
                     " roll back again.")
                      .arg(group.size())
                      .arg(files.join(QLatin1Char('\n')));
    } else {
        message = tr("Roll back %1 to the state before the change made at %2?\nThe rollback itself is"
                     " recorded in the history, so you can roll back again.")
                      .arg(displayPath(record.path))
                      .arg(record.time);
    }

    const auto answer = QMessageBox::question(this, tr("Edit history"), message,
                                              QMessageBox::Yes | QMessageBox::No,
                                              QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_selectedIds.clear();
    for (const FileEditRecord &member : group)
        m_selectedIds.append(member.id);
    accept();
}

void AiHistoryDialog::clearSelected()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!m_history || !item)
        return;

    const FileEditRecord record = m_history->recordById(item->data(Qt::UserRole).toString());
    if (record.id.isEmpty())
        return;

    const auto answer = QMessageBox::question(
        this, tr("Clear edit record"),
        tr("Delete the edit record of \"%1\" at %2?\nThe record can no longer be used for"
           " rollback after deletion.")
            .arg(displayPath(record.path))
            .arg(record.time),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_history->remove(record.id);
    reloadList();
}

void AiHistoryDialog::clearAll()
{
    if (!m_history || m_history->records().isEmpty())
        return;

    const auto answer = QMessageBox::question(
        this, tr("Clear all"),
        tr("Delete all %1 edit records?\nAll snapshots will be removed and cannot be recovered.")
            .arg(m_history->records().size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_history->clear();
    reloadList();
}

void AiHistoryDialog::deleteFile()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!m_history || !item)
        return;

    const FileEditRecord record = m_history->recordById(item->data(Qt::UserRole).toString());
    if (record.id.isEmpty() || !canDeleteFile(record))
        return;

    const auto answer = QMessageBox::question(
        this, tr("Delete file"),
        tr("Delete the file \"%1\" created by AI?\nThe file will be removed from disk, all of"
           " its edit records will be cleared, unsaved changes will be lost, and this"
           " cannot be undone.")
            .arg(displayPath(record.path)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_deletePath = record.path;
    accept();
}
