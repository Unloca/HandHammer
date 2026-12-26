// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiPanel.h"

#include "AgentLoop.h"
#include "EmojiFont.h"
#include "MarkdownRenderer.h"
#include "SafeFileWriter.h"
#include "TraceExport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPaintEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStandardPaths>
#include <QSplitter>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// Auto-approval notices are no longer written into the session one by one: each tool call's trace already
// carries an approval field for later review, and per-item notices turn the session into a log (one answer
// produced 29 notices, 27 of them 「已放行…」). Manually confirmed commands have a dialog already.
bool isAutoApprovalNotice(const QString &text)
{
    // These notices are emitted through tr() in CommandRunner, so their wording follows the
    // UI language. Match by the prefix (the part before the first placeholder) of the
    // translation in the current language instead of relying on the English source text.
    static const char *const sources[] = {
        "All commands allowed (except destructive ones): %1",
        "Allowed automatically by the command allow list: %1",
        "Low-risk command allowed automatically (%1): %2",
        "Allowed a python call already confirmed in this session: %1",
    };
    for (const char *source : sources) {
        QString translated = QCoreApplication::translate("CommandRunner", source);
        if (translated.isEmpty())
            translated = QString::fromUtf8(source);
        const int placeholder = translated.indexOf(QLatin1Char('%'));
        const QString prefix = placeholder > 0 ? translated.left(placeholder) : translated;
        if (!prefix.isEmpty() && text.startsWith(prefix))
            return true;
    }
    return false;
}

// 「已切换 AI 后端」 notice: new records carry a stable tag; old ones have none, so fall back to language prefixes
bool isSourceSwitchNotice(const AiSessionMessage &message)
{
    if (message.role != QLatin1String("notice"))
        return false;
    if (message.tag == QLatin1String("source-switch"))
        return true;
    static const QStringList legacyPrefixes{
        QStringLiteral("已切换 AI 后端："),
        // Source markers written by the older 「会话第一问」, plus the equivalent text still written today
        QStringLiteral("AI 来源："),
        QStringLiteral("AI 后端："),
        QStringLiteral("AI backend switched:"),
        QStringLiteral("Backend de IA cambiado:"),
        QStringLiteral("Backend da IA alterada:"),
    };
    for (const QString &prefix : legacyPrefixes) {
        if (message.text.startsWith(prefix))
            return true;
    }
    return false;
}

// Display text for one trace: summary is the collapsed one-liner, details the expanded breakdown.
struct ToolTraceText
{
    QString name;
    QString summary;
    QString details; // escaped HTML, lines separated by <br>
};

ToolTraceText describeToolTrace(const QJsonObject &event)
{
    ToolTraceText trace;
    trace.name = event.value(QStringLiteral("executed")).toString();
    if (trace.name.isEmpty())
        trace.name = event.value(QStringLiteral("tool")).toString();

    const QString path = event.value(QStringLiteral("path")).toString();
    // Storage marks omissions with 「…(截断)」; the UI keeps only the ellipsis so it is not read as a failure.
    auto tidyExcerpt = [](QString text) {
        text.replace(QStringLiteral("…(按预算截断)"), QStringLiteral("…"));
        text.replace(QStringLiteral("…(截断)"), QStringLiteral("…"));
        return text;
    };
    const QString args = tidyExcerpt(event.value(QStringLiteral("args")).toString().simplified());
    const QJsonValue added = event.value(QStringLiteral("added_lines"));
    const QJsonValue removed = event.value(QStringLiteral("removed_lines"));
    const bool cached = event.value(QStringLiteral("cached")).toBool();
    const qint64 elapsed = event.value(QStringLiteral("elapsed_ms")).toVariant().toLongLong();
    // A missing result_bytes means an unknown size (e.g. file_change without a diff), never 0 B
    const bool hasBytes = event.contains(QStringLiteral("result_bytes"));
    const int bytes = event.value(QStringLiteral("result_bytes")).toInt();
    const bool truncated = event.value(QStringLiteral("truncated")).toBool();
    const bool backgrounded = event.value(QStringLiteral("backgrounded")).toBool();
    const bool ok = event.value(QStringLiteral("ok")).toBool(true);
    const bool noTests = event.value(QStringLiteral("no_tests")).toBool();
    const QString buildDir = event.value(QStringLiteral("build_dir")).toString();
    const QString error = tidyExcerpt(event.value(QStringLiteral("error")).toString().simplified());
    const QJsonValue exitCode = event.value(QStringLiteral("exit_code"));
    const bool timedOut = event.value(QStringLiteral("timed_out")).toBool();
    QString failure;
    if (!ok) {
        if (!error.isEmpty())
            failure = error;
        else if (timedOut)
            failure = AiPanel::tr("Command timed out");
        else if (exitCode.isDouble())
            failure = AiPanel::tr("Command exited with code %1").arg(exitCode.toInt());
        else
            failure = AiPanel::tr("Unknown error");
    }

    QStringList parts;
    if (!path.isEmpty()) {
        QString change = path;
        if (added.isDouble() || removed.isDouble())
            change += QStringLiteral(" +%1/-%2").arg(added.toInt()).arg(removed.toInt());
        parts << change;
    }
    if (!args.isEmpty() && args != path)
        parts << args;
    if (cached)
        parts << AiPanel::tr("Cache");
    if (elapsed >= 0)
        parts << AiPanel::tr("%1 ms").arg(elapsed);
    if (hasBytes)
        parts << (bytes >= 1024 ? AiPanel::tr("%1 KB").arg(bytes / 1024.0, 0, 'f', 1)
                                : AiPanel::tr("%1 B").arg(bytes));
    if (backgrounded)
        parts << AiPanel::tr("Running in background");
    if (truncated)
        parts << QStringLiteral("…");
    trace.summary = parts.join(QStringLiteral(" · "));
    if (noTests)
        trace.summary += AiPanel::tr(" · No tests found (0 suites)");
    else if (!ok)
        trace.summary += AiPanel::tr(" · Failed: %1").arg(failure);

    QStringList details;
    auto addDetail = [&details](const QString &label, const QString &value) {
        if (!value.isEmpty())
            details << AiPanel::tr("%1: %2").arg(label, value.toHtmlEscaped());
    };
    addDetail(AiPanel::tr("Tool"), trace.name);
    if (!path.isEmpty())
        addDetail(AiPanel::tr("Path"), path);
    if (!args.isEmpty())
        addDetail(AiPanel::tr("Arguments"), args);
    if (added.isDouble() || removed.isDouble())
        addDetail(AiPanel::tr("Lines"),
                  QStringLiteral("+%1 / -%2").arg(added.toInt()).arg(removed.toInt()));
    addDetail(AiPanel::tr("Cache"), cached ? AiPanel::tr("Yes") : AiPanel::tr("No"));
    if (elapsed >= 0)
        addDetail(AiPanel::tr("Elapsed"), AiPanel::tr("%1 ms").arg(elapsed));
    if (hasBytes)
        addDetail(AiPanel::tr("Result"), bytes >= 1024
                                           ? AiPanel::tr("%1 KB").arg(bytes / 1024.0, 0, 'f', 1)
                                           : AiPanel::tr("%1 B").arg(bytes));
    if (exitCode.isDouble())
        addDetail(AiPanel::tr("Exit code"), QString::number(exitCode.toInt()));
    if (backgrounded) {
        addDetail(AiPanel::tr("Status"), AiPanel::tr("Running in background"));
        const QString taskId = event.value(QStringLiteral("task_id")).toString();
        if (!taskId.isEmpty())
            addDetail(AiPanel::tr("Background task"), taskId);
    }
    if (!buildDir.isEmpty())
        addDetail(AiPanel::tr("Build directory"), buildDir);
    if (noTests)
        addDetail(AiPanel::tr("Test"), AiPanel::tr("No tests found (0 suites)"));
    if (event.contains(QStringLiteral("timed_out")))
        addDetail(AiPanel::tr("Timeout"), timedOut ? AiPanel::tr("Yes") : AiPanel::tr("No"));
    if (!ok && !noTests)
        addDetail(AiPanel::tr("Error"), failure);
    // Summary of command stdout / diff: expanding the trace shows the evidence, not just a byte count.
    // Truncated once before storing; capped again here so huge fields in old sessions do not slow rendering.
    QString excerpt = tidyExcerpt(event.value(QStringLiteral("result_excerpt")).toString().trimmed());
    if (!excerpt.isEmpty()) {
        if (excerpt.size() > 600) {
            excerpt = excerpt.left(600);
            if (!excerpt.endsWith(QStringLiteral("…")))
                excerpt += QStringLiteral("…");
        }
        excerpt = excerpt.toHtmlEscaped();
        excerpt.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        details << QStringLiteral("%1：%2").arg(AiPanel::tr("Output"), excerpt);
    }
    trace.details = details.join(QStringLiteral("<br>"));
    return trace;
}

// Trace messages store compact toolEvent JSON; rendered as a one-line summary plus click-to-expand detail.
// The expanded state is keyed by a hash of the message body, so a trace stays expanded after a rebuild.
QString toolTraceMarkdown(const AiSessionMessage &message, const QSet<quint32> &expanded)
{
    const QJsonDocument document = QJsonDocument::fromJson(message.text.toUtf8());
    if (!document.isObject())
        return QString(message.text.toHtmlEscaped()) + QStringLiteral("\n\n");

    const ToolTraceText trace = describeToolTrace(document.object());
    if (trace.name.isEmpty())
        return QString();

    const quint32 key = qHash(message.text);
    const bool open = expanded.contains(key);
    QString html = QStringLiteral("<div style=\"color:#57606a;\">"
                                 "<a href=\"trace:toggle/%1\" style=\"color:#0969da; "
                                 "text-decoration:none;\">%2 %3</a></div>")
                       .arg(key)
                       .arg(open ? QStringLiteral("▾") : QStringLiteral("▸"),
                            AiPanel::tr("Tool %1: %2")
                                .arg(trace.name.toHtmlEscaped(), trace.summary.toHtmlEscaped()));
    if (open && !trace.details.isEmpty())
        html += QStringLiteral("<div style=\"color:#57606a; margin-left:18px;\">%1</div>")
                    .arg(trace.details);
    return html + QStringLiteral("\n\n");
}

