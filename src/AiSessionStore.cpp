// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "AiSessionStore.h"

#include "LegacyPaths.h"
#include "SafeFileWriter.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace {

// Session count cap, so the history file cannot grow without bound
constexpr int kMaxSessions = 50;
// Maximum number of characters taken from a title
constexpr int kTitleChars = 24;
// Active message cap per session: past this threshold earlier messages are archived to a
// sidecar (append-once / rewritten mirror) and the main session file keeps only the active
// tail, so debounced saves no longer rewrite the whole history after dozens of runs.
constexpr int kArchiveThreshold = 800;
constexpr int kActiveMessages = 400;

QString effectiveStorePath(const QString &filePath)
{
    return filePath.isEmpty() ? AiSessionStore::defaultFilePath() : filePath;
}

QString archiveDirForFile(const QString &sessionFilePath)
{
    const QFileInfo info(sessionFilePath);
    return info.absoluteDir().filePath(info.fileName() + QStringLiteral(".archive"));
}

QJsonObject messageToJson(const AiSessionMessage &message)
{
    QJsonObject entry;
    entry.insert(QStringLiteral("role"), message.role);
    entry.insert(QStringLiteral("text"), message.text);
    if (!message.meta.isEmpty())
        entry.insert(QStringLiteral("meta"), message.meta);
    if (!message.checkpoint.isEmpty())
        entry.insert(QStringLiteral("checkpoint"), message.checkpoint);
    if (!message.tag.isEmpty())
        entry.insert(QStringLiteral("tag"), message.tag);
    if (message.elapsedMs > 0)
        entry.insert(QStringLiteral("elapsed_ms"), static_cast<double>(message.elapsedMs));
    return entry;
}

AiSessionMessage messageFromJson(const QJsonObject &object)
{
    AiSessionMessage message;
    message.role = object.value(QStringLiteral("role")).toString();
    message.text = object.value(QStringLiteral("text")).toString();
    message.meta = object.value(QStringLiteral("meta")).toString();
    message.checkpoint = object.value(QStringLiteral("checkpoint")).toString();
    message.tag = object.value(QStringLiteral("tag")).toString();
    message.elapsedMs = static_cast<qint64>(
        object.value(QStringLiteral("elapsed_ms")).toDouble());
    return message;
}

bool messageHasContent(const AiSessionMessage &message)
{
    return !message.text.isEmpty() || !message.meta.isEmpty()
           || !message.checkpoint.isEmpty();
}

// Read back the archived prefix of a session: one message per line; stop at expected entries.
// Extra lines mean the last archive write succeeded but the main file was not updated yet,
// so truncate to the count recorded in the main file.
QVector<AiSessionMessage> readArchiveMessages(const QString &path, int expected)
{
    QVector<AiSessionMessage> messages;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return messages;
    const QByteArray data = file.readAll();
    file.close();
    const QList<QByteArray> lines = data.split('\n');
    for (const QByteArray &line : lines) {
        if (expected > 0 && messages.size() >= expected)
            break;
        if (line.trimmed().isEmpty())
            continue;
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject())
            continue;
        const AiSessionMessage message = messageFromJson(doc.object());
        if (messageHasContent(message))
            messages.append(message);
    }
    return messages;
}

bool writeArchiveMessages(const QString &path, const AiSession &session, int count)
{
    QByteArray data;
    data.reserve(qMax(0, count) * 160);
    const int limit = qMin(count, session.messages.size());
    for (int i = 0; i < limit; ++i) {
        data += QJsonDocument(messageToJson(session.messages.at(i)))
                    .toJson(QJsonDocument::Compact);
        data += '\n';
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    return safeWriteFile(path, data);
}

QString titleFromText(const QString &text)
{
    QString line = text.trimmed();
    const int newline = line.indexOf(QLatin1Char('\n'));
    if (newline >= 0)
        line = line.left(newline).trimmed();
    if (line.size() > kTitleChars)
        line = line.left(kTitleChars) + QStringLiteral("…");
    return line;
}

} // namespace

