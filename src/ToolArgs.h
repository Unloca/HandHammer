// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TOOLARGS_H
#define TOOLARGS_H

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QtGlobal>

// Integer tool arguments: models occasionally send numbers as strings, so accept both.
inline int intArgument(const QJsonObject &args, const QString &key, int fallback)
{
    const QJsonValue value = args.value(key);
    if (value.isDouble())
        return value.toInt();
    if (value.isString()) {
        bool ok = false;
        const int parsed = value.toString().trimmed().toInt(&ok);
        if (ok)
            return parsed;
    }
    return fallback;
}

inline QString argString(const QJsonObject &args, const char *key)
{
    return args.value(QLatin1String(key)).toString().trimmed();
}

inline int argInt(const QJsonObject &args, const char *key, int fallback)
{
    const QJsonValue value = args.value(QLatin1String(key));
    return value.isDouble() ? value.toInt() : fallback;
}

// Models often send boolean arguments as the strings "true"/"false"; accept both forms
inline bool argBool(const QJsonObject &args, const char *key)
{
    const QJsonValue value = args.value(QLatin1String(key));
    if (value.isBool())
        return value.toBool();
    return value.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
}

// Tool result caps: default value and hard limit, so the model cannot pull the whole
// project into context at once
inline int argLimit(const QJsonObject &args, int defaultValue, int maxValue)
{
    return qBound(1, argInt(args, "limit", defaultValue), maxValue);
}

#endif // TOOLARGS_H