// Markdown for one message: the question becomes a right-aligned tinted block, traces become collapsible
// rows, the rest passes through with a blank line. Rebuild and incremental replace share these rules, so both
// render the same. Questions are plain text: escaped, newlines as <br>, a few sentences need no Markdown.
// Qt rich text lacks blockquote padding / line-height, so a borderless one-cell table is used,
// with cellpadding at half a line height to stretch the tint to about two line heights.
// Fixed pixel width + align="right": the block hugs the right edge with left-aligned text, so multi-line
// questions share a left margin. Width comes from the longest line, capped at two thirds of the viewport and
// wrapped like a chat bubble; +2px because color emoji are wider, so it does not wrap by a hair.
int questionBubbleWidth(const QString &text, const QFontMetrics &metrics, int padding,
                        int viewportWidth)
{
    int maxLine = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines)
        maxLine = qMax(maxLine, metrics.horizontalAdvance(line));
    int width = maxLine + 2 * padding + 2;
    if (viewportWidth > 0)
        width = qMin(width, qMax(2 * padding + 2, viewportWidth * 2 / 3));
    return qMax(1, width);
}

QString messageMarkdown(const AiSessionMessage &message, const QSet<quint32> &expanded,
                        const QFontMetrics &metrics, int viewportWidth)
{
    if (message.role == QLatin1String("user")) {
        const int padding = qMax(0, metrics.height() / 2);
        QString text = message.text.toHtmlEscaped();
        text.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        // Tables have no paragraph spacing: an empty transparent table before the question separates it from a 「请求已完成」 notice.
        // cellpadding must be 0 here: probes locate the real question block by the first non-zero padding.
        QString html = QStringLiteral(
                           "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\" "
                           "style=\"border:none;\"><tr><td></td></tr></table>\n\n");
        html += QStringLiteral(
                    "<table align=\"right\" width=\"%1\" cellspacing=\"0\" cellpadding=\"%2\" "
                    "bgcolor=\"#f6f8fa\" style=\"border:none;\"><tr>"
                    "<td bgcolor=\"#f6f8fa\" align=\"left\" style=\"border:none;\">%3</td>"
                    "</tr></table>\n\n")
                    .arg(questionBubbleWidth(message.text, metrics, padding, viewportWidth))
                    .arg(padding)
                    .arg(text);
        if (!message.checkpoint.isEmpty()) {
            // A separate anchor link under the question: click to roll the workspace back to before this request
            html += QStringLiteral(
                        "<div style=\"margin:2px 0 8px 0; text-align:right;\">"
                        "<a href=\"checkpoint:restore/%1\" "
                        "style=\"color:#0969da; text-decoration:none;\">⟲ %2</a></div>\n\n")
                        .arg(message.checkpoint.toHtmlEscaped(),
                             AiPanel::tr("Roll back to before this request"));
        }
        return html;
    }
    if (message.role == QLatin1String("trace"))
        return toolTraceMarkdown(message, expanded);
    QString markdown = message.text;
    if (!markdown.endsWith(QLatin1Char('\n')))
        markdown += QLatin1Char('\n');
    markdown += QLatin1Char('\n');
    return markdown;
}

// Prefix fingerprint: when the count is unchanged it tells whether "the prefix is still that batch of messages".
// The prefix only changes when pushMessage hits the count limit and drops the oldest messages from the head
// (count unchanged but everything shifted), so the first message must differ; checking the first is enough.
quint32 prefixSignature(const AiSession &session, int firstVisible = 0)
{
    if (session.messages.isEmpty())
        return 0;
    const int index = qBound(0, firstVisible, session.messages.size() - 1);
    const AiSessionMessage &first = session.messages.at(index);
    return qHash(first.text, qHash(first.role)) ^ quint32(index);
}

struct ScrollState
{
    bool atBottom = true;
    int value = 0;
};

// Full setHtml and tail deletion both reset the scroll range; read it before and after rendering to keep the position
ScrollState captureScroll(QTextBrowser *browser)
{
    QScrollBar *bar = browser->verticalScrollBar();
    ScrollState state;
    state.value = bar->value();
    state.atBottom = state.value >= bar->maximum() - 4;
    return state;
}

void restoreScroll(QTextBrowser *browser, const ScrollState &state)
{
    QScrollBar *bar = browser->verticalScrollBar();
    if (state.atBottom)
        bar->setValue(bar->maximum()); // pinned to the bottom: keep following the newest output
    else
        bar->setValue(qMin(state.value, bar->maximum())); // user scrolled up: keep the original position
}

// Duration text: one decimal within a minute so short requests differ visibly; minutes/hours are rounded.
QString formatDuration(qint64 ms)
{
    const qint64 clamped = qMax<qint64>(0, ms);
    if (clamped < 60000)
        return AiPanel::tr("%1 s").arg(clamped / 1000.0, 0, 'f', 1);
    const qint64 totalSec = clamped / 1000;
    if (totalSec < 3600)
        return AiPanel::tr("%1 min %2 s")
            .arg(totalSec / 60)
            .arg(totalSec % 60, 2, 10, QLatin1Char('0'));
    return AiPanel::tr("%1 h %2 min")
        .arg(totalSec / 3600)
        .arg((totalSec % 3600) / 60, 2, 10, QLatin1Char('0'));
}

// Land the insertion point on a brand-new empty block: QTextCursor::insertHtml merges the fragment's first
// paragraph into the current block, so inserting at the end glues the last message's first line onto it.
// Pass an empty format so the new block does not inherit the previous style (e.g. code block font and fill).
// A question is a table leaving an empty root block at the end; start a new block there too, or the answer joins it.
QTextCursor startTailBlock(QTextDocument *document)
{
    QTextCursor cursor(document);
    cursor.movePosition(QTextCursor::End);
    bool afterTable = false;
    if (cursor.block().text().isEmpty() && cursor.block().position() > 0) {
        QTextCursor probe(document);
        probe.setPosition(cursor.block().position() - 1);
        afterTable = probe.currentTable() != nullptr;
    }
    if (!cursor.block().text().isEmpty() || afterTable)
        cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
    return cursor;
}

// Color emoji in the input: the code highlighter and AI output share the EmojiFont detection.
// Only the font family is set; the foreground color of user input is untouched.
class EmojiHighlighter : public QSyntaxHighlighter
{
public:
    EmojiHighlighter(QTextDocument *document, QObject *parent)
        : QSyntaxHighlighter(parent)
    {
        setDocument(document);
    }

protected:
    void highlightBlock(const QString &text) override
    {
        const QString family = EmojiFont::colorEmojiFamily();
        if (family.isEmpty())
            return;
        EmojiFont::forEachRun(text, [this, &family](int start, int length) {
            QTextCharFormat format;
            format.setFontFamilies(QStringList{family});
            setFormat(start, length, format);
        });
    }
};

} // namespace

// Spinner while waiting for a reply: draws an arc rotating over time, no image assets needed
class AiBusySpinner : public QWidget
{
public:
    explicit AiBusySpinner(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(14, 14);
        m_timer.setInterval(80);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this]() {
            m_angle = (m_angle + 30) % 360;
            update();
        });
    }

    void start()
    {
        if (!m_timer.isActive())
            m_timer.start();
    }
    void stop() { m_timer.stop(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2.0, height() / 2.0);
        QPen pen(palette().color(QPalette::Highlight));
        pen.setWidth(2);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.drawArc(QRectF(-5, -5, 10, 10), -m_angle * 16, 270 * 16);
    }

private:
    QTimer m_timer;
    int m_angle = 0;
};

