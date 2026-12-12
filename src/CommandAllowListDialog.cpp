// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "CommandAllowListDialog.h"

#include "CommandAllowList.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QString scopeText(CommandAllowScope scope)
{
    switch (scope) {
    case CommandAllowScope::Persistent:
        return QObject::tr("Permanent");
    case CommandAllowScope::Session:
    default:
        return QObject::tr("This run");
    }
}

QString matchText(CommandMatch match)
{
    switch (match) {
    case CommandMatch::Subcommand:
        return QObject::tr("Allowed per subcommand");
    case CommandMatch::Exact:
    default:
        return QObject::tr("Exact command");
    }
}

} // namespace

CommandAllowListDialog::CommandAllowListDialog(CommandAllowList &allowList, QWidget *parent)
    : QDialog(parent)
    , m_allowList(allowList)
{
    setWindowTitle(tr("Command allow list"));
    resize(820, 420);

    auto *layout = new QVBoxLayout(this);

    auto *hint = new QLabel(
        tr("Commands that hit the allow list no longer show a dialog; the AI panel leaves a"
           " note instead. Most entries require the program name, all arguments and the"
           " working directory to match exactly; git read-only subcommands (status, log,"
           " diff, show, etc.) are allowed by \"subcommand + same project directory\", so"
           " different arguments still match, but options such as --exec-path, --git-dir or"
           " --output still require confirmation command by command, as do write"
           " subcommands (commit, merge, push, etc.). Permanent entries expire after 30"
           " days without use; programs that run scripts or build files from the project"
           " (make, gradlew, npm, etc.) are only allowed for the current run."),
        this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    // Global switch: AI productivity is mostly limited by how many prompts appear, so it needs an
    // "allow everything" level; destructive commands like delete/overwrite still ask one by one,
    // so the allow-all mode does not become unconditional trust.
    m_allowAllCheck =
        new QCheckBox(tr("Allow all commands (only destructive ones such as rm, dd or git reset --hard"
                         " still need confirmation)"), this);
    m_allowAllCheck->setToolTip(
        tr("Applies globally and stays on when you switch projects. While enabled, the"
           " program allow list no longer applies and commands for building, testing or"
           " querying run directly; commands that delete or overwrite data, such as rm, dd,"
           " mkfs, truncate or git reset --hard, still show a dialog every time."));
    m_allowAllCheck->setChecked(m_allowList.allowAllCommands());
    layout->addWidget(m_allowAllCheck);
    connect(m_allowAllCheck, &QCheckBox::toggled, this,
            [this](bool on) { m_allowList.setAllowAllCommands(on); });

    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels({tr("Program"), tr("Arguments"), tr("Working directory"), tr("Scope / Usage")});
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    layout->addWidget(m_tree, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("Close"));
    m_removeButton = buttons->addButton(tr("Remove selected"), QDialogButtonBox::ActionRole);
    m_clearButton = buttons->addButton(tr("Clear all"), QDialogButtonBox::DestructiveRole);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_removeButton, &QPushButton::clicked, this, &CommandAllowListDialog::removeCurrent);
    connect(m_clearButton, &QPushButton::clicked, this, &CommandAllowListDialog::clearAll);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this,
            [this]() { m_removeButton->setEnabled(m_tree->currentItem() != nullptr); });

    reload();
}

void CommandAllowListDialog::reload()
{
    m_tree->clear();

    const QVector<CommandAllowEntry> entries = m_allowList.entries();
    for (int i = 0; i < entries.size(); ++i) {
        const CommandAllowEntry &entry = entries.at(i);
        auto *item = new QTreeWidgetItem(m_tree);
        item->setText(0, entry.program);
        item->setText(1, entry.args.join(QLatin1Char(' ')));
        item->setText(2, entry.workDir);
        // Granularity must be visible in the UI: a subcommand-level entry covers more than this one argument line
        item->setText(3, tr("%1 · %2 · used %3 times · %4")
                            .arg(scopeText(entry.scope), matchText(entry.match))
                            .arg(entry.useCount)
                            .arg(entry.lastUsedAt.isValid()
                                     ? entry.lastUsedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                                     : QStringLiteral("—")));
        item->setData(0, Qt::UserRole, i);
    }

    if (entries.isEmpty()) {
        auto *placeholder = new QTreeWidgetItem(m_tree);
        placeholder->setText(0, tr("(no allow records for the current project)"));
        placeholder->setFirstColumnSpanned(true);
        placeholder->setFlags(Qt::NoItemFlags);
    }

    m_removeButton->setEnabled(false);
    m_clearButton->setEnabled(!entries.isEmpty());
}

void CommandAllowListDialog::removeCurrent()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!item)
        return;
    m_allowList.removeAt(item->data(0, Qt::UserRole).toInt());
    reload();
}

void CommandAllowListDialog::clearAll()
{
    if (m_allowList.entries().isEmpty())
        return;
    m_allowList.clearAll();
    reload();
}
