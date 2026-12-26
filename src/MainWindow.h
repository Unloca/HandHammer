// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "Editor.h"
#include "ExternalCommandProvider.h"
#include "FileEditHistory.h"
#include "ImageViewer.h"
#include "IndexBuilder.h"
#include "SessionStore.h"
#include "AiModelStore.h"
#include "CommandAllowList.h"
#include "OpenAiCompatProvider.h"

#include <QHash>
#include <QMainWindow>
#include <QSharedPointer>
#include <QSet>
#include <QVector>

#include <functional>

class QAction;
class QCheckBox;
class QComboBox;
class QDialog;
class QDockWidget;
class QEvent;
class QFileSystemWatcher;
class QFutureWatcherBase;
class QLabel;
class QLineEdit;
class QMenu;
class QListView;
class QPlainTextEdit;
class QProcess;
class QProgressBar;
class QSortFilterProxyModel;
class QStringListModel;
class QTabWidget;
class QTimer;
class QToolBar;
class QTranslator;
class QTreeView;
class QTreeWidget;
class QTreeWidgetItem;

class CodeEditor;
class FlowToolBar;
class KeywordModel;
class AiPanel;
class LspManager;
class AiController;
class MainWindow;

// Offscreen probe entry points: each just forwards to a private slot of MainWindow.
// Applying an 「AI 设置」 save, switching backend, switching model and stopping a request have no public
// entry, so these names are granted on demand (instead of the whole struct), narrowing the exposure
// and avoiding #define private public breaking Qt headers (ODR violation).
void aiProbeApplyExternalConfig(MainWindow &window, const ExternalCommandProvider::Config &config);
void aiProbeSwitchBackend(MainWindow &window, const QString &id);
void aiProbeSwitchModel(MainWindow &window, int index);
void aiProbeSwitchHttpModel(MainWindow &window, const QString &model);
void aiProbeCancelRequest(MainWindow &window);
bool aiProbeConfirmAiSourceSwitch(MainWindow &window, const QString &targetLabel);
// Session-level model-source probe: reads the effective backend/model and triggers one 「继续运行」.
QString aiProbeActiveBackend(const MainWindow &window);
QString aiProbeActiveModel(const MainWindow &window);
void aiProbeResumeRun(MainWindow &window, const QString &runId);

// Result of the 「切换 AI 后端/模型」 confirmation: switch now / create a new session first / cancel
enum class AiSourceSwitchChoice
{
    Switch,
    NewSession,
    Cancel
};

// A confirmation is needed only when the session already has a user question and the reminder is on.
// Kept as a free function so probes can cover it without a modal dialog.
bool aiSourceSwitchNeedsConfirm(bool sessionHasUserMessage, bool confirmEnabled);

// Main window: project tree on the left, code editor in the center, keyword list on the right
class MainWindow : public QMainWindow
{
    Q_OBJECT
    friend void aiProbeApplyExternalConfig(MainWindow &, const ExternalCommandProvider::Config &);
    friend void aiProbeSwitchBackend(MainWindow &, const QString &);
    friend void aiProbeSwitchModel(MainWindow &, int);
    friend void aiProbeSwitchHttpModel(MainWindow &, const QString &);
    friend void aiProbeCancelRequest(MainWindow &);
    friend bool aiProbeConfirmAiSourceSwitch(MainWindow &, const QString &);
    friend void aiProbeRecordAiSource(MainWindow &);
    friend QString aiProbeActiveBackend(const MainWindow &);
    friend QString aiProbeActiveModel(const MainWindow &);
    friend void aiProbeResumeRun(MainWindow &, const QString &);

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Open a directory directly (for command-line arguments); same as "打开目录" in the menu
    void openProjectDirectory(const QString &dir);

