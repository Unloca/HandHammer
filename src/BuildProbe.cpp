// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "BuildProbe.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

// Only the first lines of CMakeCache.txt are read per candidate: generator info sits near the top
QString generatorOf(const QString &cachePath)
{
    QFile file(cachePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    for (int i = 0; i < 200; ++i) {
        const QByteArray line = file.readLine();
        if (line.isEmpty())
            break;
        if (!line.startsWith("CMAKE_GENERATOR:"))
            continue;
        const int equal = line.indexOf('=');
        if (equal < 0)
            continue;
        return QString::fromUtf8(line.mid(equal + 1)).trimmed();
    }
    return QString();
}

void considerCandidate(const QString &dir, BuildProbeResult *best, QFileInfo *bestCache)
{
    const QFileInfo cacheInfo(QDir(dir).absoluteFilePath(QStringLiteral("CMakeCache.txt")));
    if (!cacheInfo.isFile())
        return;
    if (bestCache->exists() && cacheInfo.lastModified() <= bestCache->lastModified())
        return;

    best->buildDir = QDir::cleanPath(dir);
    best->cmakeCache = cacheInfo.absoluteFilePath();
    *bestCache = cacheInfo;

    const QFileInfo compileCommands(
        QDir(dir).absoluteFilePath(QStringLiteral("compile_commands.json")));
    best->compileCommands =
        compileCommands.isFile() ? compileCommands.absoluteFilePath() : QString();
    best->generator = generatorOf(best->cmakeCache);
}

// Only look one level below the project root: deeper may hit dependencies or third-party trees
QStringList candidateDirectories(const QString &root)
{
    QStringList candidates;
    const QDir rootDir(root);
    const QStringList preferred = {
        QStringLiteral("build"), QStringLiteral("out"), QStringLiteral("cmake-build-debug"),
        QStringLiteral("cmake-build-release"), QStringLiteral(".build"),
    };
    for (const QString &name : preferred)
        candidates.append(rootDir.absoluteFilePath(name));
    candidates.append(root); // In-source build: CMakeCache.txt sits directly in the project root

    static const QStringList skipNames = {
        QStringLiteral(".git"),   QStringLiteral(".svn"),   QStringLiteral("node_modules"),
        QStringLiteral(".cache"), QStringLiteral("third_party"), QStringLiteral("vendor"),
    };
    const QFileInfoList entries =
        rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &entry : entries) {
        const QString name = entry.fileName();
        if (skipNames.contains(name) || name.startsWith(QLatin1Char('.')))
            continue;
        // Only accept directories whose name contains build, so source trees are not mistaken for builds
        if (!name.contains(QLatin1String("build"), Qt::CaseInsensitive))
            continue;
        candidates.append(entry.absoluteFilePath());
    }
    return candidates;
}

} // namespace

BuildProbeResult probeBuildDirectory(const QString &projectRoot)
{
    BuildProbeResult result;
    if (projectRoot.isEmpty())
        return result;

    const QFileInfo rootInfo(projectRoot);
    if (!rootInfo.isDir())
        return result;
    const QString root = rootInfo.canonicalFilePath().isEmpty()
        ? rootInfo.absoluteFilePath()
        : rootInfo.canonicalFilePath();
    result.hasCMakeLists =
        QFileInfo(QDir(root).absoluteFilePath(QStringLiteral("CMakeLists.txt"))).isFile();

    QFileInfo bestCache;
    for (const QString &candidate : candidateDirectories(root))
        considerCandidate(candidate, &result, &bestCache);

    // When the build directory lives outside the root, compile_commands.json may still land in the root
    if (result.compileCommands.isEmpty()) {
        const QFileInfo inRoot(QDir(root).absoluteFilePath(QStringLiteral("compile_commands.json")));
        if (inRoot.isFile())
            result.compileCommands = inRoot.absoluteFilePath();
    }
    return result;
}

QStringList buildArguments(const BuildProbeResult &probe, const QString &target)
{
    QStringList arguments{QStringLiteral("cmake"), QStringLiteral("--build"), probe.buildDir};
    const QString name = target.trimmed();
    // A target name must not start with -, or cmake would treat it as an option
    if (!name.isEmpty() && !name.startsWith(QLatin1Char('-')))
        arguments << QStringLiteral("--target") << name;
    return arguments;
}

QStringList testArguments(const QString &regex)
{
    QStringList arguments{QStringLiteral("ctest"), QStringLiteral("--output-on-failure")};
    const QString pattern = regex.trimmed();
    if (!pattern.isEmpty() && !pattern.startsWith(QLatin1Char('-')))
        arguments << QStringLiteral("-R") << pattern;
    return arguments;
}

QString joinCommandLine(const QStringList &arguments)
{
    // The joined command line is split back by splitCommandLine and checked by
    // firstUnquotedShellOperator for shell syntax: arguments containing whitespace, quotes,
    // backslashes or shell operators must be double-quoted and escaped, otherwise the `|` in
    // `ctest -R "a|b"` is misread as a pipe and backslashes are swallowed when splitting args.
    const auto quoteArgument = [](const QString &argument) {
        static const QString kSpecial = QStringLiteral(" \t\n\r|&;<>()$`\"'\\");
        bool needsQuote = argument.isEmpty();
        for (const QChar ch : argument) {
            if (kSpecial.contains(ch) || ch.isSpace()) {
                needsQuote = true;
                break;
            }
        }
        if (!needsQuote)
            return argument;
        QString quoted;
        quoted.reserve(argument.size() + 2);
        quoted += QLatin1Char('"');
        for (const QChar ch : argument) {
            if (ch == QLatin1Char('\\') || ch == QLatin1Char('"'))
                quoted += QLatin1Char('\\');
            quoted += ch;
        }
        quoted += QLatin1Char('"');
        return quoted;
    };

    QStringList parts;
    parts.reserve(arguments.size());
    for (const QString &argument : arguments)
        parts.append(quoteArgument(argument));
    return parts.join(QLatin1Char(' '));
}
