// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "LspManager.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

namespace {

QString diagnosticHoverText(const QJsonValue &contents)
{
    if (contents.isString())
        return contents.toString();
    if (contents.isObject()) {
        const QJsonObject object = contents.toObject();
        const QString value = object.value(QStringLiteral("value")).toString();
        return value.isEmpty() ? QString() : value;
    }
    if (contents.isArray()) {
        QStringList parts;
        for (const QJsonValue &item : contents.toArray()) {
            const QString text = diagnosticHoverText(item);
            if (!text.isEmpty())
                parts << text;
        }
        return parts.join(QStringLiteral("\n"));
    }
    return {};
}

QString editUri(const QJsonObject &edit)
{
    return edit.value(QStringLiteral("textDocument"))
        .toObject()
        .value(QStringLiteral("uri"))
        .toString();
}

void appendEdits(const QJsonObject &container, QHash<QString, QVector<LspTextEdit>> *out)
{
    const QString uri = editUri(container);
    if (uri.isEmpty())
        return;
    QVector<LspTextEdit> edits;
    for (const QJsonValue &value : container.value(QStringLiteral("edits")).toArray()) {
        const QJsonObject item = value.toObject();
        const QJsonObject range = item.value(QStringLiteral("range")).toObject();
        LspTextEdit edit;
        edit.startLine = range.value(QStringLiteral("start")).toObject().value(QStringLiteral("line")).toInt();
        edit.startCharacter =
            range.value(QStringLiteral("start")).toObject().value(QStringLiteral("character")).toInt();
        edit.endLine = range.value(QStringLiteral("end")).toObject().value(QStringLiteral("line")).toInt();
        edit.endCharacter =
            range.value(QStringLiteral("end")).toObject().value(QStringLiteral("character")).toInt();
        edit.newText = item.value(QStringLiteral("newText")).toString();
        edits.append(edit);
    }
    if (!edits.isEmpty())
        out->insert(QUrl(uri).toLocalFile(), edits);
}

} // namespace

LspManager::LspManager(QObject *parent)
    : QObject(parent)
{
}

LspManager::~LspManager()
{
    if (m_client) {
        m_client->stop();
        m_client->deleteLater();
    }
}

QString LspManager::findServer()
{
    const QString fromEnv = qEnvironmentVariable("HANDHAMMER_CLANGD").trimmed();
    if (!fromEnv.isEmpty())
        return fromEnv;
    return QStandardPaths::findExecutable(QStringLiteral("clangd"));
}

void LspManager::setProjectRoot(const QString &root)
{
    if (m_client) {
        m_client->stop();
        m_client->deleteLater();
        m_client = nullptr;
    }
    m_openDocs.clear();
    m_diagnostics.clear();
    m_root = QFileInfo(root).absoluteFilePath();
    m_program.clear();

    if (root.trimmed().isEmpty() || !QFileInfo(root).isDir()) {
        m_status.clear();
        emit statusChanged(m_status);
        return;
    }

    m_program = findServer();
    if (m_program.isEmpty()) {
        m_status = tr("clangd not found; C/C++ diagnostics are disabled");
        emit statusChanged(m_status);
        emit unavailable(m_status);
        return;
    }

    m_client = new LspClient(this);
    m_client->setServerProgram(m_program);
    connect(m_client, &LspClient::initialized, this, [this]() {
        m_status = tr("clangd ready (diagnostics/hover/completion/rename)");
        emit statusChanged(m_status);
        replayOpenDocuments();
    });
    connect(m_client, &LspClient::diagnosticsReady, this,
            [this](const QString &path, const QVector<LspDiagnostic> &diagnostics) {
                const QString key = normalized(path);
                if (diagnostics.isEmpty())
                    m_diagnostics.remove(key);
                else
                    m_diagnostics.insert(key, diagnostics);
                emit diagnosticsUpdated(key);
            });
    connect(m_client, &LspClient::failed, this, [this](const QString &message) {
        m_status = message;
        emit statusChanged(m_status);
        emit unavailable(message);
    });
    connect(m_client, &LspClient::log, this, [this](const QString &text) {
        emit serverLog(text);
    });

    QString error;
    if (!m_client->start(m_root, &error)) {
        m_status = tr("Failed to start clangd: %1").arg(error);
        emit statusChanged(m_status);
        emit unavailable(m_status);
    }
}

bool LspManager::isReady() const
{
    return m_client && m_client->isReady();
}

QString LspManager::normalized(const QString &path) const
{
    return QFileInfo(path).absoluteFilePath();
}

QString LspManager::languageIdForPath(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("c"))
        return QStringLiteral("c");
    if (suffix == QLatin1String("m"))
        return QStringLiteral("objective-c");
    if (suffix == QLatin1String("mm"))
        return QStringLiteral("objective-cpp");
    return QStringLiteral("cpp");
}