    // Test hook for the confirmation dialog: offscreen probes cannot drive a modal, so this replaces the user choice
    using AiSourceSwitchPrompt = std::function<AiSourceSwitchChoice(const QString &, const QString &)>;
    static void setAiSourceSwitchPromptForTest(AiSourceSwitchPrompt prompt);

protected:
    void closeEvent(QCloseEvent *event) override; // handle unsaved changes before closing the window
    bool eventFilter(QObject *watched, QEvent *event) override; // block main-window shortcuts while the AI runs

private slots:
    void openDirectory();                             // pick a directory, load the tree and build the index
    void closeDirectory();                            // close the current directory and clear project/index state
    void openFileDialog();                            // open any file (text or hex chosen automatically)
    void openFile(QTreeWidgetItem *item, int column); // open a file by double-clicking a tree node
    void indexCurrentFile();                          // re-parse the current file with libclang
    void saveCurrentFile();                           // Ctrl+S saves the current editor
    void refreshCurrentFileSymbols();                 // refresh current-file symbols from index data
    void openKeyword(const QModelIndex &index);        // double-click a keyword to navigate
    void openSymbol(QTreeWidgetItem *item, int column); // double-click a current-file symbol to navigate
    void openFileFromList(const QModelIndex &index);    // double-click a file in the list to open it
    void openSearchResult(QTreeWidgetItem *item, int column); // double-click a search result to navigate
    void gotoDefinition(const QString &word);           // context menu: go to definition
    void gotoPrototype(const QString &word);            // context menu: go to prototype
    void findCallers(const QString &word);              // context menu: find callers
    void navigateBack();                                // toolbar: back to the previous location
    void navigateForward();                             // toolbar: forward to the next location
    void showTreeContextMenu(const QPoint &pos);        // project tree context menu
    void showTabContextMenu(const QPoint &pos);         // tab context menu (close / others / right / all)
    void runSearch();                                   // toolbar: full-text search
    void searchAction();                                // F3: jump by scope or run a project-wide search
    void findPreviousInEditor();                        // F4: jump to the previous match in this file
    void findNextInEditor();                            // F3: jump to the next match in this file
    void focusSearchEdit();                             // Ctrl+F: focus the "搜索内容" edit box
    // Find and select one match in the current text editor (forward=false goes back; both wrap)
    // fromLine>0 starts at that line (for search results); 0 starts at the cursor
    bool findTextInEditor(const QString &text, bool forward, int fromLine = 0);
    // Search result: open the hit file and select/highlight the match (as with F3)
    void revealSearchHit(const SearchHit &hit, const QString &text);
    void showReplaceDialog();                           // toolbar: replace
    void gotoLineDialog();                              // toolbar: go to line
    void toggleEditorMode();                            // toolbar: text/hex editor switch
    void toggleWordWrap(bool enabled);                  // view: word wrap toggle
    void openInExternalBrowser();                       // toolbar: open the current HTML externally
    void formatCurrentCode();                           // toolbar: format the current code with astyle
    void showAiPanel();                                 // switch to the "AI 助手" tab on the right
    void sendAiRequest();                               // AI panel: send the current prompt to the backend
    void cancelAiRequest();                             // AI panel: stop the running request
    void setAiBusy(bool busy);                          // while running, freeze all but 「停止」 and block shortcuts
    void explainSelectionWithAi();                      // prefill the AI prompt with the selected code
    void showAiSettings();                              // AI: configure the external command
    void showAiHttpSettings();                          // AI: configure the OpenAI-compatible endpoint
    // AI: apply the external command config (entered after 「设置」 saves; command/path/model change = source change)
    void applyAiExternalConfig(const ExternalCommandProvider::Config &config);
    void switchAiBackend(const QString &id);            // AI: switch backend (external / openai)
    void switchAiModel(int index);                      // AI: switch 「AI 后端」 (TRAE CLI / API profile)
    void switchAiHttpModel(const QString &model);       // AI: switch the model under the current API profile
    // Confirm first when there is request history; true means continue (a session may be created)
    bool confirmAiSourceSwitch(const QString &targetLabel);
    void showAiHistory();                               // AI: view edit history and roll back
    void showWorkspaceCheckpoints();                    // AI: workspace checkpoint rollback
    void showResumeRuns();                              // AI: list and continue suspended runs
    void resumeAiRun(const QString &runId);             // AI: resume from a run snapshot
    void notifyResumableRuns();                         // after opening a project, report resumable runs
    void showCommandAllowList();                        // AI: view and prune the command allow list
    void runVerification();                             // AI: one-click build + CTest (build dir auto-detected)

private:
    // Navigation location: used for the forward/back history
    struct NavLocation
    {
        QString file;
        int line = 1;
        int column = 0; // 0-based column
    };

    // Directory session: tabs plus cursor and editor mode to restore when the directory reopens
    struct SessionFile
    {
        QString file; // path relative to the project root; files outside it keep an absolute path
        int line = 1;
        int column = 0;
        int scroll = 0;   // vertical scroll bar position (the first visible line)
        int textTop = -1; // byte offset of the first visible line in text mode, -1 when unrecorded
        int hexTop = -1;  // byte offset of the first visible line in hex mode, -1 when unrecorded
        bool hex = false;
    };

    // Recently opened directories: first and most recent open time
    using RecentDirEntry = SessionStore::RecentDirEntry;

