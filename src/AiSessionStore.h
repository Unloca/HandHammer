// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AISESSIONSTORE_H
#define AISESSIONSTORE_H

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <functional>

// One session message: role is "user" / "assistant" / "notice"
// or "trace" (collapsible execution trace; text holds the compact JSON of toolEvents)
// meta is assistant-only: summarizes the edits/commands run for this answer, replayed to
// the model after a restart
// checkpoint is user-only: id of the workspace checkpoint auto-created before this
// question was sent, used by the one-click rollback in the chat view
// elapsedMs is for this round's message only: active duration of the request in
// milliseconds, backend-independent, still statable by field after a restart
// tag is notice-only: a language-independent stable category (e.g. "source-switch") for
// batch cleanup
struct AiSessionMessage
{
    QString role;
    QString text;
    QString meta;
    QString checkpoint;
    QString tag;
    qint64 elapsedMs = 0;
};

// One AI session: messages in chronological order, title derived from the first user message
struct AiSession
{
    QString id;
    QDateTime created;
    QDateTime updated;
    QString title; // user-defined title; derived from the first question when empty
    QString draft; // unsent draft in the input box, restored on session/project switch or restart
    // Cumulative session usage: persisted to JSON so "total for this session" does not
    // restart from 0 after a restart
    qint64 promptTokens = 0;
    qint64 completionTokens = 0;
    // Input tokens hitting the server-side prefix cache: read together with promptTokens
    // to get the hit rate
    qint64 cachedTokens = 0;
    double cost = 0.0;
    bool costKnown = true; // false if any request had no configured price
    // Usage split by backend: key is the provider id (openai / external), so the cost
    // structure of the in-house loop and traecli can be assessed separately.
    QJsonObject usageByBackend;
    // Cumulative session active time (ms): added up after each round, still shown after a restart
    qint64 activeMs = 0;
    // Compact JSON of tool-side state (evidence ledger + read coverage), reused after a
    // restart to avoid re-reading files.
    QString toolState;
    // Current task id: shared across answers, the task-level budget accumulates on it;
    // cleared when the session is cleared or the task changes.
    QString taskId;
    // Session id of the external command backend (traecli): the next round continues with
    // `exec resume <id>`, preserving the full tool trace and avoiding re-reading files in a
    // fresh process each round. Cleared when messages are cleared or rolled back.
    QString externalSessionId;
    // Model source of the latest request: silently restored when switching back to this session.
    // backend is "openai" / "external"; profileId is only used by the API backend;
    // an empty model means the TRAE CLI default model.
    QString aiBackend;
    QString aiProfileId;
    QString aiModel;
    // Number of prefix messages archived to the sidecar file: messages[0..archivedMessages)
    // are still kept in memory but no longer written to the main session file, which only
    // writes the active tail after them (see AiSessionStore::save).
    int archivedMessages = 0;
    QVector<AiSessionMessage> messages;

    QString derivedTitle() const; // empty string with no user messages; the UI picks the placeholder
    QString displayTitle() const; // custom title takes priority, else fall back to derivedTitle
};

// Session history read/write: stored in <project>/.handhammer/ai_sessions.json once a
// project directory is opened, otherwise falls back to
// QStandardPaths::AppDataLocation/ai_sessions.json
class AiSessionStore
{
public:
    void setFilePath(const QString &path); // switch session file (path only, no read/write)
    const QString &filePath() const { return m_filePath; }

    static QString defaultFilePath();                     // session file when no directory is open
    static QString projectFilePath(const QString &root);  // session file inside the project directory

    void load();
    bool save(); // returns early when nothing changed, avoiding repeated serialization and writes

    const QVector<AiSession> &sessions() const { return m_sessions; }
    int currentIndex() const { return m_current; }

    int createSession();              // create an empty session, switch to it, return its index
    void removeSession(int index);    // fixes up current automatically after removal
    void setCurrentIndex(int index);
    // Session draft (unsent input): returns true when the content changed
    bool setSessionDraft(int index, const QString &draft);
    // Custom title; an empty string restores "auto-generated from the first question".
    // Returns true when changed
    bool setSessionTitle(int index, const QString &title);
    // Called after the UI edits session content directly (e.g. clearing messages) so the
    // next save persists it
    void markDirty() { m_dirty = true; }
    void pushMessage(const QString &role, const QString &text,
                     const QString &tag = QString());             // append a new message
    void appendToLast(const QString &role, const QString &text);  // append to the last same-role message
    // Delete matching messages in the current session, returning the count; used to clean
    // up non-conversation records such as switch notices
    int removeMessages(const std::function<bool(const AiSessionMessage &)> &match);
    // Write meta to the last message of the same role within this round (after the latest
    // user message); notices in between do not break the match. Creates an empty-body
    // message to carry the summary when this round has no message of that role yet.
    // Returns whether anything changed.
    bool setLastMeta(const QString &role, const QString &meta);
    // Attach a checkpoint id to the latest user message (called after creating the
    // checkpoint, before sending). Returns whether anything changed.
    bool setLastUserCheckpoint(const QString &checkpoint);
    // Record this round's active duration: prefer the answer message, fall back to the
    // round's last message for tool-only or failed rounds.
    bool setLastRoundElapsed(qint64 elapsedMs);
    // Keep the question owning checkpoint and delete every later message (answers, notices,
    // traces). Returns -1 if the checkpoint is not found, else the number deleted.
    int truncateAfterUserCheckpoint(const QString &checkpoint);
    // Trim the trailing chars characters of the last message of the same role; an empty
    // result removes the whole message. Returns whether anything changed.
    bool dropTrailing(const QString &role, int chars);
    // Current session's tool state (evidence + read coverage): read returns the compact
    // JSON verbatim; writing marks dirty only when the content changed, so the regular
    // save cadence persists it.
    QString currentToolState() const;
    bool setCurrentToolState(const QString &state);
    AiSession *current();
    const AiSession *current() const;

private:
    // Archive sidecar path: <session file>.archive/<sessionId>.jsonl
    QString archivePathFor(const QString &sessionId) const;
    // Discard a session's archive: delete the sidecar file and reset archivedMessages to 0
    void resetArchive(AiSession &session) const;

    QString m_filePath = defaultFilePath();
    QVector<AiSession> m_sessions;
    int m_current = -1;
    bool m_dirty = false; // skip rewriting the whole file when nothing changed since load
};

#endif // AISESSIONSTORE_H