bool LspManager::supportsPath(const QString &path)
{
    static const QSet<QString> suffixes{
        QStringLiteral("c"),   QStringLiteral("cc"),  QStringLiteral("cpp"),
        QStringLiteral("cxx"), QStringLiteral("c++"), QStringLiteral("h"),
        QStringLiteral("hh"),  QStringLiteral("hpp"), QStringLiteral("hxx"),
        QStringLiteral("h++"), QStringLiteral("ipp"), QStringLiteral("inl"),
        QStringLiteral("m"),   QStringLiteral("mm")};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

void LspManager::openDocument(const QString &path, const QString &text)
{
    if (!supportsPath(path) || path.isEmpty())
        return;
    const QString key = normalized(path);
    OpenDocument document{text, languageIdForPath(path)};
    m_openDocs.insert(key, document);
    if (isReady())
        m_client->didOpen(key, document.languageId, text);
}

void LspManager::changeDocument(const QString &path, const QString &text)
{
    if (!supportsPath(path) || path.isEmpty())
        return;
    const QString key = normalized(path);
    auto it = m_openDocs.find(key);
    if (it == m_openDocs.end()) {
        openDocument(path, text);
        return;
    }
    it.value().text = text;
    if (isReady())
        m_client->didChange(key, text);
}

void LspManager::closeDocument(const QString &path)
{
    const QString key = normalized(path);
    m_openDocs.remove(key);
    m_diagnostics.remove(key);
    if (isReady())
        m_client->didClose(key);
}

QVector<LspDiagnostic> LspManager::diagnostics(const QString &path) const
{
    return m_diagnostics.value(normalized(path));
}

void LspManager::replayOpenDocuments()
{
    if (!isReady())
        return;
    for (auto it = m_openDocs.constBegin(); it != m_openDocs.constEnd(); ++it)
        m_client->didOpen(it.key(), it.value().languageId, it.value().text);
}

QString LspManager::hover(const QString &path, int line, int character)
{
    if (!isReady() || !supportsPath(path))
        return {};
    const QJsonObject params{
        {QStringLiteral("textDocument"),
         QJsonObject{{QStringLiteral("uri"), QUrl::fromLocalFile(normalized(path)).toString()}}},
        {QStringLiteral("position"),
         QJsonObject{{QStringLiteral("line"), line}, {QStringLiteral("character"), character}}}};
    bool ok = false;
    const QJsonObject result = m_client->requestSync(QStringLiteral("textDocument/hover"), params,
                                                     700, &ok);
    if (!ok)
        return {};
    QString text = diagnosticHoverText(result.value(QStringLiteral("contents"))).trimmed();
    if (text.size() > 4000)
        text = text.left(4000) + QStringLiteral("…");
    return text;
}

QStringList LspManager::completion(const QString &path, int line, int character, int limit)
{
    QStringList items;
    if (!isReady() || !supportsPath(path))
        return items;
    const QJsonObject params{
        {QStringLiteral("textDocument"),
         QJsonObject{{QStringLiteral("uri"), QUrl::fromLocalFile(normalized(path)).toString()}}},
        {QStringLiteral("position"),
         QJsonObject{{QStringLiteral("line"), line}, {QStringLiteral("character"), character}}}};
    bool ok = false;
    const QJsonValue result = m_client->requestSyncValue(QStringLiteral("textDocument/completion"),
                                                         params, 700, &ok);
    if (!ok)
        return items;
    QJsonArray array = result.toArray();
    if (array.isEmpty())
        array = result.toObject().value(QStringLiteral("items")).toArray();
    QSet<QString> seen;
    for (const QJsonValue &value : array) {
        const QJsonObject item = value.toObject();
        QString text = item.value(QStringLiteral("insertText")).toString();
        if (text.isEmpty())
            text = item.value(QStringLiteral("textEdit"))
                       .toObject()
                       .value(QStringLiteral("newText"))
                       .toString();
        if (text.isEmpty())
            text = item.value(QStringLiteral("label")).toString();
        if (text.isEmpty() || seen.contains(text))
            continue;
        seen.insert(text);
        items.append(text);
        if (items.size() >= limit)
            break;
    }
    return items;
}

QJsonObject LspManager::rename(const QString &path, int line, int character, const QString &newName)
{
    if (!isReady() || !supportsPath(path) || newName.trimmed().isEmpty())
        return {};
    const QJsonObject params{
        {QStringLiteral("textDocument"),
         QJsonObject{{QStringLiteral("uri"), QUrl::fromLocalFile(normalized(path)).toString()}}},
        {QStringLiteral("position"),
         QJsonObject{{QStringLiteral("line"), line}, {QStringLiteral("character"), character}}},
        {QStringLiteral("newName"), newName}};
    bool ok = false;
    const QJsonObject result =
        m_client->requestSync(QStringLiteral("textDocument/rename"), params, 1500, &ok);
    return ok ? result : QJsonObject{};
}

QHash<QString, QVector<LspTextEdit>> LspManager::parseWorkspaceEdit(const QJsonObject &edit)
{
    QHash<QString, QVector<LspTextEdit>> result;
    const QJsonObject changes = edit.value(QStringLiteral("changes")).toObject();
    for (auto it = changes.constBegin(); it != changes.constEnd(); ++it) {
        QVector<LspTextEdit> edits;
        for (const QJsonValue &value : it.value().toArray()) {
            const QJsonObject item = value.toObject();
            const QJsonObject range = item.value(QStringLiteral("range")).toObject();
            LspTextEdit textEdit;
            textEdit.startLine =
                range.value(QStringLiteral("start")).toObject().value(QStringLiteral("line")).toInt();
            textEdit.startCharacter = range.value(QStringLiteral("start"))
                                          .toObject()
                                          .value(QStringLiteral("character"))
                                          .toInt();
            textEdit.endLine =
                range.value(QStringLiteral("end")).toObject().value(QStringLiteral("line")).toInt();
            textEdit.endCharacter =
                range.value(QStringLiteral("end")).toObject().value(QStringLiteral("character")).toInt();
            textEdit.newText = item.value(QStringLiteral("newText")).toString();
            edits.append(textEdit);
        }
        if (!edits.isEmpty())
            result.insert(QUrl(it.key()).toLocalFile(), edits);
    }
    for (const QJsonValue &value : edit.value(QStringLiteral("documentChanges")).toArray()) {
        const QJsonObject change = value.toObject();
        if (change.contains(QStringLiteral("kind")))
            continue; // resourceOperations (create/delete/rename files) are not applied yet
        appendEdits(change, &result);
    }
    return result;
}