    // Result of the background freshness check: detectChanges stats every file and takes seconds on
    // a big index, so it runs on a worker thread with the baseline backfill; the UI thread decides after
    struct FreshnessProbe
    {
        IndexChanges changes;              // modified/deleted/added (added is scanned separately by findNewFiles)
        QHash<QString, FileStat> stats;    // backfilled mtime/size baseline (valid when statsComputed is true)
        bool statsComputed = false;
        bool canceled = false;             // cancelled on directory/window close: discard the result
    };

    void recordNavigation(const QString &relativeFile, int line, int column); // record one navigation location
    void recordCurrentPosition();                                 // record the current editor cursor position
    void saveSession();                                           // save the session for the current directory
    void restoreSession(const QString &root);                     // restore the session (tabs/cursor/mode)
    void saveDockLayout(const QString &root);                     // save both side panel widths for this directory
    void restoreDockLayout(const QString &root);                  // restore both side panel widths
    void updateNavActions();                                      // refresh back/forward enabled state
    void updateFormatActionState();                               // refresh the "代码整理" action state
    void updateFileActionsState();                                // refresh "保存文件/关闭文件" enabled state
    void updateAiActionsState();                                  // refresh "修改历史/解释选中代码" enabled state
    void refreshAiCommandMenu();                                  // rebuild the 「自定义命令」 submenu
    // Roll back to a workspace checkpoint: take a safety snapshot, then restore and reload clean tabs;
    // with truncateConversation (chat entry point) the conversation is truncated to that request too.
    void restoreWorkspaceCheckpoint(const QString &id, bool truncateConversation);
    // clangd LSP: diagnostics reach the editor; hover/completion/rename use synchronous requests
    void setupLsp();
    void applyLspDiagnostics(const QString &path);
    void renameSymbolAt(CodeEditor *editor, const QString &word, int line, int column);
    void startNextVerificationStep();                             // one-click verify: run the next queued command
    void updateToolbarState();                                    // grey out toolbar items by project/file state
    void updateToggleActionText();                                // refresh "HEX/TXT/图片" and "原图/预览" labels
    void toggleImageZoom();                                       // image: F9 toggles fit-window and 1:1
    void updateIndexActionState();                                // refresh the two "索引" menu items' state and text
    void updateTabTitle(QWidget *editor);                         // refresh the tab title (incl. the "modified" mark)
    void installTabCloseButton(int index);                        // create a light-grey close button for a new tab
    void updateTabCloseButtons();                                 // only the current tab shows a close button
    // Handle unsaved changes before closing: false means the user cancelled
    bool maybeSaveEditor(IEditor *editor);
    // Close the given tab (prompting for unsaved changes): false means the user cancelled, tab stays
    bool closeTabAt(int index);
    // Close a set of tabs: ask per tab (any cancel aborts all), then close them together
    bool closeTabs(const QVector<QWidget *> &pages);
    // Search scope: decides which files (relative paths) take part in the search
    QStringList filesForSearchScope(const QString &scope, QString *error) const;
    void buildTree(const QString &root);
    // Lazy loading: enumerate only the direct children of dirPath; subdirectories load on expand
    void addTreeChildren(QTreeWidgetItem *parent, const QString &dirPath);
    // Expand behavior of a new directory node: arrow when non-empty, watch empty ones, mark from the index
    void prepareTreeDirItem(QTreeWidgetItem *dirItem, const QString &dirPath);
    // Stamp the 「已索引 / 部分索引」 marks from the current index set when a node is created or expanded
    void applyDirMarkFor(const QString &dirPath);
    // Live tree refresh: watch expanded project directories and sync after add/remove/modify
    void startProjectWatcher(const QString &root);
    void stopProjectWatcher();
    void watchTreeDir(const QString &dirPath);
    void unwatchTreeDir(const QString &dirPath);
    // Q_INVOKABLE: the lazy-tree regression probe triggers one "sync with disk" refresh by path,
    // so it does not depend on inotify timing (see verification/tree_lazy/tree_lazy_probe.cpp)
    Q_INVOKABLE void refreshTreeDir(const QString &dirPath);
    void removeTreeItem(QTreeWidgetItem *item);
    void onTreeItemExpanded(QTreeWidgetItem *item);
    void onTreeItemCollapsed(QTreeWidgetItem *item);
    void onProjectDirChanged(const QString &path);
    void flushTreeRefresh();
    QWidget *editorFor(const QString &path); // open (or reuse) a tab and return its QWidget
    // hexMode: -1 auto-detect (binary uses hex), 0 force text, 1 force hex
    QWidget *openEditor(const QString &path, int hexMode);
    // Attach a fully loaded editor to the tab bar (close button plus per-type signal connections)
    QWidget *registerEditorTab(const QString &path, IEditor *editor);
    // Common exit when an image cannot be decoded: offer hex view; true means the user agreed
    bool promptOpenImageAsHex(const QString &path, const QString &reason);
    // Open the file with the system default application; false means no handler is available
    bool openWithSystemApp(const QString &path);
    CodeEditor *currentEditor() const;
    void startIndexing();                    // build the keyword index on a worker thread
    void startIndexingInternal(bool resume); // continue from the last unfinished position when resume is true
    void startAddDirectoryIndex(const QString &relativeDir, const QStringList &relativeFiles,
                                bool resume); // background job for "添加索引" (streams into the resume file)
    void resolvePendingIndex();              // finish an unfinished "添加索引" job from last time
    void loadDiskIndex();                    // on open, only load the index on disk (no rebuild)
    // Background scan of project files and include dirs (slow on big trees, must not run on the UI thread)
    void prepareProjectScans(const QString &root);
    void updateStatusLabel();                // bottom-right status: index > project scan > libclang version
    void setIndexing(bool on);               // toggle the "indexing" state and dependent actions
    void startIndexProgress();               // switch the progress bar to determinate and start polling
    void stopIndexProgress();                // stop polling
    IndexBuilder::ProgressFn progressReporter() const; // progress callback handed to the background job
    void useKeywords(const QVector<KeywordRecord> &records); // refresh the right list from keywords
    void setProjectFiles(const QStringList &files);          // set the data source of the file list
    // Completion: candidates by prefix from the sorted keyword index (same file, same case, short first)
    QStringList completionCandidates(const QString &prefix, const QString &filePath,
                                     int limit) const;
    // Completion: object is the variable before . or ->; resolve its struct members from the index
    QStringList memberCandidates(const QString &object, const QString &prefix,
                                 const QString &filePath, int limit) const;
    // Completion: after obj.member =, infer constants assignable to that member from project sources
    QStringList memberValueCandidates(const QString &object, const QString &member,
                                      const QString &prefix, const QString &filePath,
                                      int limit);
    // Background scan of project sources for assignment candidates (cached; popup refreshed after)
    void requestMemberValueScan(const QString &key, const QString &object,
                                const QString &member, const QString &filePath);
    void revealLocation(const QString &relativeFile, int line, int column = 0); // open and jump to line/column
    void showSearchResults(const QString &word, const QVector<SearchHit> &hits);
    // Replace the next match after the cursor in the current file (undoable)
    void replaceNextInCurrentFile(const QString &find, const QString &replace,
                                  bool caseSensitive, bool wholeWord);
    // Replace all matches in the given scope and refresh the index of affected files
    void replaceAllInScope(const QString &find, const QString &replace, const QString &scope,
                           bool caseSensitive, bool wholeWord);
    void jumpToSymbol(const QString &word, bool preferPrototype); // jump on a unique hit, list choices otherwise
    // When the index lacks the field, resolve the member from obj.member / obj->member on this line
    bool jumpToMemberDefinition(const QString &word);
    bool projectHasIndex() const;                            // whether an index file exists for this directory
    bool currentFileIndexed() const;                         // whether the current editor's file is in the index
    // Re-parse one file and replace its index record; force ignores "indexed files only" (explicit create)
    void reindexFile(const QString &path, bool persist, bool force = false);
    void removeFileFromIndex(const QString &absolute);       // drop a deleted file from the index
    void deleteAiCreatedFile(const QString &absolute);       // delete an AI-created file (tab and history too)
    void persistIndex();                                     // write the index out (keywords + file list + dirs)
    void checkIndexFreshness();                              // compare baseline with disk; ask, then update
    // Freshness probe wrap-up on the UI thread: backfill baselines / decide on the scan / show the dialog
    void handleFreshnessProbe(const FreshnessProbe &probe);
    // New-file scans are expensive: scan in the background first, then ask once additions are confirmed
    void startNewFileScan(const IndexChanges &changes);
    // Incremental update for external modify/delete/add: re-parse changed files in the background, merge
    void autoRefreshIndex(const IndexChanges &changes);
    bool confirmIndexRefresh(const IndexChanges &changes) const; // stale-index update confirmation
    bool checkIndexFreshnessPromptNeeded(const IndexChanges &changes,
                                         const QString &signature); // repeat suppression + modal-state guard
    QString indexFreshnessSignature(const IndexChanges &changes) const; // suppression key for a batch