QString AiSession::derivedTitle() const
{
    for (const AiSessionMessage &message : messages) {
        if (message.role == QLatin1String("user")) {
            const QString title = titleFromText(message.text);
            if (!title.isEmpty())
                return title;
        }
    }
    return QString();
}

QString AiSession::displayTitle() const
{
    if (!title.trimmed().isEmpty())
        return title.trimmed();
    return derivedTitle();
}

QString AiSessionStore::defaultFilePath()
{
    const QString dir = LegacyPaths::appDataDir();
    if (dir.isEmpty())
        return QString();
    return dir + QStringLiteral("/ai_sessions.json");
}

QString AiSessionStore::projectFilePath(const QString &root)
{
    if (root.isEmpty())
        return defaultFilePath();
    return LegacyPaths::projectDataPath(root, QStringLiteral("ai_sessions.json"));
}

void AiSessionStore::setFilePath(const QString &path)
{
    m_filePath = path.isEmpty() ? defaultFilePath() : path;
}

QString AiSessionStore::archivePathFor(const QString &sessionId) const
{
    if (sessionId.isEmpty())
        return QString();
    return QDir(archiveDirForFile(effectiveStorePath(m_filePath)))
        .filePath(sessionId + QStringLiteral(".jsonl"));
}

void AiSessionStore::resetArchive(AiSession &session) const
{
    if (!session.id.isEmpty()) {
        const QString path = archivePathFor(session.id);
        if (!path.isEmpty() && QFile::exists(path))
            QFile::remove(path);
    }
    session.archivedMessages = 0;
}

void AiSessionStore::load()
{
    m_sessions.clear();
    m_current = -1;
    m_dirty = false;

    QFile file(m_filePath);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray data = file.readAll();
        file.close();
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
        const bool broken = !data.trimmed().isEmpty()
                            && (parseError.error != QJsonParseError::NoError
                                || !doc.isObject());
        if (broken) {
            // The history is the only copy: never overwrite a corrupt file, rename it as an archive first
            const QString backup =
                m_filePath + QStringLiteral(".corrupt-")
                + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
            if (QFile::rename(m_filePath, backup)) {
                qWarning() << "AI session store is corrupt, moved to" << backup;
            } else {
                qWarning() << "AI session store is corrupt and could not be moved:"
                           << m_filePath;
            }
        } else if (doc.isObject()) {
            const QJsonObject root = doc.object();
            const QJsonArray array = root.value(QStringLiteral("sessions")).toArray();
            for (const QJsonValue &value : array) {
                const QJsonObject object = value.toObject();
                AiSession session;
                session.id = object.value(QStringLiteral("id")).toString();
                session.created = QDateTime::fromString(
                    object.value(QStringLiteral("created")).toString(), Qt::ISODate);
                session.updated = QDateTime::fromString(
                    object.value(QStringLiteral("updated")).toString(), Qt::ISODate);
                session.title = object.value(QStringLiteral("title")).toString();
                session.draft = object.value(QStringLiteral("draft")).toString();
                session.taskId = object.value(QStringLiteral("task_id")).toString();
                session.externalSessionId =
                    object.value(QStringLiteral("external_session_id")).toString();
                session.aiBackend = object.value(QStringLiteral("ai_backend")).toString();
                session.aiProfileId = object.value(QStringLiteral("ai_profile_id")).toString();
                session.aiModel = object.value(QStringLiteral("ai_model")).toString();
                session.archivedMessages =
                    qMax(0, object.value(QStringLiteral("archived_messages")).toInt(0));
                const QJsonValue toolState = object.value(QStringLiteral("tool_state"));
                if (toolState.isObject())
                    session.toolState = QString::fromUtf8(
                        QJsonDocument(toolState.toObject()).toJson(QJsonDocument::Compact));
                else if (toolState.isString())
                    session.toolState = toolState.toString();
                const QJsonObject usage = object.value(QStringLiteral("usage")).toObject();
                session.promptTokens = static_cast<qint64>(
                    usage.value(QStringLiteral("prompt_tokens")).toDouble());
                session.completionTokens = static_cast<qint64>(
                    usage.value(QStringLiteral("completion_tokens")).toDouble());
                session.cachedTokens = static_cast<qint64>(
                    usage.value(QStringLiteral("cached_tokens")).toDouble());
                session.cost = usage.value(QStringLiteral("cost")).toDouble();
                session.costKnown = usage.value(QStringLiteral("cost_known")).toBool(true);
                const QJsonValue byBackend =
                    object.value(QStringLiteral("usage_by_backend"));
                if (byBackend.isObject())
                    session.usageByBackend = byBackend.toObject();
                session.activeMs = static_cast<qint64>(
                    object.value(QStringLiteral("active_ms")).toDouble());
                const QJsonArray messages = object.value(QStringLiteral("messages")).toArray();
                for (const QJsonValue &messageValue : messages) {
                    const AiSessionMessage message =
                        messageFromJson(messageValue.toObject());
                    if (messageHasContent(message))
                        session.messages.append(message);
                }
                // Merge the archived prefix back into memory: rendering, export and search
                // still treat the session as complete
                if (session.archivedMessages > 0) {
                    const QString archivePath = archivePathFor(session.id);
                    QVector<AiSessionMessage> archived =
                        readArchiveMessages(archivePath, session.archivedMessages);
                    if (archived.isEmpty()) {
                        qWarning() << "AI session archive missing, history prefix lost:"
                                   << archivePath;
                    } else if (archived.size() < session.archivedMessages) {
                        qWarning() << "AI session archive truncated:" << archivePath << archived.size()
                                   << "of" << session.archivedMessages;
                    }
                    // messages in the main file are the active tail; trust the actually read
                    // prefix count so the next save stays consistent
                    session.archivedMessages = archived.size();
                    archived += session.messages;
                    session.messages = archived;
                }
                if (session.id.isEmpty())
                    session.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                m_sessions.append(session);
            }
            m_current = root.value(QStringLiteral("current")).toInt(-1);
        }
    }

    if (m_sessions.isEmpty())
        createSession();
    else if (m_current < 0 || m_current >= m_sessions.size())
        m_current = m_sessions.size() - 1;
}

