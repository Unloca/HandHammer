// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
// P0-4: indexFilesToPending keeps truncated streaming writes and resumes from validBytes.
#include "IndexBuilder.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSet>
#include <QTextStream>
#include <QTemporaryDir>
static int gFailures = 0;
static void check(bool ok, const QString &what) {
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok) ++gFailures;
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 2;
    const QString root = tmp.path();
    QDir(root).mkpath(QStringLiteral("src"));
    QStringList files;
    for (int i = 0; i < 24; ++i) {
        const QString name = QStringLiteral("src/f%1.cpp").arg(i);
        QFile f(QDir(root).filePath(name));
        f.open(QIODevice::WriteOnly);
        f.write(QStringLiteral("int func_%1(int x){return x+%1;}\n").arg(i).toUtf8());
        files << name;
    }
    const QString pending = IndexBuilder::pendingIndexPathFor(root);
    IndexBuilder::CancelFlag cancel;
    int seenDone = 0;
    DirectoryIndexResult first = IndexBuilder::indexFilesToPending(
        root, files, QStringList(), QStringList{QStringLiteral("src")},
        [&](int done, int) { seenDone = done; if (done >= 6) cancel.cancel(); },
        &cancel, false);
    check(first.canceled, QStringLiteral("first run canceled mid-way"));
    check(seenDone >= 6 && seenDone < files.size(), QStringLiteral("stopped mid-way"));
    PendingIndex mid = IndexBuilder::readPendingIndex(root);
    check(mid.exists && !mid.complete, QStringLiteral("pending file incomplete"));
    check(mid.validBytes > 0, QStringLiteral("validBytes > 0 after interruption"));
    const qint64 midValid = mid.validBytes;
    { QFile f(pending); f.open(QIODevice::WriteOnly | QIODevice::Append);
      f.write("R\tpartial\tline\n"); f.close(); }
    DirectoryIndexResult second = IndexBuilder::indexFilesToPending(
        root, files, QStringList(), QStringList{QStringLiteral("src")},
        IndexBuilder::ProgressFn(), nullptr, true);
    check(second.error.isEmpty(), QStringLiteral("resume no error"));
    check(!second.canceled, QStringLiteral("resume ran to completion"));
    PendingIndex after = IndexBuilder::readPendingIndex(root);
    check(after.exists && after.complete, QStringLiteral("resumed file complete"));
    check(after.validBytes >= midValid, QStringLiteral("validBytes not reset backwards"));
    QSet<QString> covered;
    for (const KeywordRecord &r : second.records) covered.insert(r.file);
    check(covered.size() == files.size(), QStringLiteral("all files indexed after resume"));
    { QFile f(pending); f.open(QIODevice::ReadOnly);
      check(f.read(64).startsWith("# handhammer pending v1"),
            QStringLiteral("streaming header preserved (no QSaveFile)")); }
    QTextStream(stdout) << (gFailures == 0 ? QStringLiteral("RESULT: PASS\n") : QStringLiteral("RESULT: FAIL\n"));
    return gFailures == 0 ? 0 : 1;
}