    Q_INVOKABLE void addDirectoryToIndex(const QString &dirPath); // context menu "添加索引": add the directory
    void removeDirectoryFromIndex(const QString &dirPath);   // context menu "删除该目录索引": drop that directory
    Q_INVOKABLE void clearProjectIndex();                    // context menu "清空工程索引": delete index and symbols
    void mergeDirectoryIndex(const QString &relativeDir, const QStringList &relativeFiles,
                             const QVector<KeywordRecord> &added); // merge the directory index and persist it
    void applyIndexedDirMark(const QString &dirPath, bool indexed); // add/remove the "已索引" tree mark
    void applyPartialIndexedDirMark(const QString &dirPath, bool partial); // add/remove the "部分索引" mark
    void refreshIndexedDirMarks();                                  // refresh all marks from m_indexedDirs
    // Mark/unmark the directory being indexed: a hint by the tree node, full path in the status bar
    void setIndexingTarget(const QString &dirPath);
    void clearIndexingTarget();
    QString relativeDirOf(const QString &path) const;               // path -> directory under root (empty at root)

    void rememberRecentDir(const QString &dir);   // record/update a recently opened directory
    QVector<RecentDirEntry> loadRecentDirs() const;
    void saveRecentDirs(const QVector<RecentDirEntry> &entries) const;
    void rebuildRecentMenu();                     // rebuild the "最近打开的目录" submenu
    void openRecentDir(const QString &dir);       // open one of the recent directories
    void showAllRecentDirs();                     // "更多...": list all entries to choose from