bool AiSessionStore::save()
{
    if (!m_dirty)
        return true; // nothing changed after loading: skip re-serializing the whole session file
    const QString path = effectiveStorePath(m_filePath);
    if (path.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(path).absolutePath());

    // Long-session archiving: once messages pass the threshold, mirror the earlier prefix to
    // a sidecar and keep only the active tail in the main file. The archive file is rewritten
    // only when the archive boundary advances (about once per kActiveMessages new messages),
    // so regular debounced saves and streaming no longer rewrite the whole history.
    for (AiSession &session : m_sessions) {
        if (session.archivedMessages > 0
            && session.messages.size() <= session.archivedMessages) {
            // Messages were cleared or rolled back before the boundary (including an empty
            // active tail): invalidate the old archive; the main file writes the full messages
            resetArchive(session);
        }
        if (session.messages.size() > kArchiveThreshold) {
            const int target = session.messages.size() - kActiveMessages;
            if (target > session.archivedMessages) {
                const QString archivePath = archivePathFor(session.id);
                if (writeArchiveMessages(archivePath, session, target))
                    session.archivedMessages = target;
                else
                    qWarning() << "Failed to write AI session archive:" << archivePath;
            }
        }
    }

    // The session history is the only copy: the whole JSON is written atomically, so killing the
    // process cannot leave a truncated file.
    // One message per line: the file stays compact, but read_file can page through it line by line,
    // so the AI need not rely on python3 to review its own session (the file used to be one 200+ KB
    // line).
    QByteArray data;
    data += "{\"version\":2,\"current\":";
    data += QByteArray::number(m_current);
    data += ",\"sessions\":[";
    for (int i = 0; i < m_sessions.size(); ++i) {
        const AiSession &session = m_sessions.at(i);
        QJsonObject head;
        head.insert(QStringLiteral("id"), session.id);
        head.insert(QStringLiteral("created"), session.created.toString(Qt::ISODate));
        head.insert(QStringLiteral("updated"), session.updated.toString(Qt::ISODate));
        if (!session.title.isEmpty())
            head.insert(QStringLiteral("title"), session.title);
        if (!session.draft.isEmpty())
            head.insert(QStringLiteral("draft"), session.draft);
        if (!session.taskId.isEmpty())
            head.insert(QStringLiteral("task_id"), session.taskId);
        if (!session.externalSessionId.isEmpty())
            head.insert(QStringLiteral("external_session_id"), session.externalSessionId);
        if (!session.aiBackend.isEmpty())
            head.insert(QStringLiteral("ai_backend"), session.aiBackend);
        if (!session.aiProfileId.isEmpty())
            head.insert(QStringLiteral("ai_profile_id"), session.aiProfileId);
        if (!session.aiModel.isEmpty())
            head.insert(QStringLiteral("ai_model"), session.aiModel);
        if (session.archivedMessages > 0)
            head.insert(QStringLiteral("archived_messages"), session.archivedMessages);
        if (!session.toolState.isEmpty()) {
            const QJsonDocument state =
                QJsonDocument::fromJson(session.toolState.toUtf8());
            if (state.isObject())
                head.insert(QStringLiteral("tool_state"), state.object());
        }
        if (session.promptTokens || session.completionTokens || session.cost > 0
            || session.cachedTokens > 0) {
            head.insert(QStringLiteral("usage"), QJsonObject{
                {QStringLiteral("prompt_tokens"), static_cast<double>(session.promptTokens)},
                {QStringLiteral("completion_tokens"),
                 static_cast<double>(session.completionTokens)},
                {QStringLiteral("cached_tokens"), static_cast<double>(session.cachedTokens)},
                {QStringLiteral("cost"), session.cost},
                {QStringLiteral("cost_known"), session.costKnown},
            });
        }
        if (!session.usageByBackend.isEmpty())
            head.insert(QStringLiteral("usage_by_backend"), session.usageByBackend);
        if (session.activeMs > 0)
            head.insert(QStringLiteral("active_ms"), static_cast<double>(session.activeMs));
        QByteArray headJson = QJsonDocument(head).toJson(QJsonDocument::Compact);
        headJson.chop(1); // drop the trailing '}' so messages can be appended
        data += (i == 0) ? "\n" : ",\n";
        data += headJson;
        data += ",\"messages\":[";
        const int firstActive = qMin(session.archivedMessages, session.messages.size());
        for (int j = firstActive; j < session.messages.size(); ++j) {
            const AiSessionMessage &message = session.messages.at(j);
            data += (j == firstActive) ? "\n" : ",\n";
            data += QJsonDocument(messageToJson(message)).toJson(QJsonDocument::Compact);
        }
        data += "\n]}";
    }
    data += "\n]}\n";

    const bool ok = safeWriteFile(path, data);
    if (ok)
        m_dirty = false;
    else
        qWarning() << "Failed to write AI session store:" << path;
    return ok;
}