AiPanel::AiPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    // Session toolbar: search box + session combo + new / rename / delete
    m_sessionFilter = new QLineEdit(this);
    m_sessionFilter->setPlaceholderText(tr("Search sessions (title or content)"));
    m_sessionFilter->setClearButtonEnabled(true);
    layout->addWidget(m_sessionFilter);

    auto *sessionRow = new QHBoxLayout();
    m_sessionBox = new QComboBox(this);
    m_sessionBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_sessionDurationLabel = new QLabel(this);
    m_sessionDurationLabel->setTextFormat(Qt::PlainText);
    m_sessionDurationLabel->setToolTip(tr("Cumulative AI active time in this session"));
    m_newSessionButton = new QPushButton(tr("New session"), this);
    m_renameButton = new QPushButton(tr("Rename"), this);
    m_deleteSessionButton = new QPushButton(tr("Delete"), this);
    sessionRow->addWidget(m_sessionBox, 1);
    sessionRow->addWidget(m_sessionDurationLabel);
    sessionRow->addWidget(m_newSessionButton);
    sessionRow->addWidget(m_renameButton);
    sessionRow->addWidget(m_deleteSessionButton);
    layout->addLayout(sessionRow);

    // Output area and the "lower half" (waiting row / source / input / options / buttons) go into a vertical splitter:
    // dragging the handle adjusts the input height, more flexible than a fixed height; the height persists in QSettings.
    m_splitter = new QSplitter(Qt::Vertical, this);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(6);

    m_output = new QTextBrowser(m_splitter);
    // Three link kinds: trace:toggle/<key> expands a trace, checkpoint:restore/<id> rolls back to before that request,
    // the rest goes to the system browser. Rollback entries are ignored while running, so a live request is not disturbed.
    m_output->setOpenLinks(false);
    m_output->setOpenExternalLinks(false);
    connect(m_output, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == QLatin1String("trace")) {
            const QStringList segments = url.path().split(QLatin1Char('/'));
            if (segments.size() == 2 && segments.at(0) == QLatin1String("toggle")) {
                bool ok = false;
                const uint key = segments.at(1).toUInt(&ok);
                if (ok) {
                    toggleTrace(key);
                    return;
                }
            }
        }
        if (url.scheme() == QLatin1String("checkpoint")) {
            const QStringList segments = url.path().split(QLatin1Char('/'));
            if (segments.size() == 2 && segments.at(0) == QLatin1String("restore")) {
                if (!m_running)
                    emit checkpointRestoreRequested(segments.at(1));
                return;
            }
        }
        if (url.scheme() == QLatin1String("session")
            && url.path() == QLatin1String("older")) {
            showOlderMessages();
            return;
        }
        QDesktopServices::openUrl(url);
    });
    // Force word wrap in the output: no horizontal scroll bar; long URLs, tokens and code blocks all wrap.
    m_output->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_output->setLineWrapMode(QTextBrowser::WidgetWidth);
    QTextOption option = m_output->document()->defaultTextOption();
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_output->document()->setDefaultTextOption(option);
    m_output->document()->setDefaultStyleSheet(MarkdownRenderer::styleSheet());
    m_output->setMinimumHeight(80);
    // Question bubbles cap at two thirds of the viewport width: dragging the splitter, resizing the window and the
    // scroll bar appearing all change the viewport width, so bubbles must be laid out again (see eventFilter).
    m_output->viewport()->installEventFilter(this);
    m_splitter->addWidget(m_output);

    auto *inputPane = new QWidget(m_splitter);
    auto *inputLayout = new QVBoxLayout(inputPane);
    inputLayout->setContentsMargins(0, 0, 0, 0);
    inputLayout->setSpacing(4);

    // Shown while waiting for the model/CLI: spinner + 「正在思考…」.
    // The row has a fixed height and always occupies space; only the spinner and text toggle visibility while running:
    // chunks and tool states alternate during streaming, and showing/hiding the whole row would keep changing the
    // input area height, which looks like the input box flickering up and down.
    m_busyRow = new QWidget(inputPane);
    auto *busyLayout = new QHBoxLayout(m_busyRow);
    busyLayout->setContentsMargins(2, 0, 2, 0);
    busyLayout->setSpacing(6);
    m_spinner = new AiBusySpinner(m_busyRow);
    m_busyLabel = new QLabel(tr("Thinking…"), m_busyRow);
    // Horizontal policy is Ignored: text length (e.g. a long command in 「正在执行命令：…」) does not affect layout,
    // it is only clipped and never widens the panel; wrapping also reflows, so clip plus tooltip instead.
    m_busyLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_busyLabel->setTextFormat(Qt::PlainText); // < > & in commands must not be parsed as rich text
    busyLayout->addWidget(m_spinner);
    // The label width does not participate in layout (Ignored), but it needs stretch 1 to get the remaining width;
    // adding addStretch(1) after it would give all spare space to the stretch, squeezing the label to zero width
    // and hiding the status text forever.
    busyLayout->addWidget(m_busyLabel, 1);
    // Fixed height is the larger of the spinner and one text line, following the font but not the text
    m_busyRow->setFixedHeight(qMax(m_spinner->height(),
                                   m_busyLabel->fontMetrics().height() + 2));
    inputLayout->addWidget(m_busyRow);
    setBusyIndicator(false);

    m_elapsedTimer = new QTimer(this);
    m_elapsedTimer->setInterval(1000);
    connect(m_elapsedTimer, &QTimer::timeout, this, &AiPanel::updateBusyLabel);

    // Chunks can arrive very densely, so batch them into a refresh roughly every 60ms:
    // incremental replacement is cheap but still on the UI thread, no need to repaint per chunk.
    m_rerenderTimer = new QTimer(this);
    m_rerenderTimer->setSingleShot(true);
    m_rerenderTimer->setInterval(60);
    connect(m_rerenderTimer, &QTimer::timeout, this, &AiPanel::rebuildOutput);

    // Session saves are decoupled from re-rendering: serializing and writing the whole session every frame
    // during streaming would hold up the UI thread (file write plus re-layout), making repaints jitter.
    // Use a 1.2s debounce instead, flushing on finish / session switch / destruction.
    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(1200);
    connect(m_saveTimer, &QTimer::timeout, this, [this]() {
        syncDraftToStore();
        m_store.save();
    });

    // AI backend: TRAE CLI or the API model configured in 「AI 模型设置」
    auto *modelRow = new QHBoxLayout();
    m_modelLabel = new QLabel(tr("AI backend"), this);
    m_modelBox = new QComboBox(this);
    m_backendSettingsButton = new QPushButton(this);
    modelRow->addWidget(m_modelLabel);
    modelRow->addWidget(m_modelBox, 1);
    modelRow->addWidget(m_backendSettingsButton);
    updateBackendSettingsButton();
    inputLayout->addLayout(modelRow);

    // Second-level combo under an API profile: pick the 「AI 后端」 (profile) first, then the model here,
    // instead of flattening every "profile · model" into one list that grows too long.
    auto *httpModelRow = new QHBoxLayout();
    m_httpModelLabel = new QLabel(tr("Model"), this);
    m_httpModelBox = new QComboBox(this);
    m_httpModelBox->setEditable(true);
    m_httpModelBox->setInsertPolicy(QComboBox::NoInsert);
    m_httpModelBox->setToolTip(tr("Choose a model for the current AI backend; you can also type a model name and"
                                  " press Enter to apply."));
    httpModelRow->addWidget(m_httpModelLabel);
    httpModelRow->addWidget(m_httpModelBox, 1);
    inputLayout->addLayout(httpModelRow);
    m_httpModelBox->setVisible(false);
    m_httpModelLabel->setVisible(false);
    connect(m_httpModelBox, QOverload<int>::of(&QComboBox::activated), this, [this](int) {
        const QString text = m_httpModelBox->currentText().trimmed();
        if (text == m_httpModelCommitted)
            return;
        m_httpModelCommitted = text;
        emit httpModelChanged(text);
    });
    // Manual input is committed on Enter only. Losing focus does not commit: opening the confirmation dialog
    // steals focus, and committing here would switch the model and log the change while the dialog is open.
    connect(m_httpModelBox->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
        const QString text = m_httpModelBox->currentText().trimmed();
        if (text == m_httpModelCommitted)
            return;
        m_httpModelCommitted = text;
        emit httpModelEdited(text);
    });
    // Leaving without committing: restore the effective model so the UI never disagrees with the backend.
    // Queued so it runs after Enter -- returnPressed updates m_httpModelCommitted first.
    connect(m_httpModelBox->lineEdit(), &QLineEdit::editingFinished, this, [this]() {
        QTimer::singleShot(0, this, [this]() {
            if (m_httpModelBox && m_httpModelBox->currentText().trimmed() != m_httpModelCommitted)
                m_httpModelBox->setEditText(m_httpModelCommitted);
        });
    });

    // Built-in TRAE CLI models: shown only when TRAE CLI is selected in the source combo.
    // The main window fills the candidates from `traecli models`; typing a model name directly is also allowed.
    auto *cliModelRow = new QHBoxLayout();
    m_cliModelLabel = new QLabel(tr("TRAE CLI model"), this);
    m_cliModelBox = new QComboBox(this);
    m_cliModelBox->setEditable(true);
    m_cliModelBox->setInsertPolicy(QComboBox::NoInsert);
    m_cliModelBox->lineEdit()->setPlaceholderText(tr("Default model"));
    m_cliModelBox->setToolTip(tr("Choose a built-in TRAE CLI model; leave empty to use the CLI default model."));
    cliModelRow->addWidget(m_cliModelLabel);
    cliModelRow->addWidget(m_cliModelBox, 1);
    inputLayout->addLayout(cliModelRow);
    m_cliModelBox->setVisible(false);
    m_cliModelLabel->setVisible(false);
    connect(m_cliModelBox, QOverload<int>::of(&QComboBox::activated), this, [this](int) {
        const QString text = m_cliModelBox->currentText().trimmed();
        if (text == m_cliModelCommitted)
            return;
        m_cliModelCommitted = text;
        emit traecliModelChanged(text);
    });
    connect(m_cliModelBox->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
        const QString text = m_cliModelBox->currentText().trimmed();
        if (text == m_cliModelCommitted)
            return;
        m_cliModelCommitted = text;
        emit traecliModelEdited(text);
    });
    connect(m_cliModelBox->lineEdit(), &QLineEdit::editingFinished, this, [this]() {
        QTimer::singleShot(0, this, [this]() {
            if (m_cliModelBox && m_cliModelBox->currentText().trimmed() != m_cliModelCommitted)
                m_cliModelBox->setEditText(m_cliModelCommitted);
        });
    });

    m_input = new QPlainTextEdit(inputPane);
    m_input->setPlaceholderText(tr("Type your question; press Ctrl+Enter to send"));
    // Emoji in the input get the color font explicitly too (consistent when the main font has monochrome glyphs)
    new EmojiHighlighter(m_input->document(), m_input);
    // No fixed height: the splitter adjusts it, only a lower bound is kept so it cannot be dragged out of sight
    m_input->setMinimumHeight(48);
    inputLayout->addWidget(m_input, 1); // the input absorbs the extra height of the lower half
    // Unsent input is saved with the session: written as a draft after a pause, surviving switches and restarts
    connect(m_input, &QPlainTextEdit::textChanged, this, &AiPanel::scheduleSave);

    auto *options = new QHBoxLayout();
    m_selectionCheck = new QCheckBox(tr("Include selected code"), this);
    m_fileCheck = new QCheckBox(tr("Include current file"), this);
    m_traceCheck = new QCheckBox(tr("Show execution trace"), this);
    m_traceCheck->setChecked(true);
    m_traceCheck->setToolTip(
        tr("Show the name, arguments, duration and result size of each AI tool call in the"
           " conversation"));
    options->addWidget(m_selectionCheck);
    options->addWidget(m_fileCheck);
    options->addWidget(m_traceCheck);
    options->addStretch(1);

    // The sandbox level shares the "attach current file" row, right aligned. Workspace-writable by default;
    // full access is high risk and must be confirmed before switching.
    m_sandboxBox = new QComboBox(this);
    m_sandboxBox->addItem(tr("Read-only"), QStringLiteral("read-only"));
    m_sandboxBox->addItem(tr("Workspace writable"), QStringLiteral("workspace-write"));
    m_sandboxBox->addItem(tr("Full access"), QStringLiteral("danger-full-access"));
    m_sandboxBox->setToolTip(
        tr("Read-only: the AI cannot modify files. Workspace writable: it can read and"
           " modify the current project. Full access: it can also reach paths outside the"
           " project; use with caution."));
    m_sandboxBox->setVisible(false); // visible only in traecli event-stream mode
    options->addWidget(m_sandboxBox);
    inputLayout->addLayout(options);

    connect(m_sandboxBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
        const QString mode = m_sandboxBox->currentData().toString();
        if (mode != QLatin1String("danger-full-access")) {
            m_sandboxModeCommitted = mode;
            emit sandboxModeChanged(mode);
            return;
        }
        QMessageBox box(QMessageBox::Question, tr("Switch traecli permissions"),
                        tr("Full access lets the AI read and modify files outside the project. Continue?"),
                        QMessageBox::NoButton, this);
        QPushButton *confirm = box.addButton(tr("Confirm"), QMessageBox::AcceptRole);
        QPushButton *cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(cancel); // default on cancel, so it cannot be opened by accident
        box.exec();
        if (box.clickedButton() != confirm) {
            const QSignalBlocker blocker(m_sandboxBox);
            const int index = m_sandboxBox->findData(m_sandboxModeCommitted);
            m_sandboxBox->setCurrentIndex(index >= 0 ? index : 1);
            return;
        }
        m_sandboxModeCommitted = mode;
        emit sandboxModeChanged(mode);
    });

    auto *buttons = new QHBoxLayout();
    m_sendButton = new QPushButton(tr("Send"), this);
    m_stopButton = new QPushButton(tr("Stop"), this);
    m_clearButton = new QPushButton(tr("Clear"), this);
    m_exportButton = new QPushButton(tr("Export"), this);
    m_exportButton->setToolTip(tr("Export the current session as Markdown or plain text"));
    m_historyButton = new QPushButton(tr("Edit history"), this);
    m_allowListButton = new QPushButton(tr("Command allow list"), this);
    m_allowListButton->setToolTip(
        tr("Review and revoke allowed commands, and toggle \"Allow all commands\""));
    m_stopButton->setEnabled(false);
    buttons->addWidget(m_sendButton);
    buttons->addWidget(m_stopButton);
    buttons->addWidget(m_clearButton);
    buttons->addWidget(m_exportButton);
    buttons->addStretch(1);
    buttons->addWidget(m_historyButton);
    buttons->addWidget(m_allowListButton);
    inputLayout->addLayout(buttons);

    m_splitter->addWidget(inputPane);
    m_splitter->setStretchFactor(0, 1); // the output area takes the remaining height first
    m_splitter->setStretchFactor(1, 0);
    layout->addWidget(m_splitter, 1);

    // Restore the last splitter position; without a record use an initial ratio favouring the output area
    const auto splitterState = QSettings().value(QStringLiteral("ui/aiSplitter")).toByteArray();
    if (splitterState.isEmpty())
        m_splitter->setSizes({520, 220});
    else
        m_splitter->restoreState(splitterState);
    connect(m_splitter, &QSplitter::splitterMoved, this, [this](int, int) {
        QSettings().setValue(QStringLiteral("ui/aiSplitter"), m_splitter->saveState());
    });
    // Double-clicking the splitter restores the default split: no need to hunt for the position after dragging
    if (QWidget *handle = m_splitter->handle(1))
        handle->installEventFilter(this);

    auto *sendShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), m_input);
    // Typing stays allowed while running, but shortcuts must not bypass the disabled 「发送」 button
    connect(sendShortcut, &QShortcut::activated, this, [this]() {
        if (!m_running)
            emit sendRequested();
    });

    connect(m_sendButton, &QPushButton::clicked, this, &AiPanel::sendRequested);
    connect(m_stopButton, &QPushButton::clicked, this, &AiPanel::cancelRequested);
    // Clearing discards the current session and cannot be undone, so ask first
    connect(m_clearButton, &QPushButton::clicked, this, [this]() {
        QMessageBox box(QMessageBox::Question, tr("Clear session"),
                        tr("Clear the content of the current session?"), QMessageBox::NoButton, this);
        QPushButton *confirm = box.addButton(tr("Confirm"), QMessageBox::AcceptRole);
        QPushButton *cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(cancel); // default on cancel, to avoid opening it by accident
        box.exec();
        if (box.clickedButton() == confirm)
            clearOutput();
    });
    connect(m_historyButton, &QPushButton::clicked, this, &AiPanel::historyRequested);
    connect(m_allowListButton, &QPushButton::clicked, this, &AiPanel::allowListRequested);
    connect(m_newSessionButton, &QPushButton::clicked, this, &AiPanel::newSession);
    connect(m_renameButton, &QPushButton::clicked, this, &AiPanel::renameSession);
    connect(m_exportButton, &QPushButton::clicked, this, &AiPanel::exportSession);
    connect(m_sessionFilter, &QLineEdit::textChanged, this, [this](const QString &) {
        refreshSessionCombo();
    });
    // Deleting a session cannot be undone, so ask first
    connect(m_deleteSessionButton, &QPushButton::clicked, this, [this]() {
        QMessageBox box(QMessageBox::Question, tr("Delete session"),
                        tr("Delete the current session?"), QMessageBox::NoButton, this);
        QPushButton *confirm = box.addButton(tr("Confirm"), QMessageBox::AcceptRole);
        QPushButton *cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(cancel); // default on cancel, to avoid accidental deletion
        box.exec();
        if (box.clickedButton() == confirm)
            deleteSession();
    });
    connect(m_sessionBox, QOverload<int>::of(&QComboBox::activated), this, &AiPanel::switchSession);
    // The first combo item is TRAE CLI, and the row index equals the emitted signal row (0 means TRAE CLI)
    connect(m_modelBox, QOverload<int>::of(&QComboBox::activated), this, &AiPanel::modelChanged);
    connect(m_backendSettingsButton, &QPushButton::clicked, this, [this]() {
        if (m_apiBackend)
            emit modelSettingsRequested();
        else
            emit settingsRequested();
    });

    m_store.load();
    refreshSessionCombo();
    loadDraftFromStore(); // unsent input is saved with the session and restored at startup
    updateSessionDurationLabel();
    rebuildOutput();
}

