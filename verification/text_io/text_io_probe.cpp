// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
// P0-1: TextFileCodec round-trips (UTF-8/GB18030 + CRLF) and safeWriteFile
// crash atomicity / permission preservation.
#include "SafeFileWriter.h"
#include "TextFileCodec.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTextCodec>
#include <QTextStream>

#include <cstdio>

#if defined(Q_OS_UNIX)
#include <signal.h>
#include <sys/stat.h>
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

static QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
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

static void testCodecRoundTrip()
{
    // UTF-8 + LF：必须逐字节还原
    {
        const QByteArray raw = QStringLiteral("hello\nworld\n").toUtf8();
        const DecodedTextFile decoded = decodeTextFile(raw);
        check(decoded.encoding == TextFileEncoding::Utf8,
              QStringLiteral("UTF-8/LF detected as Utf8"));
        check(decoded.eol == TextFileEol::Lf, QStringLiteral("UTF-8/LF detected as Lf"));
        check(encodeTextFile(decoded.text, decoded) == raw,
              QStringLiteral("UTF-8/LF round-trip lossless"));
    }

    // UTF-8 BOM：BOM 必须保留
    {
        QByteArray raw("\xEF\xBB\xBF", 3);
        raw += QStringLiteral("中文\n").toUtf8();
        const DecodedTextFile decoded = decodeTextFile(raw);
        check(decoded.hasBom, QStringLiteral("UTF-8 BOM detected"));
        check(encodeTextFile(decoded.text, decoded) == raw,
              QStringLiteral("UTF-8 BOM round-trip lossless"));
    }

    QTextCodec *gbk = QTextCodec::codecForName("GB18030");
    check(gbk != nullptr, QStringLiteral("GB18030 codec available"));
    if (!gbk)
        return;

    // GB18030 + CRLF：编码与行尾都必须原样写回
    {
        const QString text = QStringLiteral("第一行\r\n第二行：中文测试\r\n");
        const QByteArray raw = gbk->fromUnicode(text);
        const DecodedTextFile decoded = decodeTextFile(raw);
        check(decoded.encoding == TextFileEncoding::Gb18030,
              QStringLiteral("GB18030 detected"));
        check(decoded.eol == TextFileEol::CrLf, QStringLiteral("CRLF detected"));
        check(decoded.text == QStringLiteral("第一行\n第二行：中文测试\n"),
              QStringLiteral("CRLF normalized to LF on decode"));
        check(encodeTextFile(decoded.text, decoded) == raw,
              QStringLiteral("GB18030+CRLF round-trip lossless"));
    }

    // 混合行尾：解码统一为 LF，写回不丢内容（当前实现按 CRLF 统一）
    {
        const QByteArray raw = QStringLiteral("a\nb\r\nc\n").toUtf8();
        const DecodedTextFile decoded = decodeTextFile(raw);
        check(decoded.eol == TextFileEol::Mixed, QStringLiteral("mixed EOL detected"));
        const QByteArray written = encodeTextFile(decoded.text, decoded);
        check(written.contains("a\r\n") && written.contains("b\r\n") && written.contains("c\r\n"),
              QStringLiteral("mixed EOL write-back keeps line breaks"));
    }
}

static void testPermissionPreservation(const QString &root)
{
#if defined(Q_OS_UNIX)
    const QString path = QDir(root).filePath(QStringLiteral("perm.sh"));
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return;
        file.write("#!/bin/sh\necho old\n");
    }
    ::chmod(QFile::encodeName(path).constData(), 0755);
    check(safeWriteFile(path, "#!/bin/sh\necho new\n"), QStringLiteral("rewrite 0755 file"));
    check(modeOf(path) == 0755, QStringLiteral("existing 0755 permission preserved"));

    ::chmod(QFile::encodeName(path).constData(), 0600);
    check(safeWriteFile(path, "#!/bin/sh\necho private\n"), QStringLiteral("rewrite 0600 file"));
    check(modeOf(path) == 0600, QStringLiteral("existing 0600 permission preserved"));

    const QString fresh = QDir(root).filePath(QStringLiteral("fresh-credential"));
    check(safeWriteFile(fresh, "secret", nullptr, 0600), QStringLiteral("create file with mode 0600"));
    check(modeOf(fresh) == 0600, QStringLiteral("new file uses fallbackMode 0600"));
#else
    Q_UNUSED(root);
#endif
}

static void testCrashAtomicity(const QString &root)
{
#if defined(Q_OS_UNIX)
    const QString path = QDir(root).filePath(QStringLiteral("atomic.txt"));
    QByteArray oldPayload;
    QByteArray newPayload;
    oldPayload.reserve(64 * 1024);
    newPayload.reserve(128 * 1024);
    oldPayload += "BEGIN_OLD\n";
    newPayload += "BEGIN_NEW\n";
    while (oldPayload.size() < 64 * 1024)
        oldPayload += "old-line-0123456789abcdef\n";
    while (newPayload.size() < 128 * 1024)
        newPayload += "new-line-fedcba9876543210\n";
    oldPayload += "END_OLD\n";
    newPayload += "END_NEW\n";

    check(safeWriteFile(path, oldPayload), QStringLiteral("initial atomic file written"));
    check(readAll(path) == oldPayload, QStringLiteral("initial atomic file complete"));

    int corrupted = 0;
    const int rounds = 24;
    for (int round = 0; round < rounds; ++round) {
        std::fflush(stdout);
        const pid_t pid = ::fork();
        if (pid == 0) {
            // 子进程持续原子写；父进程在任意时刻 SIGKILL，模拟断电/杀进程
            for (;;)
                safeWriteFile(path, newPayload);
        }
        if (pid < 0) {
            ++corrupted;
            break;
        }
        ::usleep(1000 + (round % 6) * 700);
        ::kill(pid, SIGKILL);
        int status = 0;
        ::waitpid(pid, &status, 0);

        const QByteArray data = readAll(path);
        if (data != oldPayload && data != newPayload) {
            ++corrupted;
            break;
        }
    }
    check(corrupted == 0,
          QStringLiteral("SIGKILL during write never leaves a partial target (%1 rounds)")
              .arg(rounds));
#else
    Q_UNUSED(root);
#endif
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 2;

    testCodecRoundTrip();
    testPermissionPreservation(tmp.path());
    testCrashAtomicity(tmp.path());

    QTextStream out(stdout);
    out << (gFailures == 0 ? QStringLiteral("RESULT: PASS\n")
                           : QStringLiteral("RESULT: FAIL (%1)\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
