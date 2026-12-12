// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
// P0-2: verify the three stores save() write complete JSON, including a real
// fork+SIGKILL crash window (not just a normal save).
#include "AiSessionStore.h"
#include "CommandAllowList.h"
#include "FileEditHistory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QTextStream>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>

#if defined(Q_OS_UNIX)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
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

static bool validJsonAt(const QString &path, const char *key, int expected)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return false;
    return doc.object().value(QString::fromUtf8(key)).toArray().size() == expected;
}

static bool validAllowListAt(const QString &path, const QString &projectRoot, int expected)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return false;
    const QJsonObject projects = doc.object().value(QStringLiteral("projects")).toObject();
    const QJsonArray entries =
        projects.value(projectRoot).toObject().value(QStringLiteral("entries")).toArray();
    return entries.size() >= expected;
}

// 子进程持续 save()，父进程在任意时刻 SIGKILL，模拟杀进程/断电。
// 由于三处 save() 都走 QSaveFile 原子替换，目标文件必须始终可解析；
// 一旦读到半截 JSON，validFn() 返回 false。
static bool crashTest(const char *name, const std::function<void()> &saveFn,
                      const std::function<bool()> &validFn, int rounds = 16)
{
#if defined(Q_OS_UNIX)
    int corrupted = 0;
    for (int i = 0; i < rounds; ++i) {
        std::fflush(stdout);
        const pid_t pid = ::fork();
        if (pid == 0) {
            for (;;)
                saveFn();
        }
        if (pid < 0) {
            ++corrupted;
            break;
        }
        ::usleep(1000 + (i % 5) * 600);
        ::kill(pid, SIGKILL);
        int status = 0;
        ::waitpid(pid, &status, 0);
        if (!validFn()) {
            ++corrupted;
            break;
        }
    }
    const QString what =
        QStringLiteral("SIGKILL during %1::save() leaves parseable JSON").arg(QString::fromLatin1(name));
    check(corrupted == 0, what);
    return corrupted == 0;
#else
    Q_UNUSED(name);
    Q_UNUSED(saveFn);
    Q_UNUSED(validFn);
    return true;
#endif
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 2;
    const QString root = tmp.path();

    // CommandAllowList 的落盘位置来自 QStandardPaths::AppDataLocation：
    // 重定向到临时目录，避免探针污染用户真实的放行清单。
    qputenv("XDG_DATA_HOME", root.toUtf8());
    QCoreApplication::setOrganizationName(QStringLiteral("HandHammerProbe"));
    QCoreApplication::setApplicationName(QStringLiteral("nonatomic_writes_probe"));

    const QString sp = QDir(root).filePath(QStringLiteral("sessions/ai_sessions.json"));
    AiSessionStore store;
    store.setFilePath(sp);
    for (int i = 0; i < 40; ++i) {
        store.createSession();
        store.pushMessage(QStringLiteral("user"), QString(200, QChar(120)));
    }
    check(store.save(), QStringLiteral("AiSessionStore::save() ok"));
    check(validJsonAt(sp, "sessions", 40), QStringLiteral("sessions JSON complete (40)"));

    FileEditHistory hist;
    hist.setProjectRoot(root);
    for (int i = 0; i < 30; ++i)
        hist.add(QDir(root).filePath(QStringLiteral("f.cpp")), QStringLiteral("test"),
                 QStringLiteral("a"), QStringLiteral("b"), 1, 1);
    check(hist.save(), QStringLiteral("FileEditHistory::save() ok"));
    const QString ip = QDir(root).filePath(QStringLiteral(".handhammer/edit_history/index.json"));
    check(validJsonAt(ip, "records", 30), QStringLiteral("edit history JSON complete (30)"));

    CommandAllowList list;
    list.setProjectRoot(root);
    const int before = list.persistentCount();
    for (int i = 0; i < 25; ++i) {
        list.remember(QStringLiteral("tool%1").arg(i),
                      QStringList{QStringLiteral("run"), QString::number(i)}, root, root,
                      QStringLiteral("tool run"), CommandAllowScope::Persistent);
    }
    check(list.save(), QStringLiteral("CommandAllowList::save() ok"));
    CommandAllowList reloaded;
    reloaded.setProjectRoot(root);
    reloaded.load();
    check(reloaded.persistentCount() >= before + 25,
          QStringLiteral("allow list JSON complete (+25)"));

    // P0-2 真实故障场景：在写入窗口内强杀，验证目标文件不会变成半截
    crashTest("AiSessionStore", [&store]() { store.save(); },
              [&sp]() { return validJsonAt(sp, "sessions", 40); });
    crashTest("FileEditHistory", [&hist]() { hist.save(); },
              [&ip]() { return validJsonAt(ip, "records", 30); });
    const QString ap = CommandAllowList::storagePath();
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    crashTest("CommandAllowList", [&list]() { list.save(); },
              [&ap, &canonicalRoot]() { return validAllowListAt(ap, canonicalRoot, 25); });

    QTextStream out(stdout);
    out << (gFailures == 0 ? QStringLiteral("RESULT: PASS\n")
                           : QStringLiteral("RESULT: FAIL (%1)\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