// On exit, flush changes still inside the debounce window so the last output is not left in memory only
AiPanel::~AiPanel()
{
    flushPendingSave();
}

QString AiPanel::prompt() const
{
    return m_input->toPlainText();
}

void AiPanel::setPrompt(const QString &text)
{
    m_input->setPlainText(text);
}

bool AiPanel::includeSelection() const
{
    return m_selectionCheck->isChecked();
}

void AiPanel::setIncludeSelection(bool on)
{
    m_selectionCheck->setChecked(on);
}

bool AiPanel::includeCurrentFile() const
{
    return m_fileCheck->isChecked();
}

void AiPanel::setIncludeCurrentFile(bool on)
{
    m_fileCheck->setChecked(on);
}

void AiPanel::setSandboxOption(const QString &mode, bool visible)
{
    if (!m_sandboxBox)
        return;
    const QSignalBlocker blocker(m_sandboxBox);
    m_sandboxModeCommitted = mode.isEmpty() ? QStringLiteral("workspace-write") : mode;
    const int index = m_sandboxBox->findData(m_sandboxModeCommitted);
    m_sandboxBox->setCurrentIndex(index >= 0 ? index : 1);
    m_sandboxBox->setVisible(visible);
}

void AiPanel::setBackendSettingsTarget(bool api)
{
    if (m_apiBackend == api)
        return;
    m_apiBackend = api;
    updateBackendSettingsButton();
    if (m_httpModelLabel && m_httpModelBox) {
        m_httpModelLabel->setVisible(api);
        m_httpModelBox->setVisible(api);
    }
}

void AiPanel::updateBackendSettingsButton()
{
    // One button, two meanings: TRAE CLI opens the command line / login settings, the API backend opens model management
    m_backendSettingsButton->setText(m_apiBackend ? tr("AI Model Settings") : tr("TRAE CLI Settings"));
    m_backendSettingsButton->setToolTip(
        m_apiBackend ? tr("Manage API models, endpoint, and API key")
                     : tr("Configure the TRAE CLI command, timeout, login method, and built-in models"));
}

void AiPanel::setSelectionAttachEnabled(bool on)
{
    m_selectionCheck->setEnabled(on);
}

void AiPanel::setFileAttachEnabled(bool on)
{
    m_fileCheck->setEnabled(on);
}

void AiPanel::setHistoryEnabled(bool on)
{
    m_historyButton->setEnabled(on);
}

void AiPanel::setModels(const QStringList &backendNames, int currentRow)
{
    if (!m_modelBox)
        return;

    const QSignalBlocker blocker(m_modelBox);
    m_modelBox->clear();
    m_modelBox->addItem(tr("TRAE CLI"));
    m_modelBox->addItems(backendNames);
    m_modelBox->setCurrentIndex(qBound(0, currentRow, m_modelBox->count() - 1));
}

// Fill the second-level model candidates of an API profile: keep the current text (including manually typed names)
void AiPanel::setHttpModels(const QStringList &models, const QString &current)
{
    if (!m_httpModelBox)
        return;

    const QSignalBlocker blocker(m_httpModelBox);
    m_httpModelBox->clear();
    m_httpModelBox->addItems(models);
    m_httpModelBox->setEditText(current);
    m_httpModelCommitted = current.trimmed();
}

// Fill the TRAE CLI built-in model candidates: keep the current text (including manually typed names)
void AiPanel::setTraecliModels(const QStringList &models, const QString &current)
{
    if (!m_cliModelBox)
        return;

    const QSignalBlocker blocker(m_cliModelBox);
    m_cliModelBox->clear();
    m_cliModelBox->addItems(models);
    m_cliModelBox->setEditText(current);
    m_cliModelCommitted = current.trimmed();
}

void AiPanel::setTraecliModelVisible(bool visible)
{
    if (!m_cliModelBox || !m_cliModelLabel)
        return;
    m_cliModelBox->setVisible(visible);
    m_cliModelLabel->setVisible(visible);
}

void AiPanel::focusInput()
{
    m_input->setFocus();
}

// Sessions are stored per project directory: flush the old file before switching, then load the new directory's.
// This only renders and never writes, so opening a directory does not create a .handhammer directory out of nowhere
void AiPanel::setSessionFile(const QString &path)
{
    const QString target = path.isEmpty() ? AiSessionStore::defaultFilePath() : path;
    if (target == m_store.filePath())
        return;

    // Changes may still sit in the debounce window: flush to the old file before switching
    syncDraftToStore();
    flushPendingSave();
    m_store.setFilePath(target);
    m_store.load();
    m_usageBySession.clear(); // session file changed, old ids no longer map to anything
    m_taskPromptBudget = 0;
    m_visibleMessageCount = kMessagePageSize;
    refreshSessionCombo();
    loadDraftFromStore();
    renderOutput();
    // Switched to another project's current session: as with a manual switch, the main window restores its model
    const AiSession *session = m_store.current();
    emit currentSessionChanged(session ? session->id : QString());
}