int AiSessionStore::createSession()
{
    AiSession session;
    session.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session.created = QDateTime::currentDateTime();
    session.updated = session.created;
    m_sessions.append(session);
    m_current = m_sessions.size() - 1;
    m_dirty = true;

    // Past the cap, drop the oldest sessions first (the current one is kept at the end)
    while (m_sessions.size() > kMaxSessions) {
        const int victim = (m_current == 0) ? 1 : 0;
        resetArchive(m_sessions[victim]);
        m_sessions.remove(victim);
        m_current = m_sessions.size() - 1;
    }
    return m_current;
}

void AiSessionStore::removeSession(int index)
{
    if (index < 0 || index >= m_sessions.size())
        return;
    resetArchive(m_sessions[index]);
    m_sessions.remove(index);
    m_dirty = true;
    if (m_sessions.isEmpty()) {
        createSession();
        return;
    }
    if (m_current >= m_sessions.size())
        m_current = m_sessions.size() - 1;
    else if (m_current > index)
        --m_current;
}

void AiSessionStore::setCurrentIndex(int index)
{
    if (index >= 0 && index < m_sessions.size() && index != m_current) {
        m_current = index;
        m_dirty = true; // remember the last visited session so reopening goes straight back to it
    }
}

bool AiSessionStore::setSessionDraft(int index, const QString &draft)
{
    if (index < 0 || index >= m_sessions.size())
        return false;
    AiSession &session = m_sessions[index];
    if (session.draft == draft)
        return false;
    session.draft = draft;
    m_dirty = true;
    return true;
}

