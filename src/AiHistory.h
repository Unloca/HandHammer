// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AIHISTORY_H
#define AIHISTORY_H

#include <QJsonObject>
#include <QString>
#include <QVector>

#include "AiSessionStore.h"
#include "TokenBudget.h"

// One tool call inside the session history.
// Unlike a plain-text summary, the original arguments and result summary are kept, so replay to the
// model can be trimmed by budget and HTTP backends can reuse OpenAI's tool_calls / tool message structure.
struct AiHistoryToolCall
{
    QString name;     // Tool name requested by the model
    QString executed; // Tool name actually executed (after alias mapping, may be empty)
    QJsonObject args;
    QJsonObject result;
    bool ok = true;
    bool cached = false;
    qint64 elapsedMs = -1;
};

// One conversation history entry: role is user / assistant; tools only hang off assistant.
struct AiHistoryEntry
{
    QString role;
    QString text;
    // Used for replay only when there is no trace (older sessions); with a trace, tools carry the detail
    QString meta;
    QVector<AiHistoryToolCall> tools;
};

// Builds structured history from session messages.
// trace messages (toolEvent JSON) attach to the most recent assistant entry instead of being dropped.
// Budget is filled newest first: trim by message count / text chars, then a second token budget pass over
// tool payloads that keeps the newest calls and drops older ones over budget.
QVector<AiHistoryEntry> buildAiHistory(const QVector<AiSessionMessage> &messages, int maxMessages,
                                       int maxTextChars, qint64 maxToolTokens,
                                       const TokenizerSpec &tokenizer = TokenizerSpec());

// Renders one tool call as a compact single line for external-command backends (no tool_calls protocol).
QString historyToolCallLine(const AiHistoryToolCall &call);

// Stable tool_call_id: a position in the history always maps to the same id, so it does not drift on resend.
QString historyToolCallId(int entryIndex, int toolIndex);

#endif // AIHISTORY_H
