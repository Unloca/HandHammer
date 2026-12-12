// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P1-5 专项探针：验证 SQLite FTS5（trigram）全文检索的正确性与性能。
// 覆盖字面量、大小写、整词、上下文、limit、暂存 overlay、磁盘更新、
// 短串/正则回退，以及 120 文件语料上的 p50/p95。

#include "IndexBuilder.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTextStream>

#include <algorithm>

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool ok, const QString &name, const QString &detail = QString())
{
    ++g_checks;
    if (ok) {
        QTextStream(stdout) << "PASS   " << name << '\n';
        return;
    }
    ++g_failures;
    QTextStream(stdout) << "FAIL   " << name;
    if (!detail.isEmpty())
        QTextStream(stdout) << "  [" << detail << ']';
    QTextStream(stdout) << '\n';
}

bool writeFile(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(text.toUtf8()) == text.toUtf8().size();
}

QString readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

QVector<SearchHit> search(const QString &root, const QStringList &files, const QString &text,
                          const SearchOptions &options = SearchOptions(),
                          const QHash<QString, QString> *overlay = nullptr)
{
    return IndexBuilder::searchText(root, files, text, options, nullptr, overlay);
}

bool hasHit(const QVector<SearchHit> &hits, const QString &file, int line)
{
    for (const SearchHit &hit : hits) {
        if (hit.file == file && hit.line == line)
            return true;
    }
    return false;
}

void testLiteralAndOrdering(const QString &root, const QStringList &files)
{
    SearchOptions options;
    options.limit = 100;
    const QVector<SearchHit> hits = search(root, files, "needleToken", options);
    check(!hits.isEmpty(), QStringLiteral("字面量命中非空"));
    check(hasHit(hits, QStringLiteral("src/a.cpp"), 3), QStringLiteral("命中 src/a.cpp:3"));
    check(hasHit(hits, QStringLiteral("src/b.cpp"), 3), QStringLiteral("命中 src/b.cpp:3"));
    check(hasHit(hits, QStringLiteral("src/c.cpp"), 4), QStringLiteral("命中 src/c.cpp:4"));

    bool ordered = true;
    for (int i = 1; i < hits.size(); ++i) {
        const SearchHit &prev = hits.at(i - 1);
        const SearchHit &cur = hits.at(i);
        const int prevRank = files.indexOf(prev.file);
        const int curRank = files.indexOf(cur.file);
        if (prevRank > curRank || (prevRank == curRank && prev.line > cur.line))
            ordered = false;
    }
    check(ordered, QStringLiteral("命中按文件顺序/行号排序"));

    check(QFileInfo(QDir(root).filePath(QStringLiteral("handhammer.fts.db"))).exists(),
          QStringLiteral("搜索后落盘 FTS 索引"));
}

void testCaseAndWholeWord(const QString &root, const QStringList &files)
{
    SearchOptions options;
    options.limit = 100;

    const QVector<SearchHit> insensitive = search(root, files, "NEEDLETOKEN", options);
    check(!insensitive.isEmpty(), QStringLiteral("默认大小写不敏感"));

    SearchOptions sensitive = options;
    sensitive.caseSensitive = true;
    const QVector<SearchHit> exact = search(root, files, "needleToken", sensitive);
    check(!exact.isEmpty(), QStringLiteral("大小写敏感能命中精确写法"));
    const QVector<SearchHit> wrongCase = search(root, files, "NEEDLETOKEN", sensitive);
    check(wrongCase.isEmpty(), QStringLiteral("大小写敏感不命中异写"));

    SearchOptions whole = options;
    whole.wholeWord = true;
    const QVector<SearchHit> wordHits = search(root, files, "needle", whole);
    bool noSuffix = true;
    for (const SearchHit &hit : wordHits) {
        if (hit.text.contains(QStringLiteral("needlefish")))
            noSuffix = false;
    }
    check(!wordHits.isEmpty() && noSuffix, QStringLiteral("整词匹配排除 needlefish"));
}

void testContextAndLimit(const QString &root, const QStringList &files)
{
    SearchOptions options;
    options.limit = 100;
    options.contextLines = 2;
    const QVector<SearchHit> hits = search(root, files, "needleToken", options);
    check(!hits.isEmpty(), QStringLiteral("上下文搜索有命中"));
    if (!hits.isEmpty()) {
        const SearchHit &hit = hits.first();
        check(hit.before.size() == qMin(2, hit.line - 1),
              QStringLiteral("命中行前上下文数量正确"));
        check(!hit.after.isEmpty(), QStringLiteral("命中行后上下文非空"));
    }

    SearchOptions limited;
    limited.limit = 2;
    const QVector<SearchHit> limitedHits = search(root, files, "needleToken", limited);
    check(limitedHits.size() == 2, QStringLiteral("limit 截断生效"),
          QStringLiteral("got %1").arg(limitedHits.size()));
}

void testOverlay(const QString &root, const QStringList &files)
{
    QHash<QString, QString> overlay;
    overlay.insert(QStringLiteral("src/a.cpp"),
                   readAll(QDir(root).filePath(QStringLiteral("src/a.cpp")))
                       .replace(QStringLiteral("needleToken"), QStringLiteral("stagedToken")));

    SearchOptions options;
    options.limit = 100;
    const QVector<SearchHit> staged = search(root, files, "stagedToken", options, &overlay);
    check(hasHit(staged, QStringLiteral("src/a.cpp"), 3),
          QStringLiteral("暂存内容可被搜索到"));

    const QVector<SearchHit> stale = search(root, files, "needleToken", options, &overlay);
    check(!hasHit(stale, QStringLiteral("src/a.cpp"), 3),
          QStringLiteral("暂存后不再返回该文件磁盘旧内容"));
    check(hasHit(stale, QStringLiteral("src/b.cpp"), 3),
          QStringLiteral("暂存不影响其他文件命中"));
}

