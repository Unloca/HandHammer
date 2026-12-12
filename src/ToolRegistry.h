// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TOOLREGISTRY_H
#define TOOLREGISTRY_H

#include <QJsonObject>
#include <QString>

#include <functional>
#include <utility>

// Definition of a synchronous tool. With readOnly/cacheable true, AgentLoop reuses the result within a turn.
struct ToolSpec
{
    QString name;
    QString description;
    QJsonObject parameters;
    bool readOnly = false;
};

using SyncToolFn = std::function<QJsonObject(const QJsonObject &)>;

// Abstract sink for tool registration: tool modules depend only on this interface, not on networking or AgentLoop.
class ToolRegistry
{
public:
    virtual ~ToolRegistry() = default;
    virtual void addTool(const ToolSpec &spec, SyncToolFn fn) = 0;

    // Convenience overload: assembles loose arguments into a ToolSpec to cut boilerplate at each call site.
    void addTool(const QString &name, const QString &description, const QJsonObject &parameters,
                 SyncToolFn fn, bool readOnly = false)
    {
        addTool(ToolSpec{name, description, parameters, readOnly}, std::move(fn));
    }
};

#endif // TOOLREGISTRY_H
