// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
// P0-3: credential migration must not lose the key, must remove the legacy copy,
// and the settings file (which stores plaintext keys) must end up 0600.
#include "AiModelStore.h"
#include "SafeFileWriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

#if defined(Q_OS_UNIX)
#include <sys/stat.h>
#endif

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

static int modeOf(const QString &path)
{
#if defined(Q_OS_UNIX)
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 07777);
#else
    Q_UNUSED(path);
    return -1;
#endif
}

static QJsonObject modelsObject(QSettings &settings)
{
    const QJsonDocument doc =
        QJsonDocument::fromJson(settings.value(QStringLiteral("ai/models")).toString().toUtf8());
    if (!doc.isArray() || doc.array().isEmpty())
        return QJsonObject();
    return doc.array().first().toObject();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 2;

    // 把 QSettings 重定向到临时目录，避免碰用户真实配置
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    QCoreApplication::setOrganizationName(QStringLiteral("HandHammerProbe"));
    QCoreApplication::setApplicationName(QStringLiteral("credential_probe"));

    const QString settingsPath = QSettings().fileName();
    check(settingsPath.startsWith(tmp.path()), QStringLiteral("QSettings redirected to temp dir"));

    // 模拟旧版本：只有 ai/openai/* 单模型配置
    {
        QSettings settings;
        settings.setValue(QStringLiteral("ai/openai/baseUrl"),
                          QStringLiteral("https://legacy.example/v1"));
        settings.setValue(QStringLiteral("ai/openai/model"), QStringLiteral("legacy-model"));
        settings.setValue(QStringLiteral("ai/openai/apiKey"), QStringLiteral("legacy-secret"));
        settings.sync();
    }
    check(QSettings().contains(QStringLiteral("ai/openai/apiKey")),
          QStringLiteral("legacy apiKey installed before migration"));

    // 迁移：key 进入第一条 profile，旧键被删除，models JSON 落盘
    {
        AiModelStore store;
        store.load();
        check(store.profiles().size() == 1, QStringLiteral("legacy config migrated to one profile"));
        check(!store.profiles().isEmpty()
                  && store.profiles().first().apiKey == QStringLiteral("legacy-secret"),
              QStringLiteral("legacy key copied into profile in memory"));
    }

    {
        QSettings settings;
        check(!settings.contains(QStringLiteral("ai/openai/apiKey")),
              QStringLiteral("legacy ai/openai/apiKey removed"));
        const QJsonObject migrated = modelsObject(settings);
        check(migrated.value(QStringLiteral("apiKey")).toString()
                  == QStringLiteral("legacy-secret"),
              QStringLiteral("key persisted in ai/models JSON"));
    }

    check(modeOf(settingsPath) == 0600,
          QStringLiteral("settings file mode is 0600 after migration save (%1)")
              .arg(modeOf(settingsPath), 0, 8));

    // 关键回归：模拟进程退出后重新启动。旧键已删除，如果迁移没落盘，key 会永久丢失。
    {
        AiModelStore reloaded;
        reloaded.load();
        check(!reloaded.profiles().isEmpty()
                  && reloaded.profiles().first().apiKey == QStringLiteral("legacy-secret"),
              QStringLiteral("key survives a fresh load without legacy key"));
        check(!QSettings().contains(QStringLiteral("ai/openai/apiKey")),
              QStringLiteral("fresh load does not recreate legacy key"));
    }

    // 第二条写 key 路径（MainWindow::saveHttpAiConfig）已改为不写 ai/openai/apiKey；
    // 这里确认再次保存模型列表仍不会产生旧键，并且权限保持 0600。
    {
        AiModelStore store;
        store.load();
        check(store.save(), QStringLiteral("explicit save succeeds"));
        check(!QSettings().contains(QStringLiteral("ai/openai/apiKey")),
              QStringLiteral("save() leaves no legacy apiKey"));
        check(modeOf(settingsPath) == 0600,
              QStringLiteral("settings file mode stays 0600 after save"));
    }

    // 新建凭据文件使用 fallbackMode=0600；已有 0600 文件重写后仍为 0600
    {
        const QString credential = QDir(tmp.path()).filePath(QStringLiteral("token.bin"));
        check(safeWriteFile(credential, "token-1", nullptr, 0600),
              QStringLiteral("create credential file"));
        check(modeOf(credential) == 0600, QStringLiteral("new credential file is 0600"));
        check(safeWriteFile(credential, "token-2", nullptr, 0600),
              QStringLiteral("rewrite credential file"));
        check(modeOf(credential) == 0600, QStringLiteral("rewritten credential file stays 0600"));
    }

    QTextStream out(stdout);
    out << (gFailures == 0 ? QStringLiteral("RESULT: PASS\n")
                           : QStringLiteral("RESULT: FAIL (%1)\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