    // i18n: applyLanguage switches language and refreshes the UI; retranslateUi resets all visible text
    static QString currentLanguageFromSettings();
    void installTranslators(const QString &code);
    void applyLanguage(const QString &code);
    void retranslateUi();
    void applySymbolFilter();                     // show/hide current-file symbol items by the filter box

    // AI: read/write the external command config and assemble a request (with selection / file context)
    ExternalCommandProvider::Config loadAiConfig() const;
    void saveAiConfig(const ExternalCommandProvider::Config &config) const;
    OpenAiCompatProvider::Config loadHttpAiConfig() const;
    void saveHttpAiConfig(const OpenAiCompatProvider::Config &config) const;
    // Write the given model's connection info into the HTTP backend (modelOverride only restores sessions)
    void applyAiModel(int index, const QString &modelOverride = QString());
    // Server reported a context overflow: suggest the measured window size; persist on confirm
    void handleAiContextOverflow(int estimatedTokens, int configuredTokens);
    void refreshAiModelCombo();                                       // rebuild the AI panel model combo
    void applyAiBackend();                                            // select the current backend from m_aiBackend
    // Effective AI source label (backend + profile name / external command + model id, no endpoint or key)
    QString aiSourceLabel() const;
    // Compute a source label for the given profile/model, used by 「切换到」 in the confirmation dialog
    QString aiSourceLabelForProfile(int profileIndex, const QString &modelOverride) const;
    QString aiSourceLabelForExternal(const QString &modelOverride) const;
    // Record a source boundary before sending (deferred merge): write a line only when the source differs
    // from the last request; zero net change writes none; the first question writes 「AI 后端：…」.
    void recordAiSourceForRequest();
    // Save/restore the model a session used last: capture before sending, restore after switching sessions
    void captureSessionAiSource();
    void restoreSessionAiSource(const QString &sessionId);
    void updateAiSandboxOption();                     // refresh the sandbox switch by backend/request mode
    void updateAiCliModelOption();                    // refresh the built-in model combo when TRAE CLI is picked
    // traecli runs lsb_release -a to probe the distro; killing it closes its output pipe, so lsb_release
    // hits BrokenPipe and pops a crash dialog. Read-only probes are detached and left to finish.
    static void detachProbeProcess(QProcess *process);
    void applyAiTraecliModel(const QString &model);   // panel model changed: write back to config and persist
    // Restore a session's CLI model on switch: memory config only, no global default write
    void applyAiTraecliModelQuiet(const QString &model);
    void applyAiSandboxMode(const QString &mode);     // panel sandbox level changed: write back and persist
    // External command backend (traecli) login check: pass through once verified; otherwise query
    // asynchronously and call onReady, never blocking the UI thread; guide login when signed out.
    void ensureExternalAiReady(const std::function<void()> &onReady);
    // Actually send the request after the login check (assemble context, write session, hand to AiController)
    void startAiRequest(const QString &prompt);
    CodeEditor *openEditorFor(const QString &absolute) const;         // editor already open on this file
    QString readFileContent(const QString &absolute) const;           // current content (editor first, then disk)
    // Write content and rebuild the index; saveImmediately saves inside the editor (keeps the undo stack)
    bool applyContentToFile(const QString &absolute, const QString &content, QString *error,
                            bool saveImmediately = false);

    QTranslator *m_translator = nullptr;   // this app's translation (loaded for the current language)
    QTranslator *m_qtTranslator = nullptr; // Qt's own string translation (best effort)
    QString m_language;                    // current language code: "cn" / "en" / "es" / "pt"

