// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef COMMANDALLOWLISTDIALOG_H
#define COMMANDALLOWLISTDIALOG_H

#include <QDialog>

class CommandAllowList;
class QCheckBox;
class QPushButton;
class QTreeWidget;

// Command allow list manager: lists this project's entries (session-level + permanent),
// which can be removed one by one or all at once; the checkbox at the top, 「放行所有命令」,
// is a global QSettings switch that leaves only destructive commands needing confirmation.
class CommandAllowListDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CommandAllowListDialog(CommandAllowList &allowList, QWidget *parent = nullptr);

private:
    void reload();
    void removeCurrent();
    void clearAll();

    CommandAllowList &m_allowList;
    QCheckBox *m_allowAllCheck = nullptr;
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_removeButton = nullptr;
    QPushButton *m_clearButton = nullptr;
};

#endif // COMMANDALLOWLISTDIALOG_H