// Requests carry the session's existing conversation: the external command backend starts a fresh process each
// time, and without history it cannot see the previous plan, so 「按此方案实现」 would be read out of context.
QVector<AiHistoryEntry> AiPanel::historyForRequest() const
{
    const AiSession *session = m_store.current();
    if (!session)
        return {};

    // Context size limit: take messages newest first and stop at the budget, never push the whole session at once.
    // Tool payloads have their own token budget: over-budget old tool calls are dropped, not the whole message.
    constexpr int kMaxHistoryChars = 32 * 1024;
    constexpr int kMaxHistoryMessages = 20;
    constexpr qint64 kMaxToolTokens = 6000;
    return buildAiHistory(session->messages, kMaxHistoryMessages, kMaxHistoryChars,
                          kMaxToolTokens);
}

bool AiPanel::sessionHasUserMessage() const
{
    const AiSession *session = m_store.current();
    if (!session)
        return false;
    for (const AiSessionMessage &message : session->messages) {
        if (message.role == QLatin1String("user"))
            return true;
    }
    return false;
}

QString AiPanel::currentSessionId() const
{
    const AiSession *session = m_store.current();
    return session ? session->id : QString();
}

QString AiPanel::currentExternalSessionId() const
{
    const AiSession *session = m_store.current();
    return session ? session->externalSessionId : QString();
}

void AiPanel::clearExternalSessionIfCurrent(const QString &id)
{
    AiSession *session = m_store.current();
    if (!session || session->externalSessionId != id)
        return;
    session->externalSessionId.clear();
    m_store.markDirty();
    scheduleSave();
}

void AiPanel::setCurrentExternalSessionId(const QString &id)
{
    AiSession *session = m_store.current();
    if (!session || session->externalSessionId == id)
        return;
    session->externalSessionId = id;
    m_store.markDirty();
    scheduleSave();
}

void AiPanel::setCurrentAiSource(const QString &backend, const QString &profileId,
                                 const QString &model)
{
    AiSession *session = m_store.current();
    if (!session)
        return;
    if (session->aiBackend == backend && session->aiProfileId == profileId
        && session->aiModel == model)
        return;
    session->aiBackend = backend;
    session->aiProfileId = profileId;
    session->aiModel = model;
    m_store.markDirty();
    scheduleSave();
}

QString AiPanel::currentAiBackend() const
{
    const AiSession *session = m_store.current();
    return session ? session->aiBackend : QString();
}

QString AiPanel::currentAiProfileId() const
{
    const AiSession *session = m_store.current();
    return session ? session->aiProfileId : QString();
}

QString AiPanel::currentAiModel() const
{
    const AiSession *session = m_store.current();
    return session ? session->aiModel : QString();
}

QString AiPanel::currentToolState() const
{
    return m_store.currentToolState();
}

void AiPanel::setCurrentToolState(const QString &state)
{
    if (m_store.setCurrentToolState(state))
        scheduleSave();
}

bool AiPanel::switchSessionById(const QString &id)
{
    if (id.isEmpty())
        return false;
    const QVector<AiSession> &sessions = m_store.sessions();
    int index = -1;
    for (int i = 0; i < sessions.size(); ++i) {
        if (sessions.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return false;
    if (index == m_store.currentIndex())
        return true;
    // The target session may be filtered out by the session search: clear the filter and rebuild the combo for its row
    int row = sessionRowForIndex(index);
    if (row < 0) {
        if (m_sessionFilter && !m_sessionFilter->text().isEmpty()) {
            const QSignalBlocker blocker(m_sessionFilter);
            m_sessionFilter->clear();
        }
        refreshSessionCombo();
        row = sessionRowForIndex(index);
    }
    if (row < 0)
        return false;
    switchSession(row);
    return m_store.currentIndex() == index;
}

void AiPanel::beginExchange(const QString &prompt)
{
    // If the last turn never reached setRunning(false) due to an error, attach the summary to its answer as a fallback
    flushExchangeTrace();
    // The question is out: the old draft is void, so reopening does not restore already-sent content
    m_store.setSessionDraft(m_store.currentIndex(), QString());
    m_store.pushMessage(QStringLiteral("user"), prompt);
    updateCurrentTitle();
    scheduleSave();
    scheduleRerender();
}

void AiPanel::setLastUserCheckpoint(const QString &id)
{
    if (!m_store.setLastUserCheckpoint(id))
        return;
    scheduleSave();
    scheduleRerender();
}

bool AiPanel::truncateConversationToCheckpoint(const QString &id)
{
    const int removed = m_store.truncateAfterUserCheckpoint(id);
    if (removed < 0)
        return false;
    scheduleSave();
    renderOutput();
    return true;
}

void AiPanel::appendChunk(const QString &text)
{
    // Hide 「正在思考…」 once the first body text arrives. Only the spinner and text hide; the row stays visible:
    // chunks and tool states alternate during streaming, and hiding the row would make the input area jump.
    setBusyIndicator(false);
    m_store.appendToLast(QStringLiteral("assistant"), text);
    scheduleSave();
    scheduleRerender();
}

void AiPanel::discardTrailing(int chars)
{
    if (!m_store.dropTrailing(QStringLiteral("assistant"), chars))
        return;
    scheduleSave();
    scheduleRerender();
}

void AiPanel::appendToolEvent(const QJsonObject &event)
{
    // The summary is independent of the "显示执行轨迹" switch: what changed must survive restarts without expanding
    recordToolAction(event);

    if (!m_traceCheck || !m_traceCheck->isChecked())
        return;

    QString name = event.value(QStringLiteral("executed")).toString();
    if (name.isEmpty())
        name = event.value(QStringLiteral("tool")).toString();
    if (name.isEmpty())
        return;

    // Traces are stored as separate trace messages: out of the notice channel, and collapsible state survives a rebuild
    m_store.pushMessage(
        QStringLiteral("trace"),
        QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact)));
    scheduleSave();
    scheduleRerender();
}

void AiPanel::toggleTrace(quint32 key)
{
    if (m_expandedTraces.contains(key))
        m_expandedTraces.remove(key);
    else
        m_expandedTraces.insert(key);
    // The trace may not be at the document tail: rebuild the whole document, renderOutput keeps the scroll position
    renderOutput();
}

void AiPanel::appendNotice(const QString &text)
{
    appendNotice(text, QString());
}

void AiPanel::appendNotice(const QString &text, const QString &tag)
{
    // Auto-approvals are visible in the trace approval field; nothing is written into the session per item
    if (isAutoApprovalNotice(text))
        return;
    m_store.pushMessage(QStringLiteral("notice"), text, tag);
    scheduleSave();
    scheduleRerender();
}

void AiPanel::removeSourceSwitchNotices()
{
    const int removed = m_store.removeMessages(isSourceSwitchNotice);
    if (removed <= 0)
        return;
    scheduleSave();
    renderOutput();
}

// Accumulate successful file writes / command runs (and 0-test runs) into a short summary. Read-only tools are skipped:
// what matters across restarts is what changed and what ran, not which files were read again.
void AiPanel::recordToolAction(const QJsonObject &event)
{
    // A 0-test run returns ok=false + no_tests: neither a pass nor something to drop silently
    const bool noTests = event.value(QStringLiteral("no_tests")).toBool();
    if (!noTests && !event.value(QStringLiteral("ok")).toBool(true))
        return;
    if (event.value(QStringLiteral("cached")).toBool())
        return;

    QString name = event.value(QStringLiteral("executed")).toString();
    if (name.isEmpty())
        name = event.value(QStringLiteral("tool")).toString();
    if (name.isEmpty())
        return;

    const QString path = event.value(QStringLiteral("path")).toString();
    QString line;
    if (name == QLatin1String("apply_patch")) {
        if (path.isEmpty())
            return;
        line = tr("Modify %1").arg(path);
    } else if (name == QLatin1String("create_file")) {
        if (path.isEmpty())
            return;
        line = tr("Create %1").arg(path);
    } else if (name == QLatin1String("delete_file")) {
        if (path.isEmpty())
            return;
        line = tr("Delete %1").arg(path);
    } else if (name == QLatin1String("commit_edits")) {
        QStringList files;
        const QJsonArray array = event.value(QStringLiteral("files")).toArray();
        for (const QJsonValue &value : array) {
            const QString file = value.toString();
            if (!file.isEmpty())
                files.append(file);
        }
        if (files.isEmpty())
            return;
        line = tr("Committed %1 files: %2")
                   .arg(files.size())
                   .arg(files.join(QStringLiteral(", ")));
    } else if (name == QLatin1String("discard_staged_edits")) {
        QStringList files;
        const QJsonArray array = event.value(QStringLiteral("files")).toArray();
        for (const QJsonValue &value : array) {
            const QString file = value.toString();
            if (!file.isEmpty())
                files.append(file);
        }
        line = files.isEmpty()
                   ? tr("Discard staged changes")
                   : tr("Discarded %1 staged files: %2")
                         .arg(files.size())
                         .arg(files.join(QStringLiteral(", ")));
    } else if (name == QLatin1String("run_command")) {
        const QString args = event.value(QStringLiteral("args")).toString().simplified();
        if (args.isEmpty())
            return;
        line = tr("Running command: %1").arg(args);
    } else if (name == QLatin1String("run_build")) {
        line = tr("Build passed");
    } else if (name == QLatin1String("run_tests")) {
        if (noTests) {
            const QString dir = event.value(QStringLiteral("build_dir")).toString();
            line = dir.isEmpty() || dir == QLatin1String(".")
                       ? tr("No tests found (0 suites)")
                       : tr("No tests found (0 suites, %1)").arg(dir);
        } else {
            line = tr("Tests passed");
        }
    } else {
        return;
    }

    // Keep one entry per file, so repeated patches do not fill the summary with duplicate lines
    if (!m_exchangeActions.contains(line))
        m_exchangeActions.append(line);
}

void AiPanel::flushExchangeTrace()
{
    if (m_exchangeActions.isEmpty())
        return;
    m_store.setLastMeta(QStringLiteral("assistant"), m_exchangeActions.join(QLatin1Char('\n')));
    m_exchangeActions.clear();
}

void AiPanel::scheduleRerender()
{
    if (!m_rerenderTimer)
        return; // viewport resize during early construction: the debounce timer does not exist yet
    if (!m_rerenderTimer->isActive())
        m_rerenderTimer->start();
}