bool AiSessionStore::setSessionTitle(int index, const QString &title)
{
    if (index < 0 || index >= m_sessions.size())
        return false;
    AiSession &session = m_sessions[index];
    const QString trimmed = title.trimmed();
    if (session.title == trimmed)
        return false;
    session.title = trimmed;
    m_dirty = true;
    return true;
}

void AiSessionStore::pushMessage(const QString &role, const QString &text, const QString &tag)
{
    AiSession *session = current();
    if (!session)
        return;
    AiSessionMessage message;
    message.role = role;
    message.text = text;
    message.tag = tag;
    session->messages.append(message);
    session->updated = QDateTime::currentDateTime();
    m_dirty = true;
}

int AiSessionStore::removeMessages(
    const std::function<bool(const AiSessionMessage &)> &match)
{
    AiSession *session = current();
    if (!session || !match)
        return 0;

    int writer = 0;
    int removed = 0;
    bool touchedArchive = false;
    for (int reader = 0; reader < session->messages.size(); ++reader) {
        AiSessionMessage &message = session->messages[reader];
        if (match(message)) {
            if (reader < session->archivedMessages)
                touchedArchive = true;
            ++removed;
            continue;
        }
        if (writer != reader)
            session->messages[writer] = std::move(message);
        ++writer;
    }
    if (removed == 0)
        return 0;
    session->messages.resize(writer);
    // The archived prefix changed, so the old sidecar no longer matches memory: invalidate the
    // archive; the next save rebuilds it from the current content
    if (touchedArchive
        || (session->archivedMessages > 0
            && session->messages.size() <= session->archivedMessages))
        resetArchive(*session);
    session->updated = QDateTime::currentDateTime();
    m_dirty = true;
    return removed;
}

void AiSessionStore::appendToLast(const QString &role, const QString &text)
{
    AiSession *session = current();
    if (!session)
        return;
    if (session->messages.isEmpty() || session->messages.last().role != role) {
        pushMessage(role, text);
        return;
    }
    if (session->messages.size() - 1 < session->archivedMessages)
        resetArchive(*session);
    session->messages.last().text += text;
    session->updated = QDateTime::currentDateTime();
    m_dirty = true;
}

bool AiSessionStore::setLastMeta(const QString &role, const QString &meta)
{
    AiSession *session = current();
    if (!session || role.isEmpty() || meta.trimmed().isEmpty())
        return false;

    // Search only within "this turn": passing the latest user message means that role has no message yet
    for (int i = session->messages.size() - 1; i >= 0; --i) {
        AiSessionMessage &message = session->messages[i];
        if (message.role == role) {
            if (message.meta == meta)
                return false;
            if (i < session->archivedMessages)
                resetArchive(*session);
            message.meta = meta;
            session->updated = QDateTime::currentDateTime();
            m_dirty = true;
            return true;
        }
        if (message.role == QLatin1String("user"))
            break;
    }

    // A pure tool answer has no body: create an assistant message with empty text to carry the summary
    pushMessage(role, QString());
    session = current();
    if (!session || session->messages.isEmpty())
        return false;
    session->messages.last().meta = meta;
    return true;
}