void testDiskRefresh(const QString &root, const QStringList &files)
{
    const QString path = QDir(root).filePath(QStringLiteral("src/d.cpp"));
    writeFile(path, QStringLiteral("line1\nline2\nfreshDiskToken\n"));

    SearchOptions options;
    options.limit = 100;
    const QVector<SearchHit> hits = search(root, files, "freshDiskToken", options);
    check(hasHit(hits, QStringLiteral("src/d.cpp"), 3),
          QStringLiteral("磁盘修改后立即可搜到"));

    const QVector<SearchHit> gone = search(root, files, "needleToken", options);
    check(!hasHit(gone, QStringLiteral("src/d.cpp"), 4),
          QStringLiteral("磁盘修改后旧内容不再命中"));
}

void testFallbacks(const QString &root, const QStringList &files)
{
    SearchOptions options;
    options.limit = 100;

    // 少于 3 个字符时 trigram 无法建索引，应回退扫描且结果仍正确
    check(hasHit(search(root, files, "ab", options), QStringLiteral("src/e.cpp"), 2),
          QStringLiteral("短串回退扫描仍命中"));

    options.regex = true;
    const QVector<SearchHit> regexHits = search(root, files, QStringLiteral("needle\\w+"), options);
    check(hasHit(regexHits, QStringLiteral("src/a.cpp"), 3),
          QStringLiteral("正则模式回退扫描仍命中"));
}

void testPerformance(const QString &root, const QStringList &files)
{
    SearchOptions options;
    options.limit = 100;

    for (int i = 0; i < 3; ++i)
        search(root, files, QStringLiteral("needleToken"), options);

    QVector<qint64> samples;
    samples.reserve(40);
    for (int i = 0; i < 40; ++i) {
        const QString needle = QStringLiteral("value_%1_").arg((i * 7) % 120, 3, 10, QChar('0'));
        QElapsedTimer timer;
        timer.start();
        search(root, files, needle, options);
        samples.append(timer.elapsed());
    }
    std::sort(samples.begin(), samples.end());
    const qint64 p50 = samples.at(samples.size() / 2);
    const qint64 p95 = samples.at(qMin(samples.size() - 1, samples.size() * 95 / 100));

    QTextStream(stdout) << "INFO   search p50=" << p50 << "ms p95=" << p95
                        << "ms files=" << files.size() << '\n';
    check(p95 < 150, QStringLiteral("120 文件语料 p95 < 150 ms"),
          QStringLiteral("p95=%1ms").arg(p95));
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    if (!temp.isValid()) {
        QTextStream(stderr) << "cannot create temp dir\n";
        return 2;
    }
    const QString root = temp.path();

    QStringList files;
    for (int f = 0; f < 120; ++f) {
        const QString relative = QStringLiteral("src/f%1.cpp").arg(f, 3, 10, QChar('0'));
        QStringList lines;
        for (int line = 1; line <= 20; ++line)
            lines << QStringLiteral("int value_%1_%2 = %2;").arg(f, 3, 10, QChar('0')).arg(line);
        files << relative;
        writeFile(QDir(root).filePath(relative), lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
    }

    // 命中用的三个文件覆盖“同文件名不同行号”的排序场景
    writeFile(QDir(root).filePath(QStringLiteral("src/a.cpp")),
              QStringLiteral("int a1;\n// filler\nneedleToken\nint a4;\n"));
    writeFile(QDir(root).filePath(QStringLiteral("src/b.cpp")),
              QStringLiteral("int b1;\n// filler\nneedleToken\nint b4;\n"));
    writeFile(QDir(root).filePath(QStringLiteral("src/c.cpp")),
              QStringLiteral("int c1;\n// filler\n// filler\nneedleToken\n"));
    writeFile(QDir(root).filePath(QStringLiteral("src/d.cpp")),
              QStringLiteral("int d1;\n// filler\n// filler\nneedleToken\n"));
    writeFile(QDir(root).filePath(QStringLiteral("src/e.cpp")),
              QStringLiteral("ab\nab\n"));
    writeFile(QDir(root).filePath(QStringLiteral("src/word.cpp")),
              QStringLiteral("needle\nneedlefish\n"));
    files << QStringLiteral("src/a.cpp") << QStringLiteral("src/b.cpp")
          << QStringLiteral("src/c.cpp") << QStringLiteral("src/d.cpp")
          << QStringLiteral("src/e.cpp") << QStringLiteral("src/word.cpp");
    files.sort();

    testLiteralAndOrdering(root, files);
    testCaseAndWholeWord(root, files);
    testContextAndLimit(root, files);
    testOverlay(root, files);
    testDiskRefresh(root, files);
    testFallbacks(root, files);
    testPerformance(root, files);

    QTextStream(stdout) << "\n结果：" << g_checks << " 项检查，" << g_failures << " 项失败\n";
    return g_failures == 0 ? 0 : 1;
}