void AiPanel::scheduleSave()
{
    if (!m_saveTimer->isActive()) {
        // Sessions are no longer length-capped: more messages make a full serialize+write costlier, so debounce
        // longer instead of flushing everything during streaming, which holds up the UI thread.
        const AiSession *session = m_store.current();
        const int count = session ? session->messages.size() : 0;
        m_saveTimer->setInterval(count > 8000 ? 5000 : (count > 2000 ? 3000 : 1200));
        m_saveTimer->start();
    }
}

void AiPanel::flushPendingSave()
{
    if (m_saveTimer)
        m_saveTimer->stop();
    syncDraftToStore();
    m_store.save();
}

// The input box content is the current session's draft: write it back on session/project switch and before exit.
// setSessionDraft compares first, so an unchanged draft does not needlessly mark the file dirty.
void AiPanel::syncDraftToStore()
{
    if (m_input)
        m_store.setSessionDraft(m_store.currentIndex(), m_input->toPlainText());
}

// Suppress textChanged while restoring a draft: otherwise setPlainText schedules another write (content unchanged)
void AiPanel::loadDraftFromStore()
{
    const AiSession *session = m_store.current();
    const QSignalBlocker blocker(m_input);
    m_input->setPlainText(session ? session->draft : QString());
}

// Only the spinner and text toggle visibility; the waiting row keeps its space:
// showing/hiding the row changes the input height, making the input box flicker as body and tool states alternate.
void AiPanel::setBusyIndicator(bool on)
{
    // Do not check isVisible() before calling setVisible(): while the panel is not shown (construction)
    // isVisible() is always false, so even on=false skips hiding, children keep their default visible state,
    // and a frozen spinner remains once the window appears. Set unconditionally; Qt deduplicates internally.
    m_spinner->setVisible(on);
    m_busyLabel->setVisible(on);
    if (on)
        m_spinner->start();
    else
        m_spinner->stop();
}

// During streaming only the last message grows: when the structure is unchanged, replace only the document tail,
// not a full setHtml -- a full rebuild loses the layout result, resets the scroll range and dirties the whole screen,
// which shows as flickering text and scroll bar at a dozen refreshes per second.
void AiPanel::rebuildOutput()
{
    const AiSession *session = m_store.current();
    const int count = session ? session->messages.size() : 0;
    // A narrower/wider viewport changes the two-thirds cap of question bubbles: the structure may be unchanged but
    // a full re-layout is still needed, or the tail-only replace keeps old bubbles at the previous width.
    const bool widthChanged = m_output->viewport()->width() != m_renderedViewportWidth;
    const int firstVisible = qMax(0, count - m_visibleMessageCount);
    const bool structureUnchanged =
        session && count > 0 && count == m_renderedMessageCount
        && prefixSignature(*session, firstVisible) == m_renderedPrefixHash
        && !widthChanged;
    if (structureUnchanged) {
        updateTail();
        updateCurrentTitle();
        updateActionState();
        return;
    }
    renderOutput();
}

// Full rebuild: write every message but the last in one go, leaving the last at the tail to render separately.
// Render only, no disk write -- session saves are debounced by m_saveTimer.
void AiPanel::renderOutput()
{
    const AiSession *session = m_store.current();
    QString prefixMarkdown; // finalized messages
    QString tailMarkdown;   // the last message: keeps growing during streaming
    const QFontMetrics metrics(m_output->font());
    const int viewportWidth = m_output->viewport()->width();
    int messageCount = 0;
    int firstVisible = 0;
    if (session) {
        messageCount = session->messages.size();
        // Paging: only the most recent m_visibleMessageCount messages render by default and
        // older ones collapse into an expand link, so refreshing a long session does not
        // re-lay out the whole history every time.
        firstVisible = qMax(0, messageCount - m_visibleMessageCount);
        if (firstVisible > 0) {
            const int page = qMin(firstVisible, kMessagePageSize);
            prefixMarkdown +=
                tr("[Show %1 earlier messages (%2 earlier messages in total)](session:older)")
                    .arg(page)
                    .arg(firstVisible);
            prefixMarkdown += QStringLiteral("\n\n");
        }
        for (int i = firstVisible; i < messageCount; ++i) {
            if (i + 1 == messageCount)
                tailMarkdown =
                    messageMarkdown(session->messages.at(i), m_expandedTraces, metrics, viewportWidth);
            else
                prefixMarkdown +=
                    messageMarkdown(session->messages.at(i), m_expandedTraces, metrics, viewportWidth);
        }
    }

    // setHtml() rebuilds the document and resets the scroll position to the top. Record the state before rendering:
    // stay pinned to the bottom when the user is there, otherwise keep the position the user scrolled to.
    const ScrollState scroll = captureScroll(m_output);

    m_output->setHtml(MarkdownRenderer::toHtml(prefixMarkdown));
    // setHtml() rebuilds the document object, so reapply word wrap to keep long lines from adding a scroll bar.
    QTextOption option = m_output->document()->defaultTextOption();
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_output->document()->setDefaultTextOption(option);
    m_output->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    QTextCursor tail = startTailBlock(m_output->document());
    m_tailStart = tail.position();
    if (!tailMarkdown.isEmpty())
        tail.insertHtml(MarkdownRenderer::toHtml(tailMarkdown));

    // Both history and tail may contain emoji: apply the color family once (font only, Markdown colors untouched)
    EmojiFont::applyToDocument(m_output->document());

    m_renderedMessageCount = messageCount;
    m_renderedPrefixHash = session ? prefixSignature(*session, firstVisible) : 0;
    m_renderedTailMarkdown = tailMarkdown;
    m_renderedViewportWidth = viewportWidth;

    restoreScroll(m_output, scroll);
    // setHtml may show/hide scroll bars synchronously, changing the viewport width: lay out once more with the real
    // viewport, or bubbles computed against the old two-thirds width will not reach the right edge.
    if (m_output->viewport()->width() != viewportWidth)
        scheduleRerender();
    updateCurrentTitle();
    updateActionState();
}

// Expand one more page of earlier messages: after the document is rebuilt, add the height of
// the newly inserted content to the scroll bar value so the reading position (the message
// currently in view) stays put.
void AiPanel::showOlderMessages()
{
    const AiSession *session = m_store.current();
    if (!session || m_visibleMessageCount >= session->messages.size())
        return;
    QScrollBar *bar = m_output->verticalScrollBar();
    const int oldValue = bar->value();
    const int oldMax = bar->maximum();
    m_visibleMessageCount += kMessagePageSize;
    renderOutput();
    const int delta = bar->maximum() - oldMax;
    bar->setValue(qBound(0, oldValue + qMax(0, delta), bar->maximum()));
}

// Fast path while streaming: delete and re-insert only the document tail for the last message, leaving the prefix
// (finalized history) untouched, so nothing re-lays out, the scroll position stays and the screen is not repainted.
void AiPanel::updateTail()
{
    const AiSession *session = m_store.current();
    if (!session || session->messages.isEmpty())
        return;
    const QString markdown = messageMarkdown(
        session->messages.last(), m_expandedTraces,
        QFontMetrics(m_output->font()), m_output->viewport()->width());
    if (markdown == m_renderedTailMarkdown)
        return; // content unchanged: nothing to do for this refresh

    const ScrollState scroll = captureScroll(m_output);

    QTextCursor cursor(m_output->document());
    cursor.setPosition(qBound(0, m_tailStart, m_output->document()->characterCount() - 1));
    cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();

    QTextCursor tail = startTailBlock(m_output->document());
    m_tailStart = tail.position();
    tail.insertHtml(MarkdownRenderer::toHtml(markdown));

    // The fast path re-lays out the tail only, so only that run gets the emoji font, not the whole session per chunk
    EmojiFont::applyToDocument(m_output->document(), m_tailStart);

    m_renderedTailMarkdown = markdown;
    restoreScroll(m_output, scroll);
}

// With no session there is nothing to delete; an empty current session has nothing to clear.
// The empty session auto-created at startup (「新会话」 in the combo) is a placeholder, not a real session,
// otherwise a deletable empty session exists right after launch; when other sessions exist, the placeholder
// stays deletable so it does not linger in the combo.
// Called from the combo refresh, output rebuild and friends so streaming does not miss a refresh.
void AiPanel::updateActionState()
{
    // While running both buttons are frozen by setLocked; do not enable them by session content here:
    // every streamed chunk goes through rebuildOutput -> updateActionState and would unfreeze them at once.
    if (m_running)
        return;

    const AiSession *session = m_store.current();
    const bool hasContent = session != nullptr && !session->messages.isEmpty();

    m_deleteSessionButton->setEnabled(hasContent || m_store.sessions().size() > 1);
    m_clearButton->setEnabled(hasContent);
    m_exportButton->setEnabled(hasContent);
    m_renameButton->setEnabled(session != nullptr);
}

void AiPanel::scrollToBottom()
{
    QScrollBar *bar = m_output->verticalScrollBar();
    bar->setValue(bar->maximum());
}

QString AiPanel::sessionDisplayTitle(int index) const
{
    if (index < 0 || index >= m_store.sessions().size())
        return QString();
    const QString title = m_store.sessions().at(index).displayTitle();
    return title.isEmpty() ? tr("New session") : title;
}

