// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiCommandDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSize>
#include <QStringList>
#include <QStyle>
#include <QVBoxLayout>
#include <QWidget>

namespace {

// Width range of the command view (pixels): short commands should not look empty, and
// overlong lines go to the horizontal scrollbar
constexpr int kMinViewWidth = 512;
constexpr int kMaxViewWidth = 960;
// Max number of command lines shown at once; extra lines scroll vertically
constexpr int kMaxViewRows = 14;
// Enter/Esc arriving within this window after the dialog opens is a leftover from
// earlier input and is dropped
constexpr int kKeyGuardMs = 400;

} // namespace

AiCommandDialog::AiCommandDialog(const QString &command, const QString &workingDir,
                                 const QString &program, QWidget *parent, int riskLevel,
                                 const QString &riskReason, const QString &purpose)
    : QDialog(parent)
{
    setWindowTitle(tr("The AI asks to run a command"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(10);

    // Keep the warning icon in the title row for the same visual weight as the old message box
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(10);
    auto *icon = new QLabel(this);
    icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(32, 32));
    icon->setAlignment(Qt::AlignTop);
    auto *title = new QLabel(tr("The AI assistant asks to run a command on this machine:"), this);
    title->setWordWrap(true);
    titleRow->addWidget(icon);
    titleRow->addWidget(title, 1);
    layout->addLayout(titleRow);

    // Program name and working directory get a line each; plain text, selectable for
    // copying (often needed when checking the path)
    auto *meta = new QLabel(tr("Program: %1\nWorking directory: %2").arg(program, workingDir), this);
    meta->setTextFormat(Qt::PlainText);
    meta->setTextInteractionFlags(Qt::TextSelectableByMouse);
    meta->setWordWrap(true);
    layout->addWidget(meta);

    // Risk and purpose: the level comes from local rules, the model may only add notes.
    // The reason must be shown in full so the user can tell why the command was flagged.
    m_riskLabel = new QLabel(this);
    m_riskLabel->setObjectName(QStringLiteral("riskLabel"));
    m_riskLabel->setWordWrap(true);
    m_riskLabel->setTextFormat(Qt::PlainText);
    m_riskLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    const QString levelText =
        riskLevel <= 0 ? tr("Low") : (riskLevel == 1 ? tr("Medium") : tr("High"));
    const QString riskColor = riskLevel <= 0
                                  ? QStringLiteral("#1b7f3b")
                                  : (riskLevel == 1 ? QStringLiteral("#b26a00")
                                                    : QStringLiteral("#b3261e"));
    m_riskLabel->setText(riskReason.trimmed().isEmpty()
                             ? tr("Risk: %1").arg(levelText)
                             : tr("Risk: %1 — %2").arg(levelText, riskReason.trimmed()));
    m_riskLabel->setStyleSheet(QStringLiteral("color: %1;").arg(riskColor));
    layout->addWidget(m_riskLabel);

    m_purposeLabel = new QLabel(this);
    m_purposeLabel->setObjectName(QStringLiteral("purposeLabel"));
    m_purposeLabel->setWordWrap(true);
    m_purposeLabel->setTextFormat(Qt::PlainText);
    m_purposeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // The model note only helps the user decide; truncate it to about one paragraph so it
    // does not inflate the dialog
    const QString purposeText = purpose.trimmed().left(500);
    if (purposeText.isEmpty()) {
        m_purposeLabel->setVisible(false);
    } else {
        m_purposeLabel->setText(tr("Model note: %1").arg(purposeText));
    }
    layout->addWidget(m_purposeLabel);

    layout->addWidget(new QLabel(tr("Command:"), this));

    m_commandView = new QPlainTextEdit(this);
    m_commandView->setReadOnly(true);
    m_commandView->setPlainText(command);
    // No wrapping: show the command as is, so wrapped line ends cannot confuse argument
    // boundaries; long lines scroll
    m_commandView->setLineWrapMode(QPlainTextEdit::NoWrap);
    // Monospace font: spaces, quotes and backslashes must match the real command line exactly
    m_commandView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    // A read-only text view swallows Tab by default; let it pass focus to the next widget
    // so the keyboard can reach the buttons
    m_commandView->setTabChangesFocus(true);

    // Size is estimated from the command content: width follows the longest line (capped),
    // height follows the line count (capped). Both directions reserve one scrollbar
    // thickness, so the last line is not clipped when a scrollbar appears and a narrower
    // viewport does not trigger the other scrollbar.
    const QFontMetrics metrics(m_commandView->font());
    const int scrollExtent = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    const int frame = 2 * m_commandView->frameWidth();
    const QStringList commandLines = command.split(QLatin1Char('\n'));
    int longestLine = 0;
    for (const QString &line : commandLines)
        longestLine = qMax(longestLine, metrics.horizontalAdvance(line));

    const int neededWidth = longestLine + frame + 3 * scrollExtent;
    m_commandView->setFixedWidth(
        qBound(kMinViewWidth, neededWidth, kMaxViewWidth + scrollExtent));
    const int rows = qBound(1, commandLines.size(), kMaxViewRows);
    m_commandView->setFixedHeight(rows * metrics.lineSpacing() + frame + scrollExtent + 4);
    layout->addWidget(m_commandView);

    auto *hint = new QLabel(tr("The command does not go through a shell and runs with the current user's"
                               " privileges. Check what it does before running it; press Ctrl+Enter to run"
                               " (Enter does not run it)."),
                            this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    // Allow scope: nothing is checked by default; granting means ticking a box while
    // reviewing the command
    m_sessionCheck = new QCheckBox(tr("For this run, the same command in the same directory is allowed automatically"), this);
    m_sessionCheck->setObjectName(QStringLiteral("sessionAllowCheck"));
    // The matching semantics must be stated clearly: git read-only subcommands are allowed
    // per subcommand, so different arguments still match
    m_sessionCheck->setToolTip(
        tr("Allowed automatically only when the program name, all arguments and the working"
           " directory match exactly; git read-only subcommands (status, log, diff, show,"
           " etc.) are allowed by \"subcommand + same project directory\", so different"
           " arguments still match, but options such as --exec-path, --git-dir or --output,"
           " or write subcommands such as commit, merge or push, still require the exact"
           " command. Python scripts inside the project are remembered by \"script path +"
           " file contents\", so other arguments still match, and the script must be"
           " confirmed again after it changes; python -m pytest / -m unittest are"
           " remembered per module, so other test arguments still match. The entries expire"
           " when you switch or close the project."));
    layout->addWidget(m_sessionCheck);

    // Programs that run in-project scripts (make/gradlew/npm/...) may only be allowed per
    // session: the same line can mean something entirely different once the repo changes,
    // so a permanent allow would mean permanent exemption
    const bool scriptHost = CommandAllowList::isScriptHostingProgram(program);
    m_persistCheck = new QCheckBox(tr("Allow permanently (removable from \"Command allow list...\" in the AI menu)"), this);
    m_persistCheck->setObjectName(QStringLiteral("persistAllowCheck"));
    m_persistCheck->setEnabled(!scriptHost);
    m_persistCheck->setToolTip(
        scriptHost ? tr("This program runs scripts or build files from the project, so the same command"
                        " line may behave differently after the repository changes; it can only be"
                        " allowed automatically within this session.")
                   : tr("Saved to the local configuration and valid long-term; it expires automatically"
                        " after 30 days without use. git read-only subcommand entries are allowed per"
                        " subcommand; the actual granularity is visible in \"Command allow list...\"."));
    layout->addWidget(m_persistCheck);

    // The two scopes are mutually exclusive: checking both only obscures which one applies
    connect(m_sessionCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (checked)
            m_persistCheck->setChecked(false);
    });
    connect(m_persistCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (checked)
            m_sessionCheck->setChecked(false);
    });

    auto *buttons = new QDialogButtonBox(this);
    QPushButton *runButton =
        buttons->addButton(tr("Run (Ctrl+Enter)"), QDialogButtonBox::AcceptRole);
    QPushButton *cancelButton =
        buttons->addButton(tr("Cancel (Esc)"), QDialogButtonBox::RejectRole);
    // No default button: Enter neither runs nor cancels in this dialog.
    // Cancel used to be the default button, so a stray Enter rejected the user's plan instead.
    runButton->setDefault(false);
    runButton->setAutoDefault(false);
    cancelButton->setDefault(false);
    cancelButton->setAutoDefault(false);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Focus usually lands on the read-only view and key events never reach the dialog, so
    // install the filter on every child widget to actually intercept Enter
    const QList<QWidget *> children = findChildren<QWidget *>();
    for (QWidget *child : children)
        child->installEventFilter(this);

    // Take the initial size from the real layout needs, so scrollbars do not pop up after
    // the dialog starts out squeezed
    layout->activate();
    resize(layout->sizeHint());

    // Start the timer last: UI construction time should not count toward the guard window
    m_ready.start();
}

void AiCommandDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Once the window is active QDialogButtonBox makes the first Accept button the default,
    // overriding setDefault(false) from the constructor. Clear it again here: only
    // Ctrl+Enter runs.
    const QList<QPushButton *> buttons = findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        button->setDefault(false);
        button->setAutoDefault(false);
    }
}

CommandAllowScope AiCommandDialog::allowScope() const
{
    if (m_persistCheck && m_persistCheck->isEnabled() && m_persistCheck->isChecked())
        return CommandAllowScope::Persistent;
    if (m_sessionCheck && m_sessionCheck->isChecked())
        return CommandAllowScope::Session;
    return CommandAllowScope::Once;
}

bool AiCommandDialog::handleCommandKey(QKeyEvent *event)
{
    const int key = event->key();
    const bool isEnter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (!isEnter && key != Qt::Key_Escape)
        return false;

    // Guard window: a leftover Enter (e.g. the one that sent a prompt in the AI panel) must
    // neither run nor cancel here, since neither is what the user intends right now
    if (!m_ready.hasExpired(kKeyGuardMs))
        return true;

    if (isEnter && event->modifiers().testFlag(Qt::ControlModifier)) {
        accept();
        return true;
    }
    if (isEnter)
        return true; // Enter means nothing here: only Ctrl+Enter runs

    return false; // let QDialog handle Esc (cancel)
}

void AiCommandDialog::keyPressEvent(QKeyEvent *event)
{
    if (handleCommandKey(event)) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

bool AiCommandDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress && handleCommandKey(static_cast<QKeyEvent *>(event))) {
        event->accept();
        return true;
    }
    return QDialog::eventFilter(watched, event);
}