bool AiSessionStore::setLastUserCheckpoint(const QString &checkpoint)
{
    AiSession *session = current();
    if (!session || checkpoint.isEmpty())
        return false;
    for (int i = session->messages.size() - 1; i >= 0; --i) {
        AiSessionMessage &message = session->messages[i];
        if (message.role != QLatin1String("user"))
            continue;
        if (message.checkpoint == checkpoint)
            return false;
        if (i < session->archivedMessages)
            resetArchive(*session);
        message.checkpoint = checkpoint;
        session->updated = QDateTime::currentDateTime();
        m_dirty = true;
        return true;
    }
    return false;
}

bool AiSessionStore::setLastRoundElapsed(qint64 elapsedMs)
{
    AiSession *session = current();
    if (!session || elapsedMs <= 0)
        return false;

    // Search only within this turn (the latest user message onwards): prefer the answer message so
    // the duration replays together with the answer; for tool-only or failed turns with no answer,
    // fall back to the turn's last message, so the duration is not lost.
    int target = -1;
    int fallback = -1;
    for (int i = session->messages.size() - 1; i >= 0; --i) {
        const AiSessionMessage &message = session->messages.at(i);
        if (target < 0 && message.role == QLatin1String("assistant"))
            target = i;
        if (fallback < 0)
            fallback = i;
        if (message.role == QLatin1String("user"))
            break;
    }
    if (target < 0)
        target = fallback;
    if (target < 0)
        return false;

    AiSessionMessage &message = session->messages[target];
    if (message.elapsedMs == elapsedMs)
        return false;
    if (target < session->archivedMessages)
        resetArchive(*session);
    message.elapsedMs = elapsedMs;
    session->updated = QDateTime::currentDateTime();
    m_dirty = true;
    return true;
}

int AiSessionStore::truncateAfterUserCheckpoint(const QString &checkpoint)
{
    AiSession *session = current();
    if (!session || checkpoint.isEmpty())
        return -1;
    for (int i = session->messages.size() - 1; i >= 0; --i) {
        const AiSessionMessage &message = session->messages.at(i);
        if (message.role != QLatin1String("user") || message.checkpoint != checkpoint)
            continue;
        const int removed = session->messages.size() - (i + 1);
        if (removed > 0) {
            session->messages.resize(i + 1);
            // If the rollback point falls inside the archived prefix, the old archive still
            // holds removed content: invalidate it and rebuild on the next save
            if (session->archivedMessages > 0
                && session->messages.size() <= session->archivedMessages)
                resetArchive(*session);
            // History was rolled back and the external session already holds it, so resume is not possible
            session->externalSessionId.clear();
            session->updated = QDateTime::currentDateTime();
            m_dirty = true;
        }
        return removed;
    }
    return -1;
}

bool AiSessionStore::dropTrailing(const QString &role, int chars)
{
    AiSession *session = current();
    if (!session || session->messages.isEmpty() || chars <= 0)
        return false;
    AiSessionMessage &last = session->messages.last();
    if (last.role != role)
        return false;
    last.text.chop(qMin(chars, last.text.size()));
    if (session->messages.size() - 1 < session->archivedMessages)
        resetArchive(*session);
    if (last.text.isEmpty())
        session->messages.removeLast();
    if (session->archivedMessages > 0
        && session->messages.size() <= session->archivedMessages)
        resetArchive(*session);
    // This turn's answer was discarded (retry/fragment) and resume would bring it back, so start a new session
    session->externalSessionId.clear();
    session->updated = QDateTime::currentDateTime();
    m_dirty = true;
    return true;
}

QString AiSessionStore::currentToolState() const
{
    const AiSession *session = current();
    return session ? session->toolState : QString();
}

bool AiSessionStore::setCurrentToolState(const QString &state)
{
    AiSession *session = current();
    if (!session || session->toolState == state)
        return false;
    session->toolState = state;
    m_dirty = true;
    return true;
}

AiSession *AiSessionStore::current()
{
    if (m_current < 0 || m_current >= m_sessions.size())
        return nullptr;
    return &m_sessions[m_current];
}

const AiSession *AiSessionStore::current() const
{
    if (m_current < 0 || m_current >= m_sessions.size())
        return nullptr;
    return &m_sessions[m_current];
}