    QTreeWidget *m_projectTree = nullptr;   // left: project tree
    QTabWidget *m_tabs = nullptr;           // center: editor area
    QTabWidget *m_sideTabs = nullptr;       // right panel (AI assistant / keywords / files / symbols / search)
    QTreeWidget *m_symbolTree = nullptr;    // right: current-file symbols
    QLineEdit *m_symbolFilter = nullptr;    // right: current-file symbol filter box
    QLineEdit *m_keywordFilter = nullptr;   // right: keyword filter box
    QTreeView *m_keywordView = nullptr;     // right: keyword list
    KeywordModel *m_keywordModel = nullptr;
    QSortFilterProxyModel *m_keywordProxy = nullptr;
    QLineEdit *m_fileFilter = nullptr;      // right: file filter box
    QListView *m_fileView = nullptr;        // right: file list
    QStringListModel *m_fileModel = nullptr;
    QSortFilterProxyModel *m_fileProxy = nullptr;
    QTreeWidget *m_searchTree = nullptr;    // right: search results (find callers)
    bool m_suppressPanelPersist = false;    // programmatic panel switches do not write the "last panel" setting

    QLabel *m_statusLabel = nullptr;
    int m_scanTasks = 0;                     // running project scans (may overlap across directory switches)
    QTimer *m_scanProgressTimer = nullptr;   // poll scan progress (worker threads must not touch widgets)
    QSharedPointer<IndexBuilder::ProgressCounter> m_scanProgressState;
    QVector<QSharedPointer<IndexBuilder::CancelFlag>> m_scanCancels;   // running scans, cancellable
    QVector<QSharedPointer<IndexBuilder::CancelFlag>> m_searchCancels; // running searches, cancellable
    bool m_closeAfterScan = false;           // close the window once the scans are cancelled
    QLabel *m_indexDirLabel = nullptr;       // status bar: full path of the directory being indexed
    QLabel *m_indexFreshLabel = nullptr;     // status bar: stale-index hint (external file changes)
    QString m_indexingDir;                   // directory being indexed (absolute path, empty for none)
    QProgressBar *m_indexProgress = nullptr;
    QTimer *m_indexProgressTimer = nullptr;  // poll background progress (worker threads must not touch widgets)
    QSharedPointer<IndexBuilder::ProgressCounter> m_indexProgressState;
    QSharedPointer<IndexBuilder::CancelFlag> m_indexCancel; // cooperatively cancel the running index job
    QFutureWatcherBase *m_activeIndexWatcher = nullptr;     // running index job (waited on at close)
    bool m_closeAfterIndex = false;                         // close the window once indexing is cancelled
    bool m_aiBusy = false;                                  // AI request in flight: all but 「停止」 is frozen
    bool m_aiPreparing = false;                             // login check running: not yet handed to AiController
    QString m_aiLoginVerifiedCli;                           // traecli path confirmed logged in (in-process cache)
    QProcess *m_loginCheckProcess = nullptr;                // login status query in flight
    QProcess *m_traecliModelsProcess = nullptr;             // `traecli models` read in flight
    bool m_shortcutGuard = false;                           // whether the shortcut blocker (AI runs) is installed
    QTimer *m_freshnessTimer = nullptr;                      // periodic check for external changes and new files
    // The freshness check (stat per file) takes seconds on a big index: run it on a worker thread so the
    // UI thread is not frozen every 60 seconds; the dialog only appears back on the UI thread
    QFutureWatcherBase *m_freshnessDetectWatcher = nullptr;
    QSharedPointer<IndexBuilder::CancelFlag> m_freshnessDetectCancel;
    bool m_freshnessDetectRunning = false;
    bool m_freshnessDetectPending = false;                   // triggered again while running: rerun afterwards
    QFutureWatcherBase *m_autoRefreshWatcher = nullptr;      // running automatic incremental update job
    QSharedPointer<IndexBuilder::CancelFlag> m_autoRefreshCancel;
    bool m_autoRefreshRunning = false;
    QFutureWatcherBase *m_freshnessScanWatcher = nullptr;    // running new-file scan job
    QSharedPointer<IndexBuilder::CancelFlag> m_freshnessScanCancel;
    bool m_freshnessScanRunning = false;
    bool m_freshnessPromptOpen = false;                      // index update dialog showing (prevents modal reentry)
    QString m_declinedRefreshSignature;                      // suppress the same batch after the user said no
    bool m_declinedScanOnly = false;                         // the suppressed prompt was "new files" (no modify/delete)
    QStringList m_declinedAdded;                             // rejected new files, reused by the next check
    qint64 m_lastNewFileScanMs = 0;                          // last new-file scan time (throttles tree walks)
    quint64 m_indexGeneration = 0;                           // index change generation: drops stale auto-updates

