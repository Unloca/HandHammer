// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef LSPMANAGER_H
#define LSPMANAGER_H

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include "LspClient.h"

struct LspTextEdit
{
    int startLine = 0;
    int startCharacter = 0;
    int endLine = 0;
    int endCharacter = 0;
    QString newText;
};

// Feeds clangd diagnostics into the editor and exposes synchronous hover/completion/rename
// entry points. Enabled for C/C++ sources only; degrades gracefully when clangd is missing
// without affecting other features.
class LspManager : public QObject
{
    Q_OBJECT

public:
    explicit LspManager(QObject *parent = nullptr);
    ~LspManager() override;

    // Called when a project opens: locate clangd and start it; an empty root shuts it down.
    void setProjectRoot(const QString &root);
    bool isAvailable() const { return !m_program.isEmpty(); }
    bool isReady() const;
    QString statusText() const { return m_status; }

    void openDocument(const QString &path, const QString &text);
    void changeDocument(const QString &path, const QString &text);
    void closeDocument(const QString &path);
    QVector<LspDiagnostic> diagnostics(const QString &path) const;

    QString hover(const QString &path, int line, int character);
    QStringList completion(const QString &path, int line, int character, int limit = 50);
    // Returns clangd's WorkspaceEdit; the caller applies the text edits to the files.
    QJsonObject rename(const QString &path, int line, int character, const QString &newName);
    static QHash<QString, QVector<LspTextEdit>> parseWorkspaceEdit(const QJsonObject &edit);

    static bool supportsPath(const QString &path);

signals:
    void diagnosticsUpdated(const QString &path);
    void statusChanged(const QString &status);
    void unavailable(const QString &reason);
    void serverLog(const QString &text);

private:
    static QString findServer();
    static QString languageIdForPath(const QString &path);
    QString normalized(const QString &path) const;
    void replayOpenDocuments();

    LspClient *m_client = nullptr;
    QString m_root;
    QString m_program;
    QString m_status;
    struct OpenDocument
    {
        QString text;
        QString languageId;
    };
    QHash<QString, OpenDocument> m_openDocs;
    QHash<QString, QVector<LspDiagnostic>> m_diagnostics;
};

#endif // LSPMANAGER_H