// Session search: a title match or any message body match counts. Combo itemData holds the real session index,
// so rows no longer equal session indices after filtering; every switch must go through sessionRowForIndex.
void AiPanel::refreshSessionCombo()
{
    const QString filter = m_sessionFilter ? m_sessionFilter->text().trimmed() : QString();
    const QSignalBlocker blocker(m_sessionBox);
    m_sessionBox->clear();
    const QVector<AiSession> &sessions = m_store.sessions();
    for (int i = 0; i < sessions.size(); ++i) {
        const AiSession &session = sessions.at(i);
        if (!filter.isEmpty()) {
            bool matched = sessionDisplayTitle(i).contains(filter, Qt::CaseInsensitive);
            if (!matched) {
                for (const AiSessionMessage &message : session.messages) {
                    if (message.text.contains(filter, Qt::CaseInsensitive)) {
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched)
                continue;
        }
        m_sessionBox->addItem(sessionDisplayTitle(i));
        m_sessionBox->setItemData(m_sessionBox->count() - 1, i);
    }
    m_sessionBox->setCurrentIndex(sessionRowForIndex(m_store.currentIndex())); // -1: filtered out
}

int AiPanel::sessionRowForIndex(int index) const
{
    for (int row = 0; row < m_sessionBox->count(); ++row) {
        if (m_sessionBox->itemData(row).toInt() == index)
            return row;
    }
    return -1;
}

void AiPanel::updateCurrentTitle()
{
    const int index = m_store.currentIndex();
    const int row = sessionRowForIndex(index);
    if (row < 0)
        return; // the current session is filtered out by the search, so the combo has no row for it
    const QString title = sessionDisplayTitle(index);
    if (m_sessionBox->itemText(row) != title)
        m_sessionBox->setItemText(row, title);
}

void AiPanel::switchSession(int row)
{
    if (row < 0)
        return;
    const int index = m_sessionBox->itemData(row).toInt();
    if (index < 0 || index == m_store.currentIndex())
        return;
    // This turn's summary must attach to the current session's last answer first, or it follows the switch
    flushExchangeTrace();
    // Record the unsent input against the old session, switch away, then restore the new session's draft
    syncDraftToStore();
    m_store.setCurrentIndex(index);
    m_taskPromptBudget = 0;
    m_visibleMessageCount = kMessagePageSize;
    loadDraftFromStore();
    flushPendingSave();
    renderOutput();
    scrollToBottom();
    updateSessionDurationLabel();
    const AiSession *session = m_store.current();
    emit currentSessionChanged(session ? session->id : QString());
}

void AiPanel::newSession()
{
    flushExchangeTrace();
    syncDraftToStore();
    m_store.createSession();
    m_taskPromptBudget = 0;
    m_visibleMessageCount = kMessagePageSize;
    // A new session usually fails the current search filter: clear it so the session shows up in the combo
    if (m_sessionFilter && !m_sessionFilter->text().isEmpty()) {
        const QSignalBlocker blocker(m_sessionFilter);
        m_sessionFilter->clear();
    }
    loadDraftFromStore();
    flushPendingSave();
    refreshSessionCombo();
    renderOutput();
    updateSessionDurationLabel();
    const AiSession *session = m_store.current();
    emit currentSessionChanged(session ? session->id : QString());
}

void AiPanel::deleteSession()
{
    const int index = m_store.currentIndex();
    if (index < 0)
        return;
    flushExchangeTrace();
    syncDraftToStore(); // the draft is deleted with the session, nothing extra to keep
    if (const AiSession *session = m_store.current())
        m_usageBySession.remove(session->id);
    m_store.removeSession(index);
    m_visibleMessageCount = kMessagePageSize;
    loadDraftFromStore();
    flushPendingSave();
    refreshSessionCombo();
    renderOutput();
    updateSessionDurationLabel();
    const AiSession *session = m_store.current();
    emit currentSessionChanged(session ? session->id : QString());
}

void AiPanel::renameSession()
{
    const int index = m_store.currentIndex();
    if (index < 0)
        return;
    bool ok = false;
    const QString title = QInputDialog::getText(
        this, tr("Rename session"), tr("Session name (leave empty to derive it from the first question)"),
        QLineEdit::Normal, m_store.sessions().at(index).title, &ok);
    if (!ok)
        return;
    m_store.setSessionTitle(index, title);
    refreshSessionCombo();
    scheduleSave();
}

// Export the current session: Markdown keeps headings/quotes and appends an observability summary;
// plain text pastes anywhere; JSON exports full traces (with slow-tool Top-N) for machine analysis.
void AiPanel::exportSession()
{
    const AiSession *session = m_store.current();
    if (!session || session->messages.isEmpty())
        return;

    QString title = session->displayTitle();
    if (title.isEmpty())
        title = tr("New session");
    // Strip path separators and other illegal characters from the file name
    QString base = title;
    for (const QChar ch : QStringLiteral("/\\:*?\"<>|\n\r\t"))
        base.replace(ch, QLatin1Char('_'));
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultPath = QDir(docs).filePath(base + QStringLiteral(".md"));

    QString selectedFilter = tr("Markdown (*.md)");
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export session"), defaultPath,
        tr("Markdown (*.md);;Plain text (*.txt);;Trace JSON (*.json)"), &selectedFilter);
    if (path.isEmpty())
        return;
    const bool json = selectedFilter.contains(QStringLiteral("json"))
                      || path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive);
    const bool plain = !json
                       && (selectedFilter.contains(QStringLiteral("txt"))
                           || path.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive));
    if (json) {
        if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            path += QStringLiteral(".json");
    } else if (plain) {
        if (!path.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive))
            path += QStringLiteral(".txt");
    } else if (!path.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".md");
    }

    if (json) {
        if (!safeWriteFile(path, TraceExport::toJson(*session, true).toUtf8())) {
            QMessageBox::warning(this, tr("Export failed"), tr("Cannot write file: %1").arg(path));
            return;
        }
        appendNotice(tr("Exported session trace: %1").arg(path));
        return;
    }

    QString out;
    const QString exportedAt =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    if (plain)
        out = tr("%1\nExported at: %2\n\n").arg(title, exportedAt);
    else
        out = QStringLiteral("# %1\n\n> %2\n\n").arg(title, tr("Exported at: %1").arg(exportedAt));

    for (const AiSessionMessage &message : session->messages) {
        if (message.role == QLatin1String("trace")) {
            if (!plain)
                continue; // the full trace summary is appended at the end of the Markdown to avoid duplicates
            const QJsonDocument document = QJsonDocument::fromJson(message.text.toUtf8());
            if (!document.isObject())
                continue;
            const ToolTraceText trace = describeToolTrace(document.object());
            if (trace.name.isEmpty())
                continue;
            out += tr("[Tool] %1: %2\n\n").arg(trace.name, trace.summary);
            continue;
        }
        if (message.role == QLatin1String("notice")) {
            out += plain ? tr("[Note] %1\n\n").arg(message.text)
                         : QStringLiteral("> %1\n\n").arg(
                               QString(message.text).replace(QLatin1Char('\n'),
                                                             QStringLiteral("\n> ")));
            continue;
        }
        const bool user = message.role == QLatin1String("user");
        const QString heading = user ? tr("User") : tr("AI");
        if (plain) {
            out += QStringLiteral("【%1】\n%2\n\n").arg(heading, message.text);
        } else {
            out += QStringLiteral("## %1\n\n%2\n\n").arg(heading, message.text);
        }
        if (!message.meta.isEmpty()) {
            if (plain) {
                out += tr("Actions performed:\n%1\n\n").arg(message.meta);
            } else {
                QStringList lines = message.meta.split(QLatin1Char('\n'));
                for (QString &line : lines)
                    line = QStringLiteral("- ") + line;
                out += tr("**Actions performed**\n\n%1\n\n").arg(lines.join(QLatin1Char('\n')));
            }
        }
    }

    // Append the full observability summary as Markdown: usage, tool stats Top-N, per-turn and trace detail
    if (!plain && !session->messages.isEmpty()) {
        out += QStringLiteral("\n\n---\n\n");
        out += TraceExport::toMarkdown(*session);
    }

    if (!safeWriteFile(path, out.toUtf8())) {
        QMessageBox::warning(this, tr("Export failed"),
                             tr("Cannot write file: %1").arg(path));
        return;
    }
    appendNotice(tr("Exported the current session: %1").arg(path));
}

void AiPanel::setLocked(bool locked)
{
    // 「停止」 is not handled here: setRunning enables it separately and it must stay clickable while running.
    // The input is not disabled either: the next question can be edited, only 「发送」 is off (see setRunning).
    // The output area (m_output) is deliberately not disabled: scrolling and copying stay available while running.
    const QVector<QWidget *> widgets = {
        m_sessionFilter,     m_sessionBox,       m_newSessionButton,
        m_renameButton,      m_deleteSessionButton, m_clearButton,    m_exportButton,
        m_historyButton,     m_allowListButton,    m_selectionCheck, m_fileCheck,
        m_traceCheck,        m_sandboxBox,         m_modelBox,       m_httpModelBox,
        m_cliModelBox,       m_backendSettingsButton,
    };
    for (QWidget *widget : widgets) {
        if (widget)
            widget->setEnabled(!locked);
    }
    // On unfreeze, do not enable everything: delete/clear depend on the current session state
    if (!locked)
        updateActionState();
}

void AiPanel::setRunning(bool running)
{
    const bool wasRunning = m_running;
    m_running = running;
    setLocked(running);
    m_sendButton->setEnabled(!running);
    m_stopButton->setEnabled(running);

    if (running) {
        m_busyText = tr("Thinking…");
        m_runClock.start();
        const AiSession *session = m_store.current();
        m_runSessionId = session ? session->id : QString();
        m_elapsedTimer->start();
        updateBusyLabel();
        setBusyIndicator(true);
    } else {
        bool measured = false;
        if (wasRunning && m_runClock.isValid()) {
            m_lastRunMs = m_runClock.elapsed();
            measured = true;
            // Session duration accumulates per session and persists: it does not reset on switch or restart.
            // Switching away mid-run no longer adds the duration to another session.
            if (AiSession *session = m_store.current()) {
                if (m_runSessionId.isEmpty() || session->id == m_runSessionId) {
                    session->activeMs += m_lastRunMs;
                    m_store.markDirty();
                }
            }
        }
        m_elapsedTimer->stop();
        setBusyIndicator(false);
        // Request finished: attach this turn's change summary to the answer, then write to disk,
        // so closing the app does not lose the last turn's trace
        flushExchangeTrace();
        // This turn's duration is saved with the answer message (elapsed_ms), not just a UI label; backend
        // independent, so per-request timing can be analysed after a restart. Another session is never written.
        const AiSession *current = m_store.current();
        if (measured
            && (m_runSessionId.isEmpty()
                || (current && current->id == m_runSessionId)))
            m_store.setLastRoundElapsed(m_lastRunMs);
        flushPendingSave();
        updateSessionDurationLabel();
    }
    emit runningChanged(running);
}

void AiPanel::setBusyStatus(const QString &text)
{
    // Do not light it up once the request ended (possibly in another session), avoiding a leftover spinner
    if (!m_running)
        return;
    m_busyText = text.isEmpty() ? tr("Thinking…") : text;
    updateBusyLabel();
    setBusyIndicator(true);
}