    QToolBar *m_navBar = nullptr;       // top navigation toolbar
    FlowToolBar *m_navBarFlow = nullptr; // toolbar content: wraps automatically to the width
    QAction *m_backAction = nullptr;    // back
    QAction *m_forwardAction = nullptr; // forward
    QLineEdit *m_searchEdit = nullptr;  // toolbar: search text
    QComboBox *m_searchScope = nullptr; // toolbar: search scope
    QCheckBox *m_searchCase = nullptr;  // toolbar: case sensitive
    QCheckBox *m_searchWholeWord = nullptr; // toolbar: whole word
    QCheckBox *m_autoWorkspaceCheck = nullptr; // toolbar: auto-save workspace (reopen last directory on start)
    QAction *m_searchAction = nullptr;  // toolbar: search (F3)
    QAction *m_findPrevAction = nullptr; // F4: previous match
    QAction *m_focusSearchAction = nullptr; // Ctrl+F: focus the "搜索内容" box (shortcut only, not on the toolbar)
    QAction *m_replaceAction = nullptr; // toolbar: replace
    QAction *m_gotoAction = nullptr;    // toolbar: go to line
    QAction *m_toggleAction = nullptr;      // toolbar: text/hex and image/hex toggle
    QAction *m_imageZoomAction = nullptr;   // toolbar: image original/preview toggle (image tabs only)
    QAction *m_browserAction = nullptr;     // toolbar: open HTML in an external browser (HTML files only)
    QAction *m_formatAction = nullptr;  // toolbar: code formatting (astyle)
    QString m_astylePath;               // astyle executable path, empty when not installed
    bool m_indexing = false;            // whether indexing runs (disables "添加索引" and friends)
    QDockWidget *m_projectDock = nullptr; // left dock (project)
    QDockWidget *m_sideDock = nullptr;    // right dock (panels)
    QMenu *m_fileMenu = nullptr;          // File menu
    QMenu *m_viewMenu = nullptr;          // View menu
    QMenu *m_indexMenu = nullptr;         // Index menu
    QMenu *m_languageMenu = nullptr;      // Language menu
    QAction *m_openDirAction = nullptr;   // File: open directory...
    QAction *m_closeDirAction = nullptr;  // File: close directory
    QAction *m_openFileAction = nullptr;  // File: open file...
    QAction *m_closeFileAction = nullptr; // File: close file (Ctrl+W)
    QAction *m_saveAction = nullptr;      // File: save
    QAction *m_quitAction = nullptr;      // File: quit
    QAction *m_reindexAction = nullptr;   // Index: reindex the current file
    QAction *m_rebuildIndexAction = nullptr; // Index: rebuild the project index
    QAction *m_wordWrapAction = nullptr;  // View: word wrap
    QAction *m_langZhAction = nullptr;       // Language: 简体中文
    QAction *m_langEnAction = nullptr;       // Language: English
    QAction *m_langEsAction = nullptr;       // Language: Español
    QAction *m_langPtAction = nullptr;       // Language: Português
    QMenu *m_recentMenu = nullptr;      // File menu: recent directories
    QMenu *m_aiMenu = nullptr;          // AI menu
    QMenu *m_aiBackendMenu = nullptr;   // AI menu: backend switch submenu
    QAction *m_aiPanelAction = nullptr;       // AI: AI assistant
    QAction *m_aiExplainAction = nullptr;     // AI: explain selected code
    QAction *m_aiHistoryAction = nullptr;     // AI: edit history
    QMenu *m_aiCommandMenu = nullptr;         // AI: custom commands (project-level .md templates)
    QAction *m_workspaceCheckpointAction = nullptr; // AI: checkpoint rollback
    QAction *m_aiResumeAction = nullptr;            // AI: continue an unfinished run
    QAction *m_aiSettingsAction = nullptr;    // AI: settings
    QAction *m_aiHttpSettingsAction = nullptr;    // AI: settings (OpenAI-compatible endpoint)
    QAction *m_aiCommandAllowListAction = nullptr; // AI: command allow list...
    QAction *m_verifyAction = nullptr;             // AI: verify changes (build / tests)
    // One-click verify: run cmake --build and ctest from a queue, streaming output into the dialog
    QDialog *m_verifyDialog = nullptr;
    QPlainTextEdit *m_verifyLog = nullptr;
    QProcess *m_verifyProcess = nullptr;
    QVector<QStringList> m_verifyCommands;
    QStringList m_verifyWorkDirs;
    int m_verifyIndex = 0;
    bool m_verifyFailed = false;
    QAction *m_aiBackendExternalAction = nullptr; // AI backend: external command
    QAction *m_aiBackendHttpAction = nullptr;     // AI backend: OpenAI-compatible endpoint
    AiPanel *m_aiPanel = nullptr;             // right: AI assistant panel
    LspManager *m_lsp = nullptr;              // clangd diagnostics and symbol actions (degrades to empty)
    AiController *m_aiController = nullptr;   // AI backend lifecycle and session entry
    ExternalCommandProvider *m_externalProvider = nullptr; // backend one: external command (not owned)
    OpenAiCompatProvider *m_httpProvider = nullptr;        // backend two: OpenAI-compatible endpoint (not owned)
    AiModelStore m_aiModels;                  // user-configured model list and current choice
    QString m_aiBackend;                      // current backend id: "external" / "openai"
    QString m_lastAiSourceLabel;              // source label at the last request: deferred-merge base
    // Usage incrementally reported by the external backend while running: the final usage is the
    // whole-segment total, so accounting must subtract this to avoid double counting
    int m_usageProgressPrompt = 0;
    int m_usageProgressCompletion = 0;
    int m_usageProgressCached = 0;
    QSet<QString> m_contextOverflowPrompted;  // "profile|model|window" combos already warned about
    QStringList m_traecliModels;              // cache of `traecli models`
    QString m_traecliModelsFor;               // traecli path the cache belongs to; re-read on command change
    FileEditHistory m_editHistory;            // file edit history (AI edits and rollbacks are archived)
    CommandAllowList m_commandAllowList;      // AI command allow list (session-scoped + permanent per project)
    QDialog *m_replaceDialog = nullptr; // replace dialog (modeless, created lazily and reused)
    QLineEdit *m_replaceFindEdit = nullptr; // "find" input of the replace dialog
    QVector<NavLocation> m_navHistory; // navigation location history
    int m_navIndex = -1;               // current index into the history
    bool m_navRestoring = false;       // replaying history; avoids duplicate recording

