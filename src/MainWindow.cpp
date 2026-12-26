// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "MainWindow.h"

#include "MainWindowSupport.h"

#include "ClangIndex.h"
#include "AiController.h"
#include "AiPanel.h"
#include "AiSettingsController.h"
#include "BuildProbe.h"
#include "AiCommandDialog.h"
#include "CommandAllowListDialog.h"
#include "AiEditDialog.h"
#include "AiHistoryDialog.h"
#include "AiHttpSettingsDialog.h"
#include "AiSettingsDialog.h"
#include "CodeEditor.h"
#include "ContextPolicy.h"
#include "EditProposal.h"
#include "FlowToolBar.h"
#include "HexEditor.h"
#include "ImageViewer.h"
#include "LspManager.h"
#include "MemberCompletion.h"
#include "SafeFileWriter.h"
#include "RunStore.h"
#include "SessionStore.h"
#include "TextFileCodec.h"
#include "TlsPinChangeDialog.h"
#include "TlsPolicy.h"
#include "TlsTrustDialog.h"

#include <QAbstractScrollArea>
#include <QAbstractTableModel>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFont>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLibraryInfo>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSet>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QStatusBar>
#include <QStringListModel>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolBar>
#include <QTranslator>
#include <QTreeView>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

Q_LOGGING_CATEGORY(lcMainWindow, "handhammer.ui.mainwindow")

// Max source files allowed in one "添加索引" run; beyond this it is refused so a wrong large-folder
// selection cannot occupy the app for a long time

// The left file tree and right panel use a font slightly smaller than body text to ease list crowding
static QFont smallerUiFont(const QFont &base, qreal delta = 1.0)
{
    QFont font = base;
    if (font.pointSizeF() > 0)
        font.setPointSizeF(qMax(6.0, font.pointSizeF() - delta));
    else if (font.pixelSize() > 0)
        font.setPixelSize(qMax(9, font.pixelSize() - 1));
    return font;
}

// Qt 6.4 deprecated addAction(text, receiver, slot, shortcut) with a shortcut and moved the
// shortcut to the second argument; wrap it here to keep source compatibility with Qt 6.2/6.3 and 6.4+.
// The receiver is spelled through FunctionPointer so Qt 6.4's template can deduce the object type:
// passing a plain "const QObject *" only compiles on newer Qt, which accept a context object.
template <typename Slot>
static QAction *addMenuAction(QMenu *menu, const QString &text, const QKeySequence &shortcut,
                              const typename QtPrivate::FunctionPointer<Slot>::Object *context,
                              Slot slot)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
    return menu->addAction(text, shortcut, context, slot);
#else
    return menu->addAction(text, context, slot, shortcut);
#endif
}

// File list filter: supports wildcards like *.java / src/*.h and still accepts plain substring matching
class FileFilterProxyModel : public QSortFilterProxyModel
{
public:
    explicit FileFilterProxyModel(QObject *parent = nullptr)
        : QSortFilterProxyModel(parent)
    {
        setFilterCaseSensitivity(Qt::CaseInsensitive);
    }

    void setPattern(const QString &pattern)
    {
        // Since Qt 6.9 invalidateFilter() is replaced by begin/endFilterChange()
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        beginFilterChange();
#endif
        m_pattern = pattern.trimmed();
        m_wildcard = m_pattern.contains(QLatin1Char('*')) || m_pattern.contains(QLatin1Char('?'));
        if (m_wildcard) {
            // wildcardToRegularExpression does not anchor on some Qt versions, so force a whole-string match
            const QString rx = QStringLiteral("\\A(?:%1)\\z")
                                   .arg(QRegularExpression::wildcardToRegularExpression(m_pattern));
            m_regex = QRegularExpression(rx, QRegularExpression::CaseInsensitiveOption);
        } else {
            m_regex = QRegularExpression();
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        endFilterChange();
#else
        invalidateFilter();
#endif
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        if (m_pattern.isEmpty())
            return true;

        const QModelIndex index =
            sourceModel()->index(sourceRow, filterKeyColumn(), sourceParent);
        const QString text = sourceModel()->data(index).toString();
        if (text.isEmpty())
            return false;

        // Both the relative path and the file name take part, so src/*.java and *.java both match
        const QString name = QFileInfo(text).fileName();
        if (m_wildcard)
            return m_regex.match(text).hasMatch() || m_regex.match(name).hasMatch();
        return text.contains(m_pattern, Qt::CaseInsensitive)
            || name.contains(m_pattern, Qt::CaseInsensitive);
    }

private:
    QString m_pattern;
    bool m_wildcard = false;
    QRegularExpression m_regex;
};

// KeywordModel holds no data, only the address of m_keywords. Member variables die before QWidget
// children, yet during window destruction views still ask the model for header/cell data
// (recomputing column widths), and m_keywords is already freed, so reading it would crash.
// The destructor detaches the views from the model first to avoid dangling access.
MainWindow::~MainWindow()
{
    // Read-only probes must not be killed when QProcess is destroyed (traecli spawns lsb_release -a
    // at startup, and killing the parent first breaks its pipe and pops a crash dialog); detach them
    // and let them finish on their own.
    detachProbeProcess(m_loginCheckProcess);
    m_loginCheckProcess = nullptr;
    detachProbeProcess(m_traecliModelsProcess);
    m_traecliModelsProcess = nullptr;
    if (m_keywordView)
        m_keywordView->setModel(nullptr);
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    // Install the translator first so the UI text built below in the current language is correct
    m_translator = new QTranslator(this);
    m_qtTranslator = new QTranslator(this);
    m_language = currentLanguageFromSettings();
    installTranslators(m_language);

    setWindowTitle(QStringLiteral("HandHammer"));
    resize(1720, 940);

    m_statusLabel = new QLabel(this);
    m_indexDirLabel = new QLabel(this);
    m_indexDirLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_indexFreshLabel = new QLabel(this);
    m_indexFreshLabel->setVisible(false);
    m_indexProgress = new QProgressBar(this);

    // Left: directory file tree
    m_projectTree = new QTreeWidget(this);
    // Header hidden: it would repeat the dock title "目录"
    m_projectTree->setHeaderHidden(true);
    // Uniform row height: otherwise sizeHint is queried per row, which visibly slows scrolling and
    // selection in large directories
    m_projectTree->setUniformRowHeights(true);
    m_projectTree->setFont(smallerUiFont(m_projectTree->font()));
    m_projectDock = new QDockWidget(tr("Directory"), this);
    m_projectDock->setWidget(m_projectTree);
    addDockWidget(Qt::LeftDockWidgetArea, m_projectDock);
    connect(m_projectTree, &QTreeWidget::itemDoubleClicked, this, &MainWindow::openFile);
    // Keep the tree in sync with disk on expand/collapse: watch only expanded directories, so a big
    // project does not exhaust the inotify quota
    connect(m_projectTree, &QTreeWidget::itemExpanded, this, &MainWindow::onTreeItemExpanded);
    connect(m_projectTree, &QTreeWidget::itemCollapsed, this, &MainWindow::onTreeItemCollapsed);
    // Context menu: "添加索引" for the selected directory
    m_projectTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_projectTree, &QTreeWidget::customContextMenuRequested, this,
            &MainWindow::showTreeContextMenu);

