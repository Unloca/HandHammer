// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
// M0 baseline probe (P0-8). Generates 1k/10k/60k synthetic projects, emits JSON.
#include "IndexBuilder.h"
#include "TextSearchIndex.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <vector>
namespace {
struct SizeStats { int files = 0; qint64 bytes = 0; };
SizeStats generateProject(const QString &root, int count) {
    QDir().mkpath(root);
    SizeStats stats;
    for (int i = 0; i < count; ++i) {
        const QString dir = root + "/src/pkg" + QString::number(i % 100);
        QDir().mkpath(dir);
        const QString name = dir + "/file_" + QString::number(i);
        QString path, content;
        switch (i % 5) {
        case 0:
            path = name + ".cpp";
            content = QString("// baseline file %1\nint baselineFunction_%2(int v) { return v + %3; }\n").arg(i).arg(i).arg(i % 97);
            break;
        case 1:
            path = name + ".h";
            content = QString("#pragma once\nstruct BaselineStruct_%1 { int field; };\n").arg(i);
            break;
        case 2:
            path = name + ".py";
            content = QString("def baseline_function_%1(v):\n    return v + %2\n").arg(i).arg(i % 97);
            break;
        case 3:
            path = name + ".js";
            content = QString("function baselineFunction_%1(v) { return v + %2; }\n").arg(i).arg(i % 97);
            break;
        default:
            path = name + ".java";
            content = QString("class BaselineClass_%1 {\n  int baselineMethod(int x) { return x + %2; }\n}\n").arg(i).arg(i % 97);
            break;
        }
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) qFatal("cannot write %s", qPrintable(path));
        const QByteArray bytes = content.toUtf8();
        out.write(bytes);
        out.close();
        ++stats.files;
        stats.bytes += bytes.size();
    }
    return stats;
}
double percentile(std::vector<qint64> values, double fraction) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const double pos = fraction * static_cast<double>(values.size() - 1);
    const int lo = static_cast<int>(std::floor(pos));
    const int hi = static_cast<int>(std::ceil(pos));
    if (lo == hi) return static_cast<double>(values[lo]);
    const double w = pos - lo;
    return static_cast<double>(values[lo]) * (1.0 - w) + static_cast<double>(values[hi]) * w;
}
QJsonObject measure(const QString &root, const SizeStats &generated, int rounds) {
    QJsonObject row;
    row.insert("requestedFiles", generated.files);
    row.insert("totalBytes", generated.bytes);
    row.insert("avgBytes", generated.files > 0 ? static_cast<double>(generated.bytes) / generated.files : 0.0);
    const QStorageInfo storage(root);
    row.insert("filesystem", QString::fromLocal8Bit(storage.fileSystemType()));
    row.insert("storageDevice", QString::fromLocal8Bit(storage.device()));
    QElapsedTimer timer;
    timer.start();
    const DirectoryIndexResult built = IndexBuilder::build(root);
    row.insert("buildMs", timer.elapsed());
    row.insert("indexedFiles", built.fileCount);
    row.insert("symbolCount", built.symbolCount);
    row.insert("buildError", built.error);
    timer.restart();
    const ProjectIndex loaded = IndexBuilder::readProjectIndex(root);
    if (loaded.files.isEmpty()) { row.insert("startupToSearchMs", -1); return row; }
    SearchOptions options;
    options.limit = 200;
    const QVector<SearchHit> first = IndexBuilder::searchText(root, loaded.files, QStringLiteral("baselineFunction"), options);
    row.insert("startupToSearchMs", timer.elapsed());
    row.insert("firstSearchHits", first.size());

    // 冷搜索已建过一次 FTS 库；删库重建以单独测量建库耗时，避免混入查询时间。
    const QString dbPath = QDir(root).filePath(QStringLiteral("handhammer.fts.db"));
    QFile::remove(dbPath);
    QFile::remove(dbPath + QStringLiteral("-wal"));
    QFile::remove(dbPath + QStringLiteral("-shm"));
    QVector<SearchHit> ftsHits;
    timer.restart();
    const bool ftsOk = TextSearchIndex::search(root, loaded.files,
                                               QStringLiteral("baselineFunction"), options,
                                               nullptr, nullptr, &ftsHits);
    row.insert("ftsBuildMs", timer.elapsed());
    row.insert("ftsBuildOk", ftsOk);
    row.insert("ftsBuildHits", ftsHits.size());

    std::vector<qint64> samples;
    for (int i = 0; i < rounds; ++i) {
        timer.restart();
        IndexBuilder::searchText(root, loaded.files, QStringLiteral("baselineMethod"), options);
        samples.push_back(timer.elapsed());
    }
    row.insert("searchSamples", static_cast<int>(samples.size()));
    row.insert("searchP50Ms", percentile(samples, 0.50));
    row.insert("searchP95Ms", percentile(samples, 0.95));
    row.insert("searchMaxMs", samples.empty() ? 0 : samples.back());
    return row;
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const int counts[] = {1000, 10000, 60000};
    const int rounds = 30;
    QJsonArray rows;
    for (int count : counts) {
        QTemporaryDir temp;
        if (!temp.isValid()) qFatal("cannot create temp dir");
        temp.setAutoRemove(false);
        const QString root = temp.path() + "/project";
        const SizeStats generated = generateProject(root, count);
        rows.append(measure(root, generated, rounds));
        QDir(temp.path()).removeRecursively();
    }
    QJsonObject report;
    report.insert("schema", 1);
    report.insert("searchRounds", rounds);
    report.insert("projects", rows);
    QTextStream out(stdout);
    out << QJsonDocument(report).toJson(QJsonDocument::Indented);
    return 0;
}