    QString m_projectRoot;
    QStringList m_includeDirs; // auto-detected include dirs, reused for single-file reparse
    bool m_includeDirsReady = false; // whether include-dir detection finished (auto reparse waits for it)
    QHash<QString, IEditor *> m_openEditors;
    // Byte offset of the first visible line per mode, so switching modes restores that view
    QHash<QString, int> m_textTopOffsets;
    QHash<QString, int> m_hexTopOffsets;
    // Cursor byte offset for the hex view: switching back from an image has no cursor to rely on
    QHash<QString, int> m_hexCursorOffsets;
    // Remember zoom and scroll position before an image switches to hex, restore on the way back
    QHash<QString, ImageViewState> m_imageViewStates;

    QStringList m_projectFiles;                       // files taking part in the index (right file list)
    QStringList m_indexedDirs;                        // subdirectories with "添加索引" (relative to m_projectRoot)
    QHash<QString, QTreeWidgetItem *> m_dirItems;     // absolute dir path -> tree node, for fast mark refresh
    QSet<QString> m_treeLoadedDirs;                   // directories whose direct children were listed (lazy)
    QFileSystemWatcher *m_fsWatcher = nullptr;        // watch expanded project dirs, refresh the tree live
    QSet<QString> m_watchedDirs;                      // registered watch dirs, avoids rebuilding directories()
    QTimer *m_treeRefreshTimer = nullptr;             // coalesces bursts of directory changes
    QSet<QString> m_dirtyTreeDirs;                    // directories waiting to be synced with disk
    bool m_restoringTreeExpansion = false;            // suppress expand/collapse callbacks while restoring
    QTreeWidgetItem *dirItemFor(const QString &dirPath) const; // tree node for an absolute path (root included)
    QSet<QString> m_markedDirs;                       // directories marked "已索引" (absolute paths)
    QSet<QString> m_partialMarkedDirs;                // directories marked "部分索引" (absolute paths)
    bool m_projectFullyIndexed = false;               // whether the index covers the whole project
    QHash<QString, FileStat> m_indexFileStats;        // mtime/size baseline per indexed file (v5)
    qint64 m_lastFreshnessCheckMs = 0;                // last freshness check (throttles watcher jitter)
    QVector<KeywordRecord> m_keywords;                // all keywords (from the index)
    QHash<QString, QVector<int>> m_keywordRowsByFile; // file -> keyword indices, avoids full scans on switch
    QHash<QString, QVector<int>> m_keywordRowsByName; // name -> keyword indices, backs "go to definition"
    QHash<QString, QStringList> m_memberValueCache;   // object.member -> RHS candidates, avoids rescans
    QSet<QString> m_valueScansInFlight;               // "object.member" scans in flight, avoids duplicates
};

#endif // MAINWINDOW_H
