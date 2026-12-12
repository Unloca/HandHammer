// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIHISTORYDIALOG_H
#define AIHISTORYDIALOG_H

#include "FileEditHistory.h"

#include <QDialog>
#include <QString>
#include <QStringList>

class DiffView;
class QLabel;
class QListWidget;
class QPushButton;

// Edit history: past file changes on the left, a diff preview of the selected change on the
// right; the selected file can be rolled back to its state before that change, single or all
// records can be deleted, and files created by the AI can be deleted outright.
// After a rollback or file deletion is confirmed, the dialog closes with Accepted.
class AiHistoryDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AiHistoryDialog(FileEditHistory *history, const QString &projectRoot,
                             QWidget *parent = nullptr);

    // Record ids the user chose to roll back; valid only when the dialog is Accepted.
    // When the selection belongs to a multi-file commit, all records of that group are
    // returned (rolled back as a unit).
    QStringList selectedRecordIds() const { return m_selectedIds; }
    QString selectedRecordId() const; // first one (single-record rollback compatibility)

    // Absolute path of the file the user asked to delete; non-empty means this run is a
    // delete-file operation
    QString deleteRequestedPath() const { return m_deletePath; }

private slots:
    void refreshPreview();
    void confirmRollback();
    void clearSelected();
    void clearAll();
    void deleteFile();

private:
    void reloadList();
    QString displayPath(const QString &absolutePath) const;
    QString sourceLabel(const QString &source) const;
    // Only regular files inside the current project may be deleted, so tampered history
    // data cannot delete external files
    bool canDeleteFile(const FileEditRecord &record) const;

    FileEditHistory *m_history = nullptr;
    QString m_projectRoot;
    QListWidget *m_list = nullptr;
    QLabel *m_summary = nullptr;
    DiffView *m_view = nullptr;
    QPushButton *m_rollbackButton = nullptr;
    QPushButton *m_clearButton = nullptr;
    QPushButton *m_clearAllButton = nullptr;
    QPushButton *m_deleteFileButton = nullptr;
    QStringList m_selectedIds;
    QString m_deletePath;
};

#endif // AIHISTORYDIALOG_H
