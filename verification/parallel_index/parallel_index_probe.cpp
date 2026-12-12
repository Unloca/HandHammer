// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// P1-6：并行索引专项探针。
// 用同一份合成 C++ 工程分别跑「单实例串行」与「多线程并行」，校验：
//   1. 两种模式的符号记录完全一致（并行不能改变索引内容）；
//   2. 多核机器上并行确实更快；
//   3. 环境变量 HANDHAMMER_INDEX_THREADS=1 能回到单实例串行回退。
//
// 用法：HANDHAMMER_INDEX_THREADS=1 ./parallel_index_probe

#include "IndexBuilder.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QThread>
#include <QTemporaryDir>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

static void writeProjectFile(const QString &root, int index)
{
    const QString relative = QStringLiteral("src/module_%1.cpp").arg(index);
    QString text;
    text += QStringLiteral("namespace fixture_%1 {\n\n").arg(index % 7);
    text += QStringLiteral("struct Record_%1 {\n    int id;\n    int value;\n};\n\n").arg(index);
    for (int fn = 0; fn < 12; ++fn) {
        text += QStringLiteral("int compute_%1_%2(int x, int y)\n{\n"
                               "    int sum = x + y + %2;\n"
                               "    if (sum > %2)\n"
                               "        sum -= %2;\n"
                               "    return sum;\n"
                               "}\n\n")
                    .arg(index)
                    .arg(fn);
    }
    text += QStringLiteral("} // namespace fixture_%1\n").arg(index % 7);

    QFile file(QDir(root).filePath(relative));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(text.toUtf8());
}

static bool sameRecords(const QVector<KeywordRecord> &a, const QVector<KeywordRecord> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        if (a.at(i).name != b.at(i).name || a.at(i).kind != b.at(i).kind
            || a.at(i).file != b.at(i).file || a.at(i).line != b.at(i).line
            || a.at(i).endLine != b.at(i).endLine || a.at(i).container != b.at(i).container
            || a.at(i).qualifier != b.at(i).qualifier
            || a.at(i).signature != b.at(i).signature)
            return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid()) {
        out << QStringLiteral("无法创建临时目录\n");
        return 2;
    }
    const QString root = tempRoot.path();
    QDir().mkpath(QDir(root).filePath(QStringLiteral("src")));

    const int fileCount = 240;
    for (int i = 0; i < fileCount; ++i)
        writeProjectFile(root, i);

    // 预热文件缓存与 libclang，避免串行/并行的先后顺序影响计时
    qputenv("HANDHAMMER_INDEX_THREADS", "4");
    IndexBuilder::build(root);

    qputenv("HANDHAMMER_INDEX_THREADS", "1");
    check(IndexBuilder::indexThreadCount() == 1, QStringLiteral("环境变量=1 时回到单实例串行"));

    QElapsedTimer timer;
    timer.start();
    const DirectoryIndexResult serial = IndexBuilder::build(root);
    const qint64 serialMs = timer.elapsed();

    qputenv("HANDHAMMER_INDEX_THREADS", "4");
    check(IndexBuilder::indexThreadCount() == 4, QStringLiteral("环境变量=4 时使用 4 个工作线程"));

    timer.restart();
    const DirectoryIndexResult parallel = IndexBuilder::build(root);
    const qint64 parallelMs = timer.elapsed();

    check(serial.error.isEmpty(), QStringLiteral("串行索引无错误"));
    check(parallel.error.isEmpty(), QStringLiteral("并行索引无错误"));
    check(!serial.canceled && !parallel.canceled, QStringLiteral("两次索引均完整跑完"));
    check(serial.symbolCount > 0, QStringLiteral("串行索引产出符号"));
    check(serial.symbolCount == parallel.symbolCount,
          QStringLiteral("并行与串行符号数一致（%1）").arg(serial.symbolCount));
    check(sameRecords(serial.records, parallel.records),
          QStringLiteral("并行与串行符号记录逐条一致"));
    check(serial.files == parallel.files, QStringLiteral("并行与串行文件清单一致"));

    const double speedup = parallelMs > 0 ? double(serialMs) / double(parallelMs) : 0.0;
    out << QStringLiteral("  INFO 串行 %1 ms，并行 %2 ms，加速比 %3x\n")
               .arg(serialMs)
               .arg(parallelMs)
               .arg(speedup, 0, 'f', 2);
    out.flush();

    // 计时在共享构建机上会有抖动：只在核数足够时要求至少 10% 的提速
    if (QThread::idealThreadCount() >= 4) {
        check(parallelMs < serialMs * 0.9,
              QStringLiteral("多核机器上并行索引更快（要求 < 串行的 90%）"));
    } else {
        out << QStringLiteral("  SKIP 核数不足 4，跳过加速比断言\n");
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