void AiPanel::updateBusyLabel()
{
    if (!m_running)
        return;
    const QString shown = m_busyText.isEmpty() ? tr("Thinking…") : m_busyText;
    const qint64 totalSec = m_runClock.isValid() ? m_runClock.elapsed() / 1000 : 0;
    QString elapsed;
    if (totalSec < 60) {
        elapsed = tr("%1 s").arg(totalSec);
    } else if (totalSec < 3600) {
        elapsed = tr("%1 min %2 s")
                      .arg(totalSec / 60)
                      .arg(totalSec % 60, 2, 10, QLatin1Char('0'));
    } else {
        elapsed = tr("%1 h %2 min")
                      .arg(totalSec / 3600)
                      .arg((totalSec % 3600) / 60, 2, 10, QLatin1Char('0'));
    }
    // Duration first: the status text can be long (e.g. 「正在执行命令：…」), and when clipped on the right
    // the elapsed time must stay visible at least; the full text goes into the tooltip.
    m_busyLabel->setText(tr("Running for %1 · %2").arg(elapsed, shown));
    m_busyLabel->setToolTip(tr("Running for %1\n%2").arg(elapsed, shown));
    updateSessionDurationLabel();
}

void AiPanel::updateSessionDurationLabel()
{
    if (!m_sessionDurationLabel)
        return;
    const AiSession *session = m_store.current();
    qint64 totalMs = session ? session->activeMs : 0;
    // While running, include this turn's elapsed time so the label is the session total, not the last snapshot
    if (m_running && m_runClock.isValid())
        totalMs += m_runClock.elapsed();
    QString text = tr("Total session time %1").arg(formatDuration(totalMs));
    // Running usage should be visible too: hang the session's cumulative tokens on the label (hidden at 0)
    const qint64 totalTokens = session
        ? session->promptTokens + session->completionTokens
        : 0;
    if (totalTokens > 0)
        text += QStringLiteral(" · ") + tr("tokens %1").arg(totalTokens);
    m_sessionDurationLabel->setText(text);
}

QString AiPanel::lastRunDurationText() const
{
    return formatDuration(m_lastRunMs);
}

void AiPanel::clearOutput()
{
    AiSession *session = m_store.current();
    if (!session)
        return;
    session->messages.clear();
    session->promptTokens = 0;
    session->completionTokens = 0;
    session->cost = 0.0;
    session->costKnown = true;
    session->activeMs = 0; // clearing the session zeroes total duration too, matching the usage stats
    session->taskId.clear(); // a cleared conversation is a new task; the next question starts one
    session->externalSessionId.clear(); // the old external session holds cleared context, so no resume
    m_visibleMessageCount = kMessagePageSize;
    m_store.markDirty(); // messages were changed directly, the store cannot tell, so mark explicitly
    m_exchangeActions.clear();
    m_usageBySession.remove(session->id);
    flushPendingSave();
    renderOutput();
    updateSessionDurationLabel();
}

AiPanel::UsageTotals &AiPanel::currentUsageTotals()
{
    const AiSession *session = m_store.current();
    static UsageTotals fallback;
    if (!session)
        return fallback;
    auto it = m_usageBySession.find(session->id);
    if (it == m_usageBySession.end()) {
        // Restored from the persisted value after a session switch/restart, not recounted from 0
        UsageTotals loaded;
        loaded.promptTokens = session->promptTokens;
        loaded.completionTokens = session->completionTokens;
        loaded.cachedTokens = session->cachedTokens;
        loaded.cost = session->cost;
        loaded.costKnown = session->costKnown;
        it = m_usageBySession.insert(session->id, loaded);
    }
    return *it;
}

QString AiPanel::recordUsage(int promptTokens, int completionTokens, double cost,
                             int cachedTokens, const QString &backend)
{
    UsageTotals &totals = currentUsageTotals();
    totals.promptTokens += qMax(0, promptTokens);
    totals.completionTokens += qMax(0, completionTokens);
    totals.cachedTokens += qMax(0, cachedTokens);
    if (cost < 0)
        totals.costKnown = false; // no price configured this time: the total is only partial
    else
        totals.cost += cost;

    // Usage persists with the session, or 「本会话累计」 restarts from 0 after a restart and the label misleads
    if (AiSession *session = m_store.current()) {
        session->promptTokens = totals.promptTokens;
        session->completionTokens = totals.completionTokens;
        session->cachedTokens = totals.cachedTokens;
        session->cost = totals.cost;
        session->costKnown = totals.costKnown;
        // Split per backend: after switching backends in one session, the two usages stay separate
        const QString key = backend.isEmpty() ? QStringLiteral("unknown") : backend;
        QJsonObject per = session->usageByBackend.value(key).toObject();
        per.insert(QStringLiteral("prompt_tokens"),
                   per.value(QStringLiteral("prompt_tokens")).toDouble()
                       + qMax(0, promptTokens));
        per.insert(QStringLiteral("completion_tokens"),
                   per.value(QStringLiteral("completion_tokens")).toDouble()
                       + qMax(0, completionTokens));
        per.insert(QStringLiteral("cached_tokens"),
                   per.value(QStringLiteral("cached_tokens")).toDouble()
                       + qMax(0, cachedTokens));
        if (cost >= 0)
            per.insert(QStringLiteral("cost"),
                       per.value(QStringLiteral("cost")).toDouble() + cost);
        session->usageByBackend.insert(key, per);
        m_store.markDirty();
        scheduleSave();
    }
    // Live incremental reports while running also refresh the session time/usage label immediately
    updateSessionDurationLabel();

    const qint64 total = totals.promptTokens + totals.completionTokens;
    QString text = tr("Session total: tokens %1 (input %2 / output %3)")
                       .arg(total)
                       .arg(totals.promptTokens)
                       .arg(totals.completionTokens);
    if (totals.costKnown)
        text += tr(" · Estimated cost ¥%1").arg(totals.cost, 0, 'f', 4);
    else if (totals.cost > 0)
        text += tr(" · Estimated cost ¥%1 (no price configured for some requests)").arg(totals.cost, 0, 'f', 4);
    else
        text += tr(" · No price configured; cost not estimated");
    if (totals.cachedTokens > 0 && totals.promptTokens > 0) {
        text += tr(" · Cache hits %1 (%2%)")
                    .arg(totals.cachedTokens)
                    .arg(100.0 * double(totals.cachedTokens) / double(totals.promptTokens),
                         0, 'f', 1);
    }
    return text;
}

QString AiPanel::currentTaskId() const
{
    const AiSession *session = m_store.current();
    return session ? session->taskId : QString();
}

void AiPanel::setCurrentTaskId(const QString &taskId)
{
    AiSession *session = m_store.current();
    if (!session || session->taskId == taskId)
        return;
    session->taskId = taskId;
    m_store.markDirty();
    scheduleSave();
}

void AiPanel::noteBudgetExhausted(qint64 promptBudget)
{
    // The resume budget for one task is capped at 4M: enough for most refactors, without unbounded growth.
    constexpr qint64 kMaxTaskPromptBudget = 4000000;
    if (promptBudget > 0)
        m_taskPromptBudget = qMin(promptBudget, kMaxTaskPromptBudget);
}

qint64 AiPanel::takeTaskPromptBudget()
{
    const qint64 budget = m_taskPromptBudget;
    m_taskPromptBudget = 0;
    return budget;
}

// Double-clicking the splitter restores the default output/input split and persists the reset state
bool AiPanel::eventFilter(QObject *obj, QEvent *event)
{
    // Output viewport width changed: bubble width and cap must be recomputed, coalesced into the render debounce.
    if (m_output && obj == m_output->viewport() && event->type() == QEvent::Resize) {
        if (m_output->viewport()->width() != m_renderedViewportWidth)
            scheduleRerender();
        return QWidget::eventFilter(obj, event);
    }
    if (m_splitter && obj == m_splitter->handle(1)
        && event->type() == QEvent::MouseButtonDblClick) {
        m_splitter->setSizes({520, 220});
        QSettings().setValue(QStringLiteral("ui/aiSplitter"), m_splitter->saveState());
        return true;
    }
    return QWidget::eventFilter(obj, event);
}

void AiPanel::retranslate()
{
    m_newSessionButton->setText(tr("New session"));
    m_renameButton->setText(tr("Rename"));
    m_deleteSessionButton->setText(tr("Delete"));
    m_sessionFilter->setPlaceholderText(tr("Search sessions (title or content)"));
    refreshSessionCombo();
    m_input->setPlaceholderText(tr("Type your question; press Ctrl+Enter to send"));
    m_selectionCheck->setText(tr("Include selected code"));
    m_fileCheck->setText(tr("Include current file"));
    if (m_traceCheck) {
        m_traceCheck->setText(tr("Show execution trace"));
        m_traceCheck->setToolTip(
            tr("Show the name, arguments, duration and result size of each AI tool call in the"
               " conversation"));
    }
    if (m_sandboxBox) {
        m_sandboxBox->setItemText(0, tr("Read-only"));
        m_sandboxBox->setItemText(1, tr("Workspace writable"));
        m_sandboxBox->setItemText(2, tr("Full access"));
        m_sandboxBox->setToolTip(
            tr("Read-only: the AI cannot modify files. Workspace writable: it can read and"
               " modify the current project. Full access: it can also reach paths outside the"
               " project; use with caution."));
    }
    m_modelLabel->setText(tr("AI backend"));
    if (m_modelBox->count() > 0)
        m_modelBox->setItemText(0, tr("TRAE CLI"));
    if (m_httpModelLabel) {
        m_httpModelLabel->setText(tr("Model"));
        m_httpModelBox->setToolTip(tr("Choose a model for the current AI backend; you can also type a model name and"
                                      " press Enter to apply."));
    }
    updateBackendSettingsButton();
    if (m_cliModelLabel) {
        m_cliModelLabel->setText(tr("TRAE CLI model"));
        m_cliModelBox->lineEdit()->setPlaceholderText(tr("Default model"));
        m_cliModelBox->setToolTip(tr("Choose a built-in TRAE CLI model; leave empty to use the CLI default model."));
    }
    // Do not overwrite a real transient status (e.g. 「正在执行命令：…」) with the placeholder while a request runs
    if (!m_running)
        m_busyLabel->setText(tr("Thinking…"));
    m_sendButton->setText(tr("Send"));
    m_stopButton->setText(tr("Stop"));
    m_clearButton->setText(tr("Clear"));
    m_exportButton->setText(tr("Export"));
    m_exportButton->setToolTip(tr("Export the current session as Markdown or plain text"));
    m_historyButton->setText(tr("Edit history"));
    m_allowListButton->setText(tr("Command allow list"));
    updateSessionDurationLabel();
}