    // Center: the editable code area
    m_tabs = new QTabWidget(this);
    // Custom close button: shown only on the current tab, light gray normally, red on hover
    m_tabs->setTabsClosable(false);
    m_tabs->setMovable(true);
    setCentralWidget(m_tabs);
    // Tab bar context menu: close / close others / close to the right / close all
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QTabBar::customContextMenuRequested, this,
            &MainWindow::showTabContextMenu);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int index) {
        closeTabAt(index);
    });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        updateTabCloseButtons();
        refreshCurrentFileSymbols();
        updateFormatActionState();
        updateFileActionsState();
        updateToolbarState();
        updateIndexActionState();
        updateAiActionsState(); // "附带选中代码/当前文件" follows the current tab
    });
    // Close current tab: "文件" menu item + Ctrl+W, reusing the close logic above (including the unsaved-changes prompt)
    m_closeFileAction = new QAction(tr("Close File"), this);
    m_closeFileAction->setShortcut(QKeySequence::Close);
    m_closeFileAction->setShortcutContext(Qt::WindowShortcut);
    connect(m_closeFileAction, &QAction::triggered, this, [this]() {
        const int index = m_tabs->currentIndex();
        if (index >= 0)
            emit m_tabs->tabCloseRequested(index);
    });
    addAction(m_closeFileAction);

    // Right: keyword list + symbols of the current file
    m_sideTabs = new QTabWidget(this);

    m_keywordFilter = new QLineEdit(m_sideTabs);
    m_keywordFilter->setPlaceholderText(tr("Filter symbols (by name)"));
    m_keywordFilter->setClearButtonEnabled(true);

    m_keywordModel = new KeywordModel(&m_keywords, this);
    m_keywordProxy = new QSortFilterProxyModel(this);
    m_keywordProxy->setSourceModel(m_keywordModel);
    m_keywordProxy->setFilterKeyColumn(0);
    m_keywordProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);

    m_keywordView = new QTreeView(m_sideTabs);
    m_keywordView->setModel(m_keywordProxy);
    m_keywordView->setRootIsDecorated(false);
    m_keywordView->setUniformRowHeights(true);
    m_keywordView->setAlternatingRowColors(true);
    m_keywordView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_keywordView->header()->setStretchLastSection(false);
    m_keywordView->header()->resizeSection(0, 200);
    m_keywordView->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_keywordView->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_keywordView->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    auto *keywordPane = new QWidget(m_sideTabs);
    auto *keywordLayout = new QVBoxLayout(keywordPane);
    keywordLayout->setContentsMargins(4, 4, 4, 4);
    keywordLayout->setSpacing(4);
    keywordLayout->addWidget(m_keywordFilter);
    keywordLayout->addWidget(m_keywordView);

    // File list: the filter box on top matches file names; double-click opens the file
    m_fileFilter = new QLineEdit(m_sideTabs);
    m_fileFilter->setPlaceholderText(tr("Filter file names (e.g. *.java)"));
    m_fileFilter->setClearButtonEnabled(true);

    m_fileModel = new QStringListModel(this);
    auto *fileProxy = new FileFilterProxyModel(this);
    m_fileProxy = fileProxy;
    m_fileProxy->setSourceModel(m_fileModel);

    m_fileView = new QListView(m_sideTabs);
    m_fileView->setModel(m_fileProxy);
    m_fileView->setUniformItemSizes(true);
    m_fileView->setAlternatingRowColors(true);
    m_fileView->setEditTriggers(QAbstractItemView::NoEditTriggers);

    auto *filePane = new QWidget(m_sideTabs);
    auto *fileLayout = new QVBoxLayout(filePane);
    fileLayout->setContentsMargins(4, 4, 4, 4);
    fileLayout->setSpacing(4);
    fileLayout->addWidget(m_fileFilter);
    fileLayout->addWidget(m_fileView);

    // Current file symbols: name first, then type and line; the top filter box filters by name
    m_symbolFilter = new QLineEdit(m_sideTabs);
    m_symbolFilter->setPlaceholderText(tr("Filter symbols (by name)"));
    m_symbolFilter->setClearButtonEnabled(true);

    m_symbolTree = new QTreeWidget(m_sideTabs);
    m_symbolTree->setColumnCount(3);
    m_symbolTree->setHeaderLabels(
        {tr("Name"), tr("Type"), tr("Line")});
    m_symbolTree->setRootIsDecorated(false);

    auto *symbolPane = new QWidget(m_sideTabs);
    auto *symbolLayout = new QVBoxLayout(symbolPane);
    symbolLayout->setContentsMargins(4, 4, 4, 4);
    symbolLayout->setSpacing(4);
    symbolLayout->addWidget(m_symbolFilter);
    symbolLayout->addWidget(m_symbolTree);

    // Search results: hit lines from "搜索调用者"
    m_searchTree = new QTreeWidget(m_sideTabs);
    m_searchTree->setColumnCount(3);
    m_searchTree->setHeaderLabels(
        {tr("Files"), tr("Line"), tr("Content")});
    m_searchTree->setRootIsDecorated(false);
    m_searchTree->setAlternatingRowColors(true);

    m_sideTabs->addTab(keywordPane, tr("Symbols"));
    m_sideTabs->addTab(filePane, tr("Files", "file list tab"));
    m_sideTabs->addTab(symbolPane, tr("Current File Symbols"));
    m_sideTabs->addTab(m_searchTree, tr("Search Results"));

    // AI assistant: the panel is UI only; AiController owns the backend lifecycle and switching
    m_aiController = new AiController(this);
    m_externalProvider = m_aiController->externalProvider();
    m_externalProvider->setConfig(loadAiConfig());
    m_httpProvider = m_aiController->httpProvider();
    // The main window owns the command allow list: persistent entries are reloaded per project on project switch
    m_httpProvider->setCommandAllowList(&m_commandAllowList);
    // Fingerprints learned on first connect (or confirmed by the user) are written back to the profile;
    // afterwards the same host must stay consistent
    connect(m_httpProvider, &OpenAiCompatProvider::tlsPinLearned, this,
            [this](const QString &host, const QString &pinSha256,
                   const QSslCertificate &certificate) {
        const QString activeBase = m_httpProvider->config().baseUrl.trimmed();
        QVector<AiModelProfile> profiles = m_aiModels.profiles();
        bool changed = false;
        for (int i = 0; i < profiles.size(); ++i) {
            if (profiles.at(i).baseUrl.trimmed() != activeBase)
                continue;
            const QStringList pins = TlsPolicy::appendPin(profiles.at(i).tlsPins, pinSha256);
            if (profiles.at(i).tlsPinHost == host && pins == profiles.at(i).tlsPins)
                continue;
            profiles[i].tlsPinHost = host;
            profiles[i].tlsPins = pins;
            profiles[i].tlsPinIssuer = TlsPolicy::certificateIssuer(certificate);
            profiles[i].tlsPinSubject = TlsPolicy::certificateSubject(certificate);
            profiles[i].tlsPinValidity = TlsPolicy::certificateValidity(certificate);
            changed = true;
        }
        if (changed) {
            m_aiModels.setProfiles(profiles, m_aiModels.currentIndex());
            m_aiModels.save();
        }
    });
    // A fingerprint mismatch is a high-priority alert: the request was already aborted before the body was sent.
    // The dialog only informs; the diff and update live in a second dialog, and updating requires a checked confirmation.
    connect(m_httpProvider, &OpenAiCompatProvider::tlsPinMismatch, this,
            [this](const QString &host, const QStringList &expectedPins,
                   const QString &actualPin, const QSslCertificate &certificate) {
        QMessageBox box(QMessageBox::Critical, tr("TLS certificate fingerprint changed"),
                        tr("The public key fingerprint of the certificate presented in the TLS handshake"
                           " with %1 does not match the saved value; the request was aborted before the API"
                           " key and source code were sent.\n\nThis may be a server-certificate renewal or a"
                           " CDN node switch, but it may also mean the connection is being replaced by an"
                           " intermediate gateway. Assess the risk before deciding whether to update the"
                           " fingerprint.")
                            .arg(host),
                        QMessageBox::NoButton, this);
        QPushButton *detail = box.addButton(tr("Review differences and decide…"), QMessageBox::ActionRole);
        QPushButton *dismiss = box.addButton(tr("Abort (recommended)"), QMessageBox::AcceptRole);
        box.setDefaultButton(dismiss);
        box.setEscapeButton(dismiss);
        box.exec();
        if (box.clickedButton() != detail) {
            m_httpProvider->resolveTlsPinUpdate(false);
            return;
        }

        const QString activeBase = m_httpProvider->config().baseUrl.trimmed();
        QVector<AiModelProfile> profiles = m_aiModels.profiles();
        int profileIndex = -1;
        for (int i = 0; i < profiles.size(); ++i) {
            if (profiles.at(i).baseUrl.trimmed() == activeBase) {
                profileIndex = i;
                break;
            }
        }

        const AiModelProfile stored = profileIndex >= 0 ? profiles.at(profileIndex)
                                                        : AiModelProfile();
        TlsPinChangeDialog dialog(host, expectedPins, stored.tlsPinIssuer,
                                  stored.tlsPinSubject, stored.tlsPinValidity, certificate, this);
        if (dialog.exec() != QDialog::Accepted || !dialog.updateRequested()) {
            m_httpProvider->resolveTlsPinUpdate(false);
            return;
        }

        qCWarning(lcTls) << "event=pin_update phase=chat host=" << host
                         << "old=" << expectedPins << "new=" << actualPin;
        // Once accepted, the provider appends the pin, logs it, and resends the aborted request;
        // persistence is handled by the tlsPinLearned handler above.
        m_httpProvider->resolveTlsPinUpdate(true);
        QMessageBox::information(
            this, tr("Certificate fingerprint updated"),
            tr("Saved the fingerprint of this certificate; retrying the request."));
    }, Qt::QueuedConnection);
    // First connect shows the issuer and full public-key fingerprint; the request is sent and the pin
    // recorded only after the user confirms
    connect(m_httpProvider, &OpenAiCompatProvider::tlsTrustRequired, this,
            [this](const QString &host, const QSslCertificate &certificate) {
        TlsTrustDialog dialog(host, certificate, this);
        m_httpProvider->resolveTlsTrust(dialog.exec() == QDialog::Accepted);
    }, Qt::QueuedConnection);
    // The model asks to run a local command: show the full command, working directory, risk level, and
    // the model's explanation, and let the user confirm each one.
    // Low-risk read-only commands were auto-approved by the backend, so only medium/high risk arrive here.
    // Commands can be long (multi-line scripts or huge arguments), so a scrollable read-only text box shows them in full.
    connect(m_httpProvider, &OpenAiCompatProvider::commandApprovalRequested, this,
            [this](const QString &command, const QString &workingDir, const QString &program,
                   int riskLevel, const QString &riskReason, const QString &purpose) {
        AiCommandDialog dialog(command, workingDir, program, this, riskLevel, riskReason, purpose);
        const bool accepted = dialog.exec() == QDialog::Accepted;
        // The allow scope travels back with the confirmation: after ticking "本次运行 / 永久" the backend
        // records it, so the next command with the same "program + arguments + working directory" does not prompt
        m_httpProvider->resolveCommand(accepted, accepted ? dialog.allowScope()
                                                          : CommandAllowScope::Once);
    }, Qt::QueuedConnection);
    // The model asks to write this turn's stashed edits to disk now (commit_edits): after confirmation
    // AiController writes them and the result goes back to the model, so run_build / run_tests can
    // compile the new code within the same answer.
    connect(m_httpProvider, &OpenAiCompatProvider::commitApprovalRequested, this,
            [this](const QVector<EditProposal> &edits, const QString &summary,
                   const QString &reason) {
        // The request may already be canceled while the dialog is queued: then give up without writing or replying
        if (!m_httpProvider->hasPendingCommit())
            return;

        QString text = tr("The AI asks to apply the changes staged in this turn:\n\n%1").arg(summary);
        const QString trimmedReason = reason.trimmed();
        if (!trimmedReason.isEmpty())
            text += tr("\n\nModel note: %1").arg(trimmedReason);
        text += tr("\n\nOnce confirmed, the changes are written to disk immediately and the AI can"
                   " keep building or testing within the same answer.");
        QMessageBox box(QMessageBox::Question, tr("Apply AI changes"), text,
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setDefaultButton(QMessageBox::No);
        if (box.exec() != QMessageBox::Yes) {
            m_httpProvider->resolveCommit(false,
                                          QStringLiteral("user declined to apply staged edits"));
            return;
        }

        QString error;
        int addedLines = 0;
        int removedLines = 0;
        const bool ok = m_aiController->applyEditsSync(edits, &error, &addedLines, &removedLines);
        m_httpProvider->resolveCommit(ok, ok ? QString() : error, addedLines, removedLines);
    }, Qt::QueuedConnection);
    // Tool rounds / input token budget exhausted: the user decides whether to add budget and continue, or wrap up now.
    connect(m_httpProvider, &OpenAiCompatProvider::budgetApprovalRequested, this,
            [this](const QString &reason, int round, qint64 promptTokens,
                   int extensionsUsed, int maxExtensions) {
        QString text = tr("This answer has reached its call budget: %1.\n\n").arg(reason);
        text += tr("%1 rounds of tool calls have been made, with %2 input tokens in total.\n\n")
                    .arg(round)
                    .arg(promptTokens);
        const int remaining = qMax(0, maxExtensions - extensionsUsed);
        if (maxExtensions > 0 && remaining > 0) {
            text += tr("Budget extensions: %1/%2 used, %3 remaining.\n\n")
                        .arg(extensionsUsed)
                        .arg(maxExtensions)
                        .arg(remaining);
        } else if (maxExtensions > 0) {
            text += tr("The recommended number of budget extensions (%1) has been exceeded. Continuing"
                       " will still extend the budget, but the cost will rise noticeably; the decision"
                       " is yours.\n\n")
                        .arg(maxExtensions);
        }
        text += tr("\"Continue\" adds budget and keeps going; \"Stop and summarize\" makes the model"
                   " wrap up with the results it already has.");
        QMessageBox box(QMessageBox::Question, tr("The AI call budget has been reached"), text,
                        QMessageBox::Yes | QMessageBox::No, this);
        box.button(QMessageBox::Yes)->setText(remaining > 0 ? tr("Continue")
                                                            : tr("Continue (beyond recommended extensions)"));
        box.button(QMessageBox::No)->setText(tr("Stop and summarize"));
        box.setDefaultButton(QMessageBox::No);
        m_httpProvider->resolveBudget(box.exec() == QMessageBox::Yes);
    }, Qt::QueuedConnection);
    // Context overflow means the configured window is larger than the server's: offer one confirmable fix
    connect(m_httpProvider, &OpenAiCompatProvider::contextOverflow, this,
            &MainWindow::handleAiContextOverflow, Qt::QueuedConnection);
    m_aiModels.load();
    applyAiModel(m_aiModels.currentIndex());
    m_aiPanel = new AiPanel(m_sideTabs);
    // The AI panel is pinned leftmost: it is the main entry point, and the other panels keep their relative order
    m_sideTabs->insertTab(0, m_aiPanel, tr("AI Assistant"));

    // The right panel uses a slightly smaller font throughout, so tab text shrinks along with the lists
    const QFont sideFont = smallerUiFont(m_sideTabs->font());
    m_sideTabs->setFont(sideFont);
    for (QWidget *widget : m_sideTabs->findChildren<QWidget *>())
        widget->setFont(sideFont);

    // The dock title stays neutral; the internal tabs (keywords/files/...) carry the categories, so no name repeats
    m_sideDock = new QDockWidget(tr("Panels"), this);
    m_sideDock->setWidget(m_sideTabs);
    addDockWidget(Qt::RightDockWidgetArea, m_sideDock);

    // Give both side panels a sensible initial width so a keyword's file and line stay visible
    resizeDocks({m_projectDock}, {kDefaultProjectDockWidth}, Qt::Horizontal);
    resizeDocks({m_sideDock}, {kDefaultSideDockWidth}, Qt::Horizontal);

    // Restores the panel tab left selected last time (AI assistant/keywords/files/current file symbols/
    // search results), falling back to keywords when out of range.
    // Old settings stored indices from the old order with the AI panel last: migrate once and write a
    // marker so it does not rotate on every launch.
    int savedPanel = QSettings().value(QStringLiteral("ui/sidePanel"), 0).toInt();
    if (QSettings().value(QStringLiteral("ui/sidePanelOrder"), 1).toInt() < 2) {
        // Old order symbols(0) files(1) current file symbols(2) search results(3) AI(4) -> new order shifts all by one, AI becomes 0
        savedPanel = (savedPanel == 4) ? 0 : savedPanel + 1;
        QSettings().setValue(QStringLiteral("ui/sidePanel"), savedPanel);
        QSettings().setValue(QStringLiteral("ui/sidePanelOrder"), 2);
    }
    if (savedPanel >= 0 && savedPanel < m_sideTabs->count())
        m_sideTabs->setCurrentIndex(savedPanel);
    // Persist on user tab changes only; programmatic switches from showSearchResults are masked with
    // m_suppressPanelPersist, so "jump to search results after a search" does not override the panel
    // the user picked manually
    connect(m_sideTabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (!m_suppressPanelPersist)
            QSettings().setValue(QStringLiteral("ui/sidePanel"), index);
    });

    connect(m_keywordFilter, &QLineEdit::textChanged, this,
            [this](const QString &text) { m_keywordProxy->setFilterFixedString(text); });
    connect(m_keywordView, &QTreeView::doubleClicked, this, &MainWindow::openKeyword);
    connect(m_symbolTree, &QTreeWidget::itemDoubleClicked, this, &MainWindow::openSymbol);
    connect(m_symbolFilter, &QLineEdit::textChanged, this,
            [this](const QString &) { applySymbolFilter(); });
    // Filter as you type; Enter triggers it too (typing *.java shows results immediately)
    auto applyFileFilter = [this](const QString &text) {
        static_cast<FileFilterProxyModel *>(m_fileProxy)->setPattern(text);
    };
    connect(m_fileFilter, &QLineEdit::textChanged, this, applyFileFilter);
    connect(m_fileFilter, &QLineEdit::returnPressed, this,
            [this]() { m_fileFilter->clearFocus(); });
    connect(m_fileView, &QListView::doubleClicked, this, &MainWindow::openFileFromList);
    connect(m_searchTree, &QTreeWidget::itemDoubleClicked, this, &MainWindow::openSearchResult);

    // Menus
    m_fileMenu = menuBar()->addMenu(tr("&File"));
    m_openDirAction = addMenuAction(m_fileMenu, tr("Open Directory..."), QKeySequence::Open, this,
                                    &MainWindow::openDirectory);
    m_recentMenu = m_fileMenu->addMenu(tr("Recent Directories"));
    // Menu items show only the directory name so the full path appears on hover; QMenu hides action tooltips by default
    m_recentMenu->setToolTipsVisible(true);
    m_openFileAction = addMenuAction(m_fileMenu, tr("Open File..."),
                                     QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O), this,
                                     &MainWindow::openFileDialog);
    m_closeDirAction = addMenuAction(m_fileMenu, tr("Close Directory"),
                                     QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W), this,
                                     &MainWindow::closeDirectory);
    m_saveAction = addMenuAction(m_fileMenu, tr("Save File"), QKeySequence::Save, this,
                                 &MainWindow::saveCurrentFile);
    m_fileMenu->addAction(m_closeFileAction);
    m_fileMenu->addSeparator();
    m_quitAction = addMenuAction(m_fileMenu, tr("Exit"), QKeySequence::Quit, this,
                                 &QWidget::close);
    rebuildRecentMenu();

    m_indexMenu = menuBar()->addMenu(tr("&Index"));
    m_reindexAction = addMenuAction(m_indexMenu, tr("Reindex Current File"),
                                    QKeySequence(Qt::CTRL | Qt::Key_F5), this,
                                    &MainWindow::indexCurrentFile);
    m_rebuildIndexAction = addMenuAction(m_indexMenu, tr("Rebuild Index"),
                                         QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), this,
                                         &MainWindow::startIndexing);

    // Language menu: switch between Chinese/English/Spanish/Portuguese live
    m_languageMenu = menuBar()->addMenu(tr("&Language"));
    auto *langGroup = new QActionGroup(this);
    langGroup->setExclusive(true);
    m_langZhAction = m_languageMenu->addAction(tr("Simplified Chinese"));
    m_langZhAction->setCheckable(true);
    m_langEnAction = m_languageMenu->addAction(tr("English"));
    m_langEnAction->setCheckable(true);
    m_langEsAction = m_languageMenu->addAction(tr("Español"));
    m_langEsAction->setCheckable(true);
    m_langPtAction = m_languageMenu->addAction(tr("Português"));
    m_langPtAction->setCheckable(true);
    langGroup->addAction(m_langZhAction);
    langGroup->addAction(m_langEnAction);
    langGroup->addAction(m_langEsAction);
    langGroup->addAction(m_langPtAction);
    m_langZhAction->setChecked(m_language == QLatin1String("cn"));
    m_langEnAction->setChecked(m_language == QLatin1String("en"));
    m_langEsAction->setChecked(m_language == QLatin1String("es"));
    m_langPtAction->setChecked(m_language == QLatin1String("pt"));
    connect(m_langZhAction, &QAction::triggered, this,
            [this]() { applyLanguage(QStringLiteral("cn")); });
    connect(m_langEnAction, &QAction::triggered, this,
            [this]() { applyLanguage(QStringLiteral("en")); });
    connect(m_langEsAction, &QAction::triggered, this,
            [this]() { applyLanguage(QStringLiteral("es")); });
    connect(m_langPtAction, &QAction::triggered, this,
            [this]() { applyLanguage(QStringLiteral("pt")); });

    // AI menu: jump to the AI assistant / ask about the selected code / configure external commands
    m_aiMenu = menuBar()->addMenu(tr("AI(&A)"));
    m_aiPanelAction = m_aiMenu->addAction(tr("AI Assistant"), this, &MainWindow::showAiPanel);
    m_aiExplainAction =
        m_aiMenu->addAction(tr("Explain selected code"), this, &MainWindow::explainSelectionWithAi);
    m_aiMenu->addSeparator();
    m_aiHistoryAction = m_aiMenu->addAction(tr("Edit history..."), this, &MainWindow::showAiHistory);
    // Project-level command templates: rebuilt from <root>/.handhammer/commands/*.md once a project is open
    m_aiCommandMenu = m_aiMenu->addMenu(tr("Custom commands"));
    refreshAiCommandMenu(); // Show a placeholder note while no project is open
    // Workspace-level checkpoints: one is created before each AI request; this lists them newest first
    // and supports one-click rollback
    m_workspaceCheckpointAction =
        m_aiMenu->addAction(tr("Roll back to checkpoint..."), this, &MainWindow::showWorkspaceCheckpoints);
    // Timed-out or interrupted runs are persisted as suspended: they are listed by time here and can be resumed
    m_aiResumeAction =
        m_aiMenu->addAction(tr("Resume unfinished run..."), this, &MainWindow::showResumeRuns);
    // The selection can change at any moment, so refresh again right before the menu pops up instead of
    // connecting a selection signal to every editor
    connect(m_aiMenu, &QMenu::aboutToShow, this, &MainWindow::updateAiActionsState);
    m_aiSettingsAction = m_aiMenu->addAction(tr("AI Settings..."), this, &MainWindow::showAiSettings);
    m_aiHttpSettingsAction =
        m_aiMenu->addAction(tr("AI Model Settings..."), this,
                            &MainWindow::showAiHttpSettings);
    // After ticking "永久放行" the user must be able to review and revoke it here, otherwise the only way out is editing JSON
    m_aiCommandAllowListAction =
        m_aiMenu->addAction(tr("Command allow list..."), this, &MainWindow::showCommandAllowList);
    // The most common step after editing code: probe the build directory, compile, and run tests, with output in view
    m_aiMenu->addSeparator();
    m_verifyAction = m_aiMenu->addAction(tr("Verify changes (build / test)"), this,
                                         &MainWindow::runVerification);

    // Backend switch: each backend keeps its own config; this only decides which one is active
    QMenu *backendMenu = m_aiMenu->addMenu(tr("AI backend"));
    m_aiBackendMenu = backendMenu;
    auto *backendGroup = new QActionGroup(this);
    backendGroup->setExclusive(true);
    m_aiBackendExternalAction = backendMenu->addAction(tr("External command"));
    m_aiBackendExternalAction->setCheckable(true);
    m_aiBackendHttpAction = backendMenu->addAction(tr("OpenAI-compatible API"));
    m_aiBackendHttpAction->setCheckable(true);
    backendGroup->addAction(m_aiBackendExternalAction);
    backendGroup->addAction(m_aiBackendHttpAction);
    connect(m_aiBackendExternalAction, &QAction::triggered, this, [this]() {
        if (!confirmAiSourceSwitch(aiSourceLabelForExternal(QString()))) {
            applyAiBackend(); // Canceled: restore the menu check to the backend actually in effect
            return;
        }
        switchAiBackend(QStringLiteral("external"));
    });
    connect(m_aiBackendHttpAction, &QAction::triggered, this, [this]() {
        if (!confirmAiSourceSwitch(aiSourceLabelForProfile(m_aiModels.currentIndex(), QString()))) {
            applyAiBackend();
            return;
        }
        switchAiBackend(QStringLiteral("openai"));
    });

    // Both backends are wired to signals: only one runs at a time, and whichever runs posts the messages
    for (AiProvider *provider : {static_cast<AiProvider *>(m_externalProvider),
                                 static_cast<AiProvider *>(m_httpProvider)}) {
        connect(provider, &AiProvider::chunk, m_aiPanel, &AiPanel::appendChunk);
        connect(provider, &AiProvider::streamReset, m_aiPanel, &AiPanel::discardTrailing);
        connect(provider, &AiProvider::notice, m_aiPanel,
                qOverload<const QString &>(&AiPanel::appendNotice));
        connect(provider, &AiProvider::status, m_aiPanel, &AiPanel::setBusyStatus);
        connect(provider, &AiProvider::toolEvent, m_aiPanel, &AiPanel::appendToolEvent);
        // When the previous round was force-wrapped because the budget ran out, carry the final budget into
        // the next round so the same task does not restart from the initial budget
        connect(provider, &AiProvider::budgetExhausted, m_aiPanel,
                &AiPanel::noteBudgetExhausted);
        // Periodic incremental reports from traecli while running: silently update session totals
        // and task linkage without extra notices; the final usage carries the whole-segment total,
        // and accounting subtracts the increments already counted here to avoid double counting.
        connect(provider, &AiProvider::usageProgress, this,
                [this, provider](int promptTokens, int completionTokens, int cachedTokens) {
                    if (promptTokens <= 0 && completionTokens <= 0)
                        return;
                    m_usageProgressPrompt += qMax(0, promptTokens);
                    m_usageProgressCompletion += qMax(0, completionTokens);
                    m_usageProgressCached += qMax(0, cachedTokens);
                    const AiModelProfile profile = m_aiModels.current();
                    const double priceIn = profile.priceInPerMTokFor(profile.model);
                    const double priceOut = profile.priceOutPerMTokFor(profile.model);
                    double cost = -1.0;
                    if (priceIn > 0 || priceOut > 0) {
                        cost = promptTokens / 1e6 * priceIn
                            + completionTokens / 1e6 * priceOut;
                    }
                    m_aiPanel->recordUsage(promptTokens, completionTokens, cost,
                                           cachedTokens, provider->id());
                    if (auto *ext = qobject_cast<ExternalCommandProvider *>(provider);
                        ext && !ext->currentTaskId().isEmpty())
                        m_aiPanel->setCurrentTaskId(ext->currentTaskId());
                });
        // Usage stats: tokens come from the server usage chunk; tool calls/rounds/duration are counted locally by AgentLoop
        connect(provider, &AiProvider::usage, this,
                [this, provider](int promptTokens, int completionTokens, int totalTokens,
                                 int toolCalls, qint64 activeMs, qint64 wallMs, int rounds) {
                    const int progressPrompt = m_usageProgressPrompt;
                    const int progressCompletion = m_usageProgressCompletion;
                    const int progressCached = m_usageProgressCached;
                    m_usageProgressPrompt = 0;
                    m_usageProgressCompletion = 0;
                    m_usageProgressCached = 0;
                    QString tokens;
                    if (totalTokens > 0)
                        tokens = tr("tokens %1 (input %2 / output %3)")
                                     .arg(totalTokens)
                                     .arg(promptTokens)
                                     .arg(completionTokens);
                    else
                        tokens = tr("tokens not reported");
                    QString text = tr("This turn: %1 · %2 tool calls").arg(tokens).arg(toolCalls);
                    if (rounds > 0) {
                        text += tr(" · %1 rounds").arg(rounds);
                        if (promptTokens > 0)
                            text += tr("(average input per round %1)").arg(promptTokens / rounds);
                    }
                    // Active time excludes waiting for confirmations; flag it when the gap is large, so a
                    // confirmation dialog left open overnight is not counted as the model running that long.
                    if (activeMs >= 0)
                        text += tr(" · %1 s active").arg(activeMs / 1000.0, 0, 'f', 1);
                    if (wallMs > activeMs + 5000)
                        text += tr(" · including %1 s waiting for confirmations")
                                    .arg((wallMs - activeMs) / 1000.0, 0, 'f', 1);
                    // Cache hits are read per backend: the built-in loop takes the live total of the current
                    // run (the run snapshot is not on disk yet when usage arrives), traecli comes from rollout
                    int cachedTokens = 0;
                    if (auto *http = qobject_cast<OpenAiCompatProvider *>(provider))
                        cachedTokens = http->lastCachedTokens();
                    else if (auto *ext = qobject_cast<ExternalCommandProvider *>(provider))
                        cachedTokens = ext->lastCachedTokens();
                    if (cachedTokens > 0 && promptTokens > 0) {
                        text += tr(" · Cache hits %1 (%2%)")
                                    .arg(cachedTokens)
                                    .arg(100.0 * cachedTokens / promptTokens, 0, 'f', 1);
                    }
                    // Estimate cost from the current model's configured price; when no price is set cost stays
                    // -1, so no amount is shown and the session total is marked "部分未知"
                    const AiModelProfile profile = m_aiModels.current();
                    const double priceIn = profile.priceInPerMTokFor(profile.model);
                    const double priceOut = profile.priceOutPerMTokFor(profile.model);
                    double cost = -1.0;
                    if (totalTokens > 0 && (priceIn > 0 || priceOut > 0)) {
                        cost = promptTokens / 1e6 * priceIn
                            + completionTokens / 1e6 * priceOut;
                        text += tr(" · Estimated cost ¥%1").arg(cost, 0, 'f', 4);
                    }
                    if (totalTokens > 0) {
                        // Tokens already counted incrementally while running are not added again;
                        // this round and the session total share one notice.
                        const int newPrompt = qMax(0, promptTokens - progressPrompt);
                        const int newCompletion = qMax(0, completionTokens - progressCompletion);
                        const int newCached = qMax(0, cachedTokens - progressCached);
                        const int newTotal = newPrompt + newCompletion;
                        // With uncounted tokens left but no price configured pass -1, so the session
                        // total stays "partially unknown"
                        double newCost = newTotal > 0 ? -1.0 : 0.0;
                        if (newTotal > 0 && (priceIn > 0 || priceOut > 0)) {
                            newCost = newPrompt / 1e6 * priceIn
                                + newCompletion / 1e6 * priceOut;
                        }
                        text += QLatin1Char('\n')
                            + m_aiPanel->recordUsage(newPrompt, newCompletion, newCost,
                                                     newCached, provider->id());
                    }
                    // The traecli task id is generated by the external backend: write it back to the session so
                    // follow-up questions keep accumulating.
                    if (auto *ext = qobject_cast<ExternalCommandProvider *>(provider);
                        ext && !ext->currentTaskId().isEmpty())
                        m_aiPanel->setCurrentTaskId(ext->currentTaskId());
                    // Today's task totals: the cross-answer, cross-resume sum, showing how much room is left
                    // in the task quota.
                    // Approval waits are excluded from activeMs, so idle time cannot inflate the active duration.
                    if (const auto *http = qobject_cast<OpenAiCompatProvider *>(provider);
                        http && !http->currentTaskId().isEmpty()) {
                        const TaskRecord task = http->currentTask();
                        const TaskLimits limits = http->currentTaskLimits();
                        auto duration = [](qint64 ms) {
                            const qint64 totalSec = ms / 1000;
                            if (totalSec < 60)
                                return tr("%1 s").arg(totalSec);
                            if (totalSec < 3600)
                                return tr("%1 min").arg(totalSec / 60);
                            return tr("%1 h %2 min")
                                .arg(totalSec / 3600)
                                .arg((totalSec % 3600) / 60);
                        };
                        QString line = tr("Today: input %1").arg(task.promptTokens);
                        if (limits.promptTokens > 0)
                            line += tr(" / %1").arg(limits.promptTokens);
                        line += tr(" · %1 rounds").arg(task.rounds);
                        if (limits.rounds > 0)
                            line += tr(" / %1").arg(limits.rounds);
                        line += tr(" · Active %1").arg(duration(task.activeMs));
                        if (limits.activeMs > 0)
                            line += tr(" / %1").arg(duration(limits.activeMs));
                        text += QLatin1Char('\n') + line;
                    }
                    m_aiPanel->appendNotice(text);
                });
        // traecli reports the session id in the first thread.started event: persist it to the current AI
        // session, and the next round uses it for exec resume, keeping the full tool trace.
        if (provider == static_cast<AiProvider *>(m_externalProvider)) {
            connect(m_externalProvider, &ExternalCommandProvider::externalSessionStarted,
                    this, [this](const QString &sessionId) {
                        if (m_aiPanel)
                            m_aiPanel->setCurrentExternalSessionId(sessionId);
                    });
            // A session whose resume failed cannot be reused: clear it and the next round resends history in a new session
            connect(m_externalProvider, &ExternalCommandProvider::externalSessionExpired,
                    this, [this](const QString &sessionId) {
                        if (m_aiPanel)
                            m_aiPanel->clearExternalSessionIfCurrent(sessionId);
                    });
        }
        connect(provider, &AiProvider::finished, this, [this, provider]() {
            // End the running state before the notice: the panel settles this round's duration from it, and the
            // notice can then include it
            m_aiPanel->setRunning(false);
            // After a normal finish, say so clearly in the right-hand output area so the user does not think it is still generating
            m_aiPanel->appendNotice(
                tr("Request completed · this round took %1").arg(m_aiPanel->lastRunDurationText()));
            const AiCapabilities caps = provider->capabilities();
            OpenAiCompatProvider *http = qobject_cast<OpenAiCompatProvider *>(provider);
            // Evidence ledger and read ranges are persisted with the session, so the next question (even after a restart) reuses them.
            if (caps.inProcessTools && http) {
                m_aiPanel->setCurrentToolState(http->toolStateJson());
                // The task id is created or reused by the provider during this request: write it back to the session
                // so follow-up questions keep accumulating.
                if (!http->currentTaskId().isEmpty())
                    m_aiPanel->setCurrentTaskId(http->currentTaskId());
                // Add a cost summary line after the answer: refetches, duplicate calls, command output, and
                // external writes are all in the run snapshot.
                // Per-round input tokens are drawn as a row of 8-level blocks to spot which round starts inflating.
                const RunRecord run = http->lastRunRecord();
                QStringList cost;
                if (run.refetchBytes > 0)
                    cost << tr("Re-read %1 KB").arg(run.refetchBytes / 1024.0, 0, 'f', 1);
                if (run.duplicateCalls > 0)
                    cost << tr("Repeated calls %1 times (%2 KB)")
                                .arg(run.duplicateCalls)
                                .arg(run.duplicateBytes / 1024.0, 0, 'f', 1);
                if (run.repeatedTargetCalls > 0)
                    cost << tr("Repeated targets %1 times (%2 KB)")
                                .arg(run.repeatedTargetCalls)
                                .arg(run.repeatedTargetBytes / 1024.0, 0, 'f', 1);
                if (run.commandBytes > 0)
                    cost << tr("Command output %1 KB").arg(run.commandBytes / 1024.0, 0, 'f', 1);
                if (run.externalWrites > 0)
                    cost << tr("%1 files changed on disk externally").arg(run.externalWrites);
                if (run.patchVerifyCalls > 0)
                    cost << tr("Syntax checks %1 (failed %2, fixed in round %3)")
                                .arg(run.patchVerifyCalls)
                                .arg(run.patchVerifyFailures)
                                .arg(run.patchVerifyFixes);
                if (run.privilegedCalls > 0)
                    cost << tr("Needs confirmation %1 times").arg(run.privilegedCalls);
                if (!cost.isEmpty())
                    m_aiPanel->appendNotice(
                        tr("Cost summary for this round: %1").arg(cost.join(QStringLiteral(" · "))));

                QVector<qint64> perRound;
                QVector<qint64> cachedPerRound;
                QVector<double> hitPct;
                qint64 peakTokens = 0;
                for (const QJsonValue &value : run.roundUsage) {
                    const QJsonObject entry = value.toObject();
                    const qint64 tokens = qint64(
                        entry.value(QStringLiteral("prompt_tokens")).toDouble());
                    perRound.append(tokens);
                    cachedPerRound.append(
                        qint64(entry.value(QStringLiteral("cached_tokens")).toDouble()));
                    hitPct.append(entry.value(QStringLiteral("cache_hit_pct")).toDouble());
                    peakTokens = qMax(peakTokens, tokens);
                }
                if (perRound.size() >= 2 && peakTokens > 0) {
                    static const QString blocks = QStringLiteral("▁▂▃▄▅▆▇█");
                    QString curve;
                    for (qint64 tokens : perRound) {
                        const int level = int(qBound<qint64>(
                            0, tokens * blocks.size() / peakTokens, blocks.size() - 1));
                        curve += blocks.at(level);
                    }
                    m_aiPanel->appendNotice(
                        tr("Input per round: %1 (peak %2 tokens)").arg(curve).arg(peakTokens));
                }
                // A drop in the per-round hit rate helps locate rounds where the prefix cache was
                // rewritten, but a drop alone is not conclusive: the hit rate uses the full prompt
                // as denominator, so new tool results growing the input also lower it. Combine
                // cached_tokens (whether it still covers the previous context) with that round's
                // compactions record to tell "compaction ate the prefix" from "new content diluted it".
                if (hitPct.size() >= 2) {
                    double worstDrop = 0.0;
                    int worstIndex = -1;
                    for (int i = 1; i < hitPct.size(); ++i) {
                        const double drop = hitPct.at(i - 1) - hitPct.at(i);
                        if (drop > worstDrop) {
                            worstDrop = drop;
                            worstIndex = i;
                        }
                    }
                    QStringList parts;
                    for (double pct : hitPct)
                        parts << QString::number(pct, 'f', 0);
                    QString line = tr("Cache hit per round: %1%").arg(parts.join(QStringLiteral(" → ")));
                    if (worstDrop >= 10.0 && worstIndex >= 0) {
                        const int roundNo = run.roundUsage.at(worstIndex).toObject()
                                                .value(QStringLiteral("round")).toInt();
                        bool compacted = false;
                        for (const QJsonValue &value : run.compactions) {
                            if (value.toObject().value(QStringLiteral("round")).toInt()
                                == roundNo) {
                                compacted = true;
                                break;
                            }
                        }
                        const qint64 prevPrompt = perRound.at(worstIndex - 1);
                        const qint64 curPrompt = perRound.at(worstIndex);
                        const qint64 curCached = cachedPerRound.at(worstIndex);
                        // This round's cached tokens still cover most of the previous input: the
                        // prefix was not rewritten; the hit-rate drop is only new content diluting
                        // the denominator.
                        const bool prefixRetained =
                            prevPrompt > 0 && curCached * 100 >= prevPrompt * 90;
                        const bool prefixLost =
                            prevPrompt > 0 && curCached * 100 < prevPrompt * 90;
                        if (prevPrompt <= 0) {
                            line += tr(" (round %1 dropped %2 percentage points)")
                                        .arg(roundNo)
                                        .arg(worstDrop, 0, 'f', 0);
                        } else if (compacted && prefixLost) {
                            line += tr(" (round %1 dropped %2 percentage points, matching the "
                                       "history compaction recorded for that round)")
                                        .arg(roundNo)
                                        .arg(worstDrop, 0, 'f', 0);
                        } else if (compacted) {
                            line += tr(" (round %1 dropped %2 percentage points: that round has "
                                       "a history compaction record, but the prefix cache was "
                                       "mostly preserved, so the drop comes mainly from new content)")
                                        .arg(roundNo)
                                        .arg(worstDrop, 0, 'f', 0);
                        } else if (prefixRetained) {
                            line += tr(" (round %1 dropped %2 percentage points: input grew from "
                                       "%3 to %4 tokens; new content diluted the hit rate, with no "
                                       "history compaction)")
                                        .arg(roundNo)
                                        .arg(worstDrop, 0, 'f', 0)
                                        .arg(prevPrompt)
                                        .arg(curPrompt);
                        } else {
                            line += tr(" (round %1 dropped %2 percentage points: the cached prefix "
                                       "shrank without a history compaction record for that round; "
                                       "aged tool results or other prefix rewrites may be responsible)")
                                        .arg(roundNo)
                                        .arg(worstDrop, 0, 'f', 0);
                        }
                    }
                    m_aiPanel->appendNotice(line);
                }
            }
            // A timeout or a wrap-up at a long tool batch boundary leaves a suspended snapshot: offer the resume
            // entry right here instead of making the user hunt in the menu; defer the dialog outside the current signal stack.
            if (!caps.suspendResume || !http || !http->lastRunSuspended())
                return;
            const QString runId = http->lastRunId();
            if (runId.isEmpty())
                return;
            QTimer::singleShot(0, this, [this, runId]() {
                QMessageBox box(QMessageBox::Question, tr("Run suspended"),
                                tr("This answer reached the run limit and progress has been saved.\nContinue the"
                                   " unfinished part now?"),
                                QMessageBox::Yes | QMessageBox::No, this);
                box.setDefaultButton(QMessageBox::Yes);
                if (box.exec() == QMessageBox::Yes)
                    resumeAiRun(runId);
            });
        });
        connect(provider, &AiProvider::editsProposed, this,
                [this](const QVector<EditProposal> &edits) { m_aiController->applyEdits(edits); });
        connect(provider, &AiProvider::failed, this, [this, provider](const QString &message) {
            m_aiPanel->appendNotice(tr("Failed: ") + message);
            m_aiPanel->setRunning(false);
            OpenAiCompatProvider *http = qobject_cast<OpenAiCompatProvider *>(provider);
            if (http && provider->capabilities().inProcessTools) {
                m_aiPanel->setCurrentToolState(http->toolStateJson());
                if (!http->currentTaskId().isEmpty())
                    m_aiPanel->setCurrentTaskId(http->currentTaskId());
            }
        });
    }

    // apply_patch only stashes; everything is committed at the end of the answer. Inject "does this file have
    // unsaved changes" here so the patch baseline cannot read stale disk content and overwrite text the user is editing.
    m_httpProvider->setDirtyChecker([this](const QString &absolute) {
        IEditor *editor = m_openEditors.value(absolute);
        if (!editor)
            editor = m_openEditors.value(QFileInfo(absolute).canonicalFilePath());
        return editor && editor->isDirty();
    });

    // After discard_staged_edits, return clean tabs to the disk version; otherwise read_file still prefers
    // the stale buffer and the model thinks the stash was not discarded. Tabs with unsaved changes are left alone.
    m_httpProvider->setEditorReloader([this](const QString &absolute) {
        IEditor *editor = m_openEditors.value(absolute);
        if (!editor)
            editor = m_openEditors.value(QFileInfo(absolute).canonicalFilePath());
        if (!editor || editor->isDirty())
            return false;
        return editor->loadFile(absolute);
    });

    m_aiController->setProjectRoot(m_projectRoot);
    setupLsp();
    m_aiController->setEditHistory(&m_editHistory);
    AiEditHost editHost;
    editHost.readFile = [this](const QString &absolute) { return readFileContent(absolute); };
    editHost.fileExists = [](const QString &absolute) { return QFileInfo::exists(absolute); };
    editHost.isFileDirty = [this](const QString &absolute) {
        IEditor *editor = m_openEditors.value(absolute);
        if (!editor)
            editor = m_openEditors.value(QFileInfo(absolute).canonicalFilePath());
        return editor && editor->isDirty();
    };
    editHost.isTextFile = [](const QString &absolute) {
        QFile file(absolute);
        if (!file.open(QIODevice::ReadOnly))
            return true;
        const bool binary = looksBinary(file.read(8192));
        file.close();
        return !binary;
    };
    editHost.applyContent = [this](const QString &absolute, const QString &content,
                                   bool saveImmediately, QString *error) {
        return applyContentToFile(absolute, content, error, saveImmediately);
    };
    editHost.removeCreatedFile = [this](const QString &absolute) {
        if (IEditor *editor = m_openEditors.value(absolute)) {
            auto *widget = dynamic_cast<QWidget *>(editor);
            const int index = widget ? m_tabs->indexOf(widget) : -1;
            if (index >= 0) {
                m_openEditors.remove(absolute);
                m_tabs->removeTab(index);
                widget->deleteLater();
            }
        }
        QFile::remove(absolute);
        removeFileFromIndex(absolute);
        if (!m_projectRoot.isEmpty())
            refreshTreeDir(QFileInfo(absolute).absolutePath());
    };
    editHost.showFile = [this](const QString &absolute) {
        if (QWidget *widget = editorFor(absolute))
            m_tabs->setCurrentWidget(widget);
    };
    editHost.confirmSingleEdit = [this](const QString &absolute, const QString &oldText,
                                        const QString &newText) {
        AiEditDialog dialog(absolute, oldText, newText, this);
        return dialog.exec() == QDialog::Accepted;
    };
    editHost.confirm = [this](const QString &title, const QString &text) {
        QMessageBox box(QMessageBox::Question, title, text,
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setDefaultButton(QMessageBox::No);
        return box.exec() == QMessageBox::Yes;
    };
    editHost.notify = [this](const QString &message) { m_aiPanel->appendNotice(message); };
    editHost.statusMessage = [this](const QString &message, int timeoutMs) {
        statusBar()->showMessage(message, timeoutMs);
    };
    editHost.busyStatus = [this](const QString &message) {
        m_aiPanel->setBusyStatus(message);
    };
    editHost.refreshActions = [this]() { updateAiActionsState(); };
    editHost.displayPath = [this](const QString &absolute) {
        return m_projectRoot.isEmpty() ? absolute
                                       : QDir(m_projectRoot).relativeFilePath(absolute);
    };
    editHost.checkpointCreated = [this](const QString &id) {
        m_aiPanel->setLastUserCheckpoint(id);
    };
    m_aiController->setEditHost(editHost);

    connect(m_aiPanel, &AiPanel::sendRequested, this, &MainWindow::sendAiRequest);
    connect(m_aiPanel, &AiPanel::cancelRequested, this, &MainWindow::cancelAiRequest);
    connect(m_aiPanel, &AiPanel::runningChanged, this, &MainWindow::setAiBusy);
    connect(m_aiPanel, &AiPanel::settingsRequested, this, &MainWindow::showAiSettings);
    connect(m_aiPanel, &AiPanel::historyRequested, this, &MainWindow::showAiHistory);
    connect(m_aiPanel, &AiPanel::allowListRequested, this, &MainWindow::showCommandAllowList);
    connect(m_aiPanel, &AiPanel::modelChanged, this, [this](int row) {
        // switchAiModel resets the model to that profile's default, so the dialog's "to" side must use the
        // default, not the temporary override left by session restore (else "no change" is misjudged and the model changes silently).
        const QVector<AiModelProfile> &profiles = m_aiModels.profiles();
        const int profileIndex = row - 1;
        const QString target =
            row <= 0 ? aiSourceLabelForExternal(QString())
                     : aiSourceLabelForProfile(
                           profileIndex, (profileIndex >= 0 && profileIndex < profiles.size())
                                             ? profiles.at(profileIndex).model
                                             : QString());
        if (!confirmAiSourceSwitch(target)) {
            refreshAiModelCombo(); // Canceled: the combo already changed, reset it to the real config
            return;
        }
        switchAiModel(row);
    });
    connect(m_aiPanel, &AiPanel::httpModelChanged, this, [this](const QString &model) {
        if (!confirmAiSourceSwitch(aiSourceLabelForProfile(m_aiModels.currentIndex(), model))) {
            refreshAiModelCombo();
            return;
        }
        switchAiHttpModel(model);
    });
    // Enter after manual input submits: confirm like the combo selection does, and write no state before confirming
    connect(m_aiPanel, &AiPanel::httpModelEdited, this, [this](const QString &model) {
        if (!confirmAiSourceSwitch(aiSourceLabelForProfile(m_aiModels.currentIndex(), model))) {
            refreshAiModelCombo();
            return;
        }
        switchAiHttpModel(model);
    });
    connect(m_aiPanel, &AiPanel::modelSettingsRequested, this, &MainWindow::showAiHttpSettings);
    connect(m_aiPanel, &AiPanel::sandboxModeChanged, this, &MainWindow::applyAiSandboxMode);
    connect(m_aiPanel, &AiPanel::traecliModelChanged, this, [this](const QString &model) {
        if (!confirmAiSourceSwitch(aiSourceLabelForExternal(model))) {
            updateAiCliModelOption();
            return;
        }
        applyAiTraecliModel(model);
    });
    connect(m_aiPanel, &AiPanel::traecliModelEdited, this, [this](const QString &model) {
        if (!confirmAiSourceSwitch(aiSourceLabelForExternal(model))) {
            updateAiCliModelOption();
            return;
        }
        applyAiTraecliModel(model);
    });
    // Switching back to a session silently restores the model it used last; old sessions without a record keep the current choice
    connect(m_aiPanel, &AiPanel::currentSessionChanged, this,
            &MainWindow::restoreSessionAiSource);
    connect(m_aiPanel, &AiPanel::checkpointRestoreRequested, this,
            [this](const QString &id) { restoreWorkspaceCheckpoint(id, true); });

    applyAiBackend();
    // The panel loads the last session before the signals are connected: restore once here, otherwise per-session
    // model memory is lost after a restart
    restoreSessionAiSource(m_aiPanel->currentSessionId());
    // The startup source only serves as a baseline for delayed merging: this launch produces no session records
    m_lastAiSourceLabel = aiSourceLabel();

    // View menu: only word wrap for now, off by default (layout cost rises for very long single lines such as compressed files)
    m_viewMenu = menuBar()->addMenu(tr("&View"));
    m_wordWrapAction = m_viewMenu->addAction(tr("Word Wrap"));
    m_wordWrapAction->setCheckable(true);
    m_wordWrapAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Z));
    m_wordWrapAction->setChecked(
        QSettings().value(QStringLiteral("editor/wordWrap"), false).toBool());
    connect(m_wordWrapAction, &QAction::toggled, this, &MainWindow::toggleWordWrap);

    // Toolbar: navigation / search / jump (below the menu bar)
    m_navBar = addToolBar(tr("Toolbar"));
    m_navBar->setMovable(false);
    // QToolBar itself only supports one row: when space runs out it tucks trailing actions into the right-hand >> menu.
    // The content goes into the internal flow container, so only narrow windows wrap onto several rows.
    m_navBarFlow = new FlowToolBar(m_navBar);
    m_navBar->addWidget(m_navBarFlow);

    // F11 stays reserved for "open in external browser", so back/forward use the familiar Alt+Left/Right
    m_backAction = m_navBarFlow->addAction(tr("Back (Alt+←)"), this, &MainWindow::navigateBack);
    m_backAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
    m_forwardAction =
        m_navBarFlow->addAction(tr("Forward (Alt+→)"), this, &MainWindow::navigateForward);
    m_forwardAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));
    updateNavActions();

    m_navBarFlow->addSeparator();

    // Search: text + scope + case sensitivity + whole-word match
    m_searchEdit = new QLineEdit(m_navBar);
    m_searchEdit->setPlaceholderText(tr("Search text"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedWidth(200);
    m_navBarFlow->addWidget(m_searchEdit);

    m_searchScope = new QComboBox(m_navBar);
    m_searchScope->addItems({tr("Current File"), tr("Current Subdirectory"),
                             tr("All Files")});
    m_searchScope->setCurrentIndex(2); // Search all files by default
    // Restore the last search scope (0 current file / 1 current subdirectory / 2 all files), clamped when out of range
    const int savedScope = QSettings().value(QStringLiteral("ui/searchScope"), 2).toInt();
    m_searchScope->setCurrentIndex(qBound(0, savedScope, m_searchScope->count() - 1));
    // Same as the language setting: persist on every change and restore the last choice on next launch
    connect(m_searchScope, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [](int index) { QSettings().setValue(QStringLiteral("ui/searchScope"), index); });
    m_navBarFlow->addWidget(m_searchScope);

    m_searchCase = new QCheckBox(tr("Case Sensitive"), m_navBar);
    m_navBarFlow->addWidget(m_searchCase);
    m_searchWholeWord = new QCheckBox(tr("Whole Word"), m_navBar);
    m_navBarFlow->addWidget(m_searchWholeWord);
    // Auto-save workspace: when checked, the last directory opens automatically on next launch.
    // The check state is set before connecting signals so initialization does not trigger a pointless write.
    m_autoWorkspaceCheck = new QCheckBox(tr("Auto-save Workspace"), m_navBar);
    m_autoWorkspaceCheck->setToolTip(
        tr("When enabled, the last used directory is reopened automatically on next launch,"
           " along with its open files and cursor positions."));
    m_autoWorkspaceCheck->setChecked(
        QSettings().value(QStringLiteral("workspace/autoSave"), false).toBool());
    m_navBarFlow->addWidget(m_autoWorkspaceCheck);
    connect(m_autoWorkspaceCheck, &QCheckBox::toggled, this, [](bool on) {
        QSettings().setValue(QStringLiteral("workspace/autoSave"), on);
    });

    m_searchAction = m_navBarFlow->addAction(tr("Search (F3)"), this, &MainWindow::searchAction);
    m_searchAction->setShortcut(QKeySequence(Qt::Key_F3));

    // F4: jump to the previous match in the current file (shortcut only, no toolbar button)
    m_findPrevAction = new QAction(tr("Previous (F4)"), this);
    m_findPrevAction->setShortcut(QKeySequence(Qt::Key_F4));
    addAction(m_findPrevAction);
    connect(m_findPrevAction, &QAction::triggered, this, &MainWindow::findPreviousInEditor);

    // Ctrl+F: focus the toolbar's "搜索内容" edit box (shortcut only, no toolbar button;
    // it does not search: pressing Enter goes through returnPressed to runSearch)
    m_focusSearchAction = new QAction(tr("Find (Ctrl+F)"), this);
    m_focusSearchAction->setShortcut(QKeySequence::Find); // Ctrl+F on X11
    addAction(m_focusSearchAction);
    connect(m_focusSearchAction, &QAction::triggered, this, &MainWindow::focusSearchEdit);

    m_replaceAction =
        m_navBarFlow->addAction(tr("Replace"), this, &MainWindow::showReplaceDialog);
    m_replaceAction->setShortcut(QKeySequence::Replace); // Ctrl+H on X11
    m_replaceAction->setToolTip(tr("Find and replace (Ctrl+H)"));

    m_navBarFlow->addSeparator();

    m_gotoAction = m_navBarFlow->addAction(tr("Go To (F5)"), this, &MainWindow::gotoLineDialog);
    m_gotoAction->setShortcut(QKeySequence(Qt::Key_F5));

    // Word wrap shares the same checkable action with the "视图" menu; enabled for text editors only, grayed out on other tabs
    m_navBarFlow->addAction(m_wordWrapAction);
    m_wordWrapAction->setToolTip(tr("Wrap long lines to the window width in the text editor (Alt+Z)"));

    m_navBarFlow->addSeparator();

    // Switch the current file's editor type (text / hex); the button text shows the type it switches to
    m_toggleAction =
        m_navBarFlow->addAction(tr("HEX(F10)"), this, &MainWindow::toggleEditorMode);
    m_toggleAction->setShortcut(QKeySequence(Qt::Key_F10));

    // Image tabs only: F9 toggles between "原图" (1:1) and "预览" (fit to window)
    m_imageZoomAction = m_navBarFlow->addAction(tr("Actual Pixels(F9)"), this, &MainWindow::toggleImageZoom);
    m_imageZoomAction->setShortcut(QKeySequence(Qt::Key_F9));
    m_imageZoomAction->setVisible(false);

    // HTML files only: hand off to the installed Chrome / Firefox / default browser
    m_browserAction = m_navBarFlow->addAction(tr("Browser (F11)"), this, &MainWindow::openInExternalBrowser);
    m_browserAction->setShortcut(QKeySequence(Qt::Key_F11));
    m_browserAction->setToolTip(tr("Open the current HTML file in an external browser (F11)"));
    m_browserAction->setVisible(false);

    m_navBarFlow->addSeparator();

    // Code formatting: run astyle to re-layout the current file in the inferred style
    m_formatAction =
        m_navBarFlow->addAction(tr("Format Code (F6)"), this, &MainWindow::formatCurrentCode);
    m_formatAction->setShortcut(QKeySequence(Qt::Key_F6));
    m_astylePath = QStandardPaths::findExecutable(QStringLiteral("astyle"));
    if (m_astylePath.isEmpty())
        m_formatAction->setToolTip(tr("astyle not found; click to see installation instructions"));
    else
        m_formatAction->setToolTip(tr("Format the current code with astyle: %1").arg(m_astylePath));
    updateFormatActionState();
    updateFileActionsState(); // No file is open at startup, so save/close file start grayed out
    updateToolbarState();     // No project or file at startup, so search/replace/jump start grayed out
    updateAiActionsState();   // No directory or selection at startup, so AI menu items start grayed out

    connect(m_searchEdit, &QLineEdit::returnPressed, this, &MainWindow::runSearch);

    m_indexProgress->setRange(0, 0); // Busy indicator
    m_indexProgress->setTextVisible(true);
    // The progress bar shows both text and completed/total (files done / files still to parse)
    m_indexProgress->setFormat(tr("Indexing %v / %m files"));
    m_indexProgress->setFixedWidth(220);
    m_indexProgress->hide();
    // Leave stretch space on the left: during indexing the full path of the directory being indexed is shown here
    statusBar()->addPermanentWidget(m_indexDirLabel, 1);
    statusBar()->addPermanentWidget(m_indexProgress);
    statusBar()->addPermanentWidget(m_indexFreshLabel);
    statusBar()->addPermanentWidget(m_statusLabel);
    m_statusLabel->setText(QStringLiteral("libclang: ") + ClangIndex::clangVersion());

    // Initially no project and no file: "重建索引" is grayed out, and the current-file entry reads
    // "创建当前文件索引" and is grayed out too
    updateIndexActionState();
    if (m_closeDirAction)
        m_closeDirAction->setEnabled(false);

    // With "自动保存工作区" checked, the last directory opens automatically on next launch.
    // singleShot defers to the event loop: openProjectDirectory shows a modal progress dialog, and calling it
    // during construction would block startup.
    // If a directory was passed on the command line (already opened synchronously in main.cpp), do not reopen it.
    if (m_autoWorkspaceCheck && m_autoWorkspaceCheck->isChecked()) {
        const QString lastDir =
            QSettings().value(QStringLiteral("workspace/lastDir")).toString();
        if (!lastDir.isEmpty()) {
            QTimer::singleShot(0, this, [this, lastDir]() {
                if (!m_projectRoot.isEmpty())
                    return;
                if (QFileInfo(lastDir).isDir()) {
                    openProjectDirectory(lastDir);
                } else {
                    // The directory was deleted or moved: clear the record so every launch does not retry in vain
                    QSettings().remove(QStringLiteral("workspace/lastDir"));
                    statusBar()->showMessage(
                        tr("The last used directory no longer exists: %1").arg(lastDir), 6000);
                }
            });
        }
    }
}

// Resolve the UI language. An explicit setting wins; otherwise follow the system
// locale (first run), falling back to English when nothing matches.
QString MainWindow::currentLanguageFromSettings()
{
    QString code = QSettings().value(QStringLiteral("language")).toString();
    if (code == QLatin1String("zh_CN"))
        code = QStringLiteral("cn"); // Setting written by versions that used locale codes

    static const QStringList supported = {QStringLiteral("cn"), QStringLiteral("en"),
                                          QStringLiteral("es"), QStringLiteral("pt")};
    if (supported.contains(code))
        return code;

    switch (QLocale::system().language()) {
    case QLocale::Chinese:
        return QStringLiteral("cn");
    case QLocale::Spanish:
        return QStringLiteral("es");
    case QLocale::Portuguese:
        return QStringLiteral("pt");
    default:
        return QStringLiteral("en");
    }
}

// Install/uninstall translators: English is the source language and needs no .qm; other languages load theirs
void MainWindow::installTranslators(const QString &code)
{
    QCoreApplication::removeTranslator(m_translator);
    QCoreApplication::removeTranslator(m_qtTranslator);

    if (code != QLatin1String("en")) {
        const QString qm = QCoreApplication::applicationDirPath()
            + QStringLiteral("/translations/handhammer_%1.qm").arg(code);
        if (m_translator->load(qm))
            QCoreApplication::installTranslator(m_translator);
    }

    // Best effort: load translations for Qt's own strings (failure on distros without them does not affect our own text).
    // Qt names its catalogs by locale, which differs from the short app codes for Chinese and Portuguese.
    const QString qtCode = code == QLatin1String("cn") ? QStringLiteral("zh_CN")
                           : code == QLatin1String("pt") ? QStringLiteral("pt_BR")
                                                         : code;
    const QString qtPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (!m_qtTranslator->load(QStringLiteral("qtbase_%1").arg(qtCode), qtPath))
        (void)m_qtTranslator->load(QStringLiteral("qt_%1").arg(qtCode), qtPath);
    if (!m_qtTranslator->isEmpty())
        QCoreApplication::installTranslator(m_qtTranslator);
}

// Switch language: install the translator, persist the setting, and refresh the UI immediately
void MainWindow::applyLanguage(const QString &code)
{
    if (code == m_language && !m_language.isEmpty())
        return;

    m_language = code;
    installTranslators(code);
    QSettings().setValue(QStringLiteral("language"), code);
    retranslateUi();
}

// Re-set the text of every persistent widget after a language switch
void MainWindow::retranslateUi()
{
    setWindowTitle(m_projectRoot.isEmpty()
                       ? QStringLiteral("HandHammer")
                       : QStringLiteral("HandHammer — %1").arg(m_projectRoot));

    // Left and right docks
    if (m_projectDock)
        m_projectDock->setWindowTitle(tr("Directory"));
    if (m_sideDock)
        m_sideDock->setWindowTitle(tr("Panels"));

    // Filter boxes and headers on the right panel
    if (m_keywordFilter)
        m_keywordFilter->setPlaceholderText(tr("Filter symbols (by name)"));
    if (m_fileFilter)
        m_fileFilter->setPlaceholderText(tr("Filter file names (e.g. *.java)"));
    if (m_symbolFilter)
        m_symbolFilter->setPlaceholderText(tr("Filter symbols (by name)"));
    if (m_symbolTree)
        m_symbolTree->setHeaderLabels({tr("Name"), tr("Type"), tr("Line")});
    if (m_searchTree)
        m_searchTree->setHeaderLabels({tr("Files"), tr("Line"), tr("Content")});
    if (m_keywordModel)
        m_keywordModel->refreshHeaders();
    if (m_sideTabs) {
        // Look up indices by page instead of relying on tab order (the AI assistant now sits leftmost)
        auto retitle = [this](QWidget *page, const QString &text) {
            if (!page)
                return;
            const int index = m_sideTabs->indexOf(page);
            if (index >= 0)
                m_sideTabs->setTabText(index, text);
        };
        retitle(m_keywordView ? m_keywordView->parentWidget() : nullptr, tr("Symbols"));
        retitle(m_fileView ? m_fileView->parentWidget() : nullptr,
                tr("Files", "file list tab"));
        retitle(m_symbolTree ? m_symbolTree->parentWidget() : nullptr, tr("Current File Symbols"));
        retitle(m_searchTree, tr("Search Results"));
        retitle(m_aiPanel, tr("AI Assistant"));
    }

    // AI panel and menu
    if (m_aiPanel)
        m_aiPanel->retranslate();
    if (m_aiMenu) {
        m_aiMenu->setTitle(tr("AI(&A)"));
        if (m_aiPanelAction)
            m_aiPanelAction->setText(tr("AI Assistant"));
        if (m_aiExplainAction)
            m_aiExplainAction->setText(tr("Explain selected code"));
        if (m_aiHistoryAction)
            m_aiHistoryAction->setText(tr("Edit history..."));
        if (m_aiCommandMenu) {
            m_aiCommandMenu->setTitle(tr("Custom commands"));
            refreshAiCommandMenu();
        }
        if (m_workspaceCheckpointAction)
            m_workspaceCheckpointAction->setText(tr("Roll back to checkpoint..."));
        if (m_aiResumeAction)
            m_aiResumeAction->setText(tr("Resume unfinished run..."));
        if (m_aiSettingsAction)
            m_aiSettingsAction->setText(tr("AI Settings..."));
        if (m_aiHttpSettingsAction)
            m_aiHttpSettingsAction->setText(tr("AI Model Settings..."));
        if (m_aiCommandAllowListAction)
            m_aiCommandAllowListAction->setText(tr("Command allow list..."));
        if (m_verifyAction)
            m_verifyAction->setText(tr("Verify changes (build / test)"));
        if (m_aiBackendMenu)
            m_aiBackendMenu->setTitle(tr("AI backend"));
        if (m_aiBackendExternalAction)
            m_aiBackendExternalAction->setText(tr("External command"));
        if (m_aiBackendHttpAction)
            m_aiBackendHttpAction->setText(tr("OpenAI-compatible API"));
    }

    // Menus and actions
    if (m_fileMenu) {
        m_fileMenu->setTitle(tr("&File"));
        if (m_recentMenu)
            m_recentMenu->setTitle(tr("Recent Directories"));
    }
    if (m_openDirAction)
        m_openDirAction->setText(tr("Open Directory..."));
    if (m_closeDirAction)
        m_closeDirAction->setText(tr("Close Directory"));
    if (m_openFileAction)
        m_openFileAction->setText(tr("Open File..."));
    if (m_saveAction)
        m_saveAction->setText(tr("Save File"));
    if (m_closeFileAction)
        m_closeFileAction->setText(tr("Close File"));
    if (m_quitAction)
        m_quitAction->setText(tr("Exit"));
    if (m_indexMenu) {
        m_indexMenu->setTitle(tr("&Index"));
    }
    // The text and enabled state of the two "索引" menu entries follow the current directory/file
    updateIndexActionState();
    if (m_viewMenu)
        m_viewMenu->setTitle(tr("&View"));
    if (m_wordWrapAction)
        m_wordWrapAction->setText(tr("Word Wrap"));

    // Language menu
    if (m_languageMenu) {
        m_languageMenu->setTitle(tr("&Language"));
    }
    if (m_langZhAction) {
        m_langZhAction->setText(tr("Simplified Chinese"));
        m_langZhAction->setChecked(m_language == QLatin1String("cn"));
    }
    if (m_langEnAction) {
        m_langEnAction->setText(tr("English"));
        m_langEnAction->setChecked(m_language == QLatin1String("en"));
    }
    if (m_langEsAction) {
        m_langEsAction->setText(tr("Español"));
        m_langEsAction->setChecked(m_language == QLatin1String("es"));
    }
    if (m_langPtAction) {
        m_langPtAction->setText(tr("Português"));
        m_langPtAction->setChecked(m_language == QLatin1String("pt"));
    }

    // Toolbar
    if (m_navBar)
        m_navBar->setWindowTitle(tr("Toolbar"));
    if (m_backAction)
        m_backAction->setText(tr("Back (Alt+←)"));
    if (m_forwardAction)
        m_forwardAction->setText(tr("Forward (Alt+→)"));
    if (m_browserAction) {
        m_browserAction->setText(tr("Browser (F11)"));
        m_browserAction->setToolTip(tr("Open the current HTML file in an external browser (F11)"));
    }
    if (m_searchEdit)
        m_searchEdit->setPlaceholderText(tr("Search text"));
    if (m_searchScope) {
        const int index = m_searchScope->currentIndex();
        m_searchScope->setItemText(0, tr("Current File"));
        m_searchScope->setItemText(1, tr("Current Subdirectory"));
        m_searchScope->setItemText(2, tr("All Files"));
        m_searchScope->setCurrentIndex(index);
    }
    if (m_searchCase)
        m_searchCase->setText(tr("Case Sensitive"));
    if (m_searchWholeWord)
        m_searchWholeWord->setText(tr("Whole Word"));
    if (m_autoWorkspaceCheck) {
        m_autoWorkspaceCheck->setText(tr("Auto-save Workspace"));
        m_autoWorkspaceCheck->setToolTip(
            tr("When enabled, the last used directory is reopened automatically on next launch,"
               " along with its open files and cursor positions."));
    }
    if (m_searchAction)
        m_searchAction->setText(tr("Search (F3)"));
    if (m_focusSearchAction)
        m_focusSearchAction->setText(tr("Find (Ctrl+F)"));
    if (m_replaceAction) {
        m_replaceAction->setText(tr("Replace"));
        m_replaceAction->setToolTip(tr("Find and replace (Ctrl+H)"));
    }
    if (m_gotoAction)
        m_gotoAction->setText(tr("Go To (F5)"));
    if (m_toggleAction)
        updateToggleActionText();
    if (m_formatAction) {
        m_formatAction->setText(tr("Format Code (F6)"));
        m_formatAction->setToolTip(m_astylePath.isEmpty()
                                       ? tr("astyle not found; click to see installation instructions")
                                       : tr("Format the current code with astyle: %1").arg(m_astylePath));
    }

    // The replace dialog was created in the old language: destroy it and rebuild on demand in the new one
    const bool reopenReplace = m_replaceDialog && m_replaceDialog->isVisible();
    if (m_replaceDialog) {
        m_replaceDialog->deleteLater();
        m_replaceDialog = nullptr;
        m_replaceFindEdit = nullptr;
    }
    if (reopenReplace)
        showReplaceDialog();

    // The "最近打开的目录" submenu holds translatable entries, so rebuild it in the new language
    rebuildRecentMenu();

    // The [已索引]/[部分索引] suffixes in the tree are written during indexing, so repaint them in the new language
    if (m_projectTree && !m_projectRoot.isEmpty())
        refreshIndexedDirMarks();

    // Node and status bar text for an index in progress was also hard-coded in the old language, so reset it
    if (!m_indexingDir.isEmpty()) {
        const QString indexingDir = m_indexingDir;
        clearIndexingTarget();
        setIndexingTarget(indexingDir);
    }
}

void MainWindow::setupLsp()
{
    if (m_lsp)
        return;
    m_lsp = new LspManager(this);
    connect(m_lsp, &LspManager::diagnosticsUpdated, this, &MainWindow::applyLspDiagnostics);
    connect(m_lsp, &LspManager::statusChanged, this, [this](const QString &status) {
        if (!status.isEmpty())
            statusBar()->showMessage(status, 4000);
    });
    connect(m_lsp, &LspManager::unavailable, this, [this](const QString &reason) {
        // A missing clangd only disables diagnostics and does not block editing; one status bar notice is enough
        statusBar()->showMessage(reason, 6000);
    });
    connect(m_lsp, &LspManager::serverLog, this, [](const QString &text) {
        qCInfo(lcMainWindow, "clangd: %s", qUtf8Printable(text));
    });
    m_lsp->setProjectRoot(m_projectRoot);
}

void MainWindow::applyLspDiagnostics(const QString &path)
{
    if (!m_lsp)
        return;
    const QString target = QFileInfo(path).absoluteFilePath();
    for (auto it = m_openEditors.constBegin(); it != m_openEditors.constEnd(); ++it) {
        auto *editor = dynamic_cast<CodeEditor *>(it.value());
        if (!editor || QFileInfo(it.key()).absoluteFilePath() != target)
            continue;
        QVector<EditorDiagnostic> mapped;
        const QVector<LspDiagnostic> diagnostics = m_lsp->diagnostics(path);
        mapped.reserve(diagnostics.size());
        for (const LspDiagnostic &diagnostic : diagnostics) {
            EditorDiagnostic item;
            item.startLine = diagnostic.line;
            item.startColumn = diagnostic.character;
            item.endLine = diagnostic.endLine;
            item.endColumn = diagnostic.endCharacter;
            item.severity = diagnostic.severity;
            item.message = diagnostic.message;
            mapped.append(item);
        }
        editor->setDiagnostics(mapped);
        return;
    }
}

namespace {

// LSP character positions are in-line UTF-16 offsets, matching QString indices; convert them to document offsets here.
int lspOffsetForPosition(const QString &text, int line, int character)
{
    int offset = 0;
    int currentLine = 0;
    while (currentLine < line) {
        const int newline = text.indexOf(QLatin1Char('\n'), offset);
        if (newline < 0)
            return text.size();
        offset = newline + 1;
        ++currentLine;
    }
    int lineEnd = text.indexOf(QLatin1Char('\n'), offset);
    if (lineEnd < 0)
        lineEnd = text.size();
    return qBound(offset, offset + character, lineEnd);
}

} // namespace

void MainWindow::renameSymbolAt(CodeEditor *editor, const QString &word, int line, int column)
{
    if (!editor)
        return;
    if (!m_lsp || !m_lsp->isReady()) {
        statusBar()->showMessage(tr("clangd is not ready; cannot rename the symbol"), 4000);
        return;
    }

    bool ok = false;
    const QString newName = QInputDialog::getText(this, tr("Rename symbol"),
                                                  tr("Rename \"%1\" to:").arg(word),
                                                  QLineEdit::Normal, word, &ok)
                                .trimmed();
    if (!ok || newName.isEmpty() || newName == word)
        return;

    const QJsonObject edit = m_lsp->rename(editor->filePath(), line, column, newName);
    const auto editsByFile = LspManager::parseWorkspaceEdit(edit);
    if (editsByFile.isEmpty()) {
        statusBar()->showMessage(tr("clangd returned no applicable rename result"), 5000);
        return;
    }

    int editCount = 0;
    for (auto it = editsByFile.constBegin(); it != editsByFile.constEnd(); ++it)
        editCount += it.value().size();
    if (QMessageBox::question(
            this, tr("Confirm rename"),
            tr("Rename symbol \"%1\" to \"%2\"; this affects %3 files and %4 edits.\nConfirm to"
               " write to disk immediately; Ctrl+Z can undo per file.")
                .arg(word, newName)
                .arg(editsByFile.size())
                .arg(editCount),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
        != QMessageBox::Yes)
        return;

    int appliedFiles = 0;
    QStringList failures;
    for (auto it = editsByFile.constBegin(); it != editsByFile.constEnd(); ++it) {
        const QString absolute = QFileInfo(it.key()).absoluteFilePath();
        QString content = readFileContent(absolute);
        QVector<LspTextEdit> edits = it.value();
        // Replace back to front so earlier offsets stay valid
        std::sort(edits.begin(), edits.end(), [](const LspTextEdit &a, const LspTextEdit &b) {
            if (a.startLine != b.startLine)
                return a.startLine > b.startLine;
            return a.startCharacter > b.startCharacter;
        });
        for (const LspTextEdit &textEdit : edits) {
            const int start = lspOffsetForPosition(content, textEdit.startLine,
                                                   textEdit.startCharacter);
            const int end = lspOffsetForPosition(content, textEdit.endLine,
                                                 textEdit.endCharacter);
            if (end < start)
                continue;
            content.replace(start, end - start, textEdit.newText);
        }
        QString error;
        if (!applyContentToFile(absolute, content, &error, true)) {
            failures << QStringLiteral("%1: %2").arg(absolute, error);
            continue;
        }
        ++appliedFiles;
    }

    if (failures.isEmpty()) {
        statusBar()->showMessage(
            tr("Renamed \"%1\" -> \"%2\"; updated %3 files").arg(word, newName).arg(appliedFiles),
            5000);
    } else {
        QMessageBox::warning(this, tr("Failed to rename some files"), failures.join(QLatin1Char('\n')));
    }
}

