// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// Part D 大目录性能：目录树懒加载 + 打开目录单遍扫描专项探针（方案 §6）
//   场景 1：打开只建根的一层，顶层子项数等于根的直接子项数，不随总文件数增长
//   场景 2：展开一个目录后才创建其直接子项，未展开目录没有孙节点
//   场景 3：内容未变化的 refreshTreeDir 不重建子项（节点指针身份不变），
//           磁盘新增/删除只增删对应节点
//   场景 4：打开后的进程 RSS 增量受控（阈值 200 MB，仅 Linux 测量）
//   场景 5：后台扫描只遍历一遍（每个目录恰好访问一次），且打开目录不读文件内容
//
// 用法：QT_QPA_PLATFORM=offscreen ./tree_lazy_probe

#include "IndexBuilder.h"
#include "MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#if defined(Q_OS_LINUX)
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

// 空转事件循环：让打开目录、后台扫描、目录树刷新等任务跑完
static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(1);
}

// 左侧工程目录树：单列且隐藏表头（其余 QTreeWidget 是符号面板/搜索结果）
static QTreeWidget *projectTree(MainWindow *window)
{
    const QList<QTreeWidget *> trees = window->findChildren<QTreeWidget *>();
    for (QTreeWidget *tree : trees) {
        if (tree->columnCount() == 1 && tree->isHeaderHidden())
            return tree;
    }
    return nullptr;
}

static QTreeWidgetItem *findItemByPath(QTreeWidgetItem *item, const QString &absPath)
{
    if (!item)
        return nullptr;
    if (QDir(item->data(0, Qt::UserRole).toString()).absolutePath() == absPath)
        return item;
    for (int i = 0; i < item->childCount(); ++i) {
        if (QTreeWidgetItem *hit = findItemByPath(item->child(i), absPath))
            return hit;
    }
    return nullptr;
}

// 整棵树（含根）的节点数：懒加载下它应该只等于「1 + 根的直接子项数」
static int countNodes(QTreeWidgetItem *item)
{
    if (!item)
        return 0;
    int total = 1;
    for (int i = 0; i < item->childCount(); ++i)
        total += countNodes(item->child(i));
    return total;
}

// 按路径触发一次「与磁盘对一次」的刷新，走真实入口但不依赖 inotify 时序
static bool refreshDir(MainWindow *window, const QString &dirPath)
{
    return QMetaObject::invokeMethod(window, "refreshTreeDir", Q_ARG(QString, dirPath));
}

static void writeFile(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(text.toUtf8());
}

// 进程常驻内存（RSS）：/proc/self/statm 第二个字段 × 页大小
static qint64 currentRssBytes()
{
#if defined(Q_OS_LINUX)
    QFile file(QStringLiteral("/proc/self/statm"));
    if (!file.open(QIODevice::ReadOnly))
        return -1;
    const QList<QByteArray> fields = file.readAll().simplified().split(' ');
    if (fields.size() < 2)
        return -1;
    return fields.at(1).toLongLong() * static_cast<qint64>(::sysconf(_SC_PAGESIZE));
#else
    return -1;
#endif
}

struct Corpus
{
    QString root;
    int topLevel = 0; // 根的直接子项数（3 个目录 + 2 个文件）
    int dirs = 0;     // 目录总数（含根）
    int files = 0;    // 文件总数
};

// 根的形状固定（alpha/beta/vendor 三个目录 + main.cpp/util.cpp 两个文件），
// 规模只体现在 vendor 下的嵌套目录与文件数上：
// 这样「顶层子项数」在大小两份语料里完全一致，可以直接断言它与总文件数无关。
static Corpus makeCorpus(const QString &path, int deepDirs, int filesPerDeepDir)
{
    Corpus corpus;
    corpus.root = path;
    QDir().mkpath(path);
    writeFile(QDir(path).filePath(QStringLiteral("main.cpp")),
              QStringLiteral("int main() { return 0; }\n"));
    writeFile(QDir(path).filePath(QStringLiteral("util.cpp")),
              QStringLiteral("int util() { return 1; }\n"));

    for (const char *dir : {"alpha", "beta", "vendor"})
        QDir().mkpath(QDir(path).filePath(QString::fromLatin1(dir)));

    for (int i = 0; i < 5; ++i) {
        writeFile(QDir(path).filePath(QStringLiteral("alpha/a%1.cpp").arg(i)),
                  QStringLiteral("int alpha%1() { return %1; }\n").arg(i));
    }
    for (int i = 0; i < 3; ++i) {
        writeFile(QDir(path).filePath(QStringLiteral("beta/b%1.cpp").arg(i)),
                  QStringLiteral("int beta%1() { return %1; }\n").arg(i));
    }
    for (int d = 0; d < deepDirs; ++d) {
        const QString sub = QDir(path).filePath(
            QStringLiteral("vendor/deep_%1").arg(d, 3, 10, QLatin1Char('0')));
        QDir().mkpath(sub);
        for (int f = 0; f < filesPerDeepDir; ++f) {
            writeFile(QDir(sub).filePath(QStringLiteral("f%1.cpp").arg(f)),
                      QStringLiteral("int v%1_%2() { return 0; }\n").arg(d).arg(f));
        }
    }

    corpus.topLevel = 5;
    corpus.dirs = 1 + 3 + deepDirs;
    corpus.files = 2 + 5 + 3 + deepDirs * filesPerDeepDir;
    return corpus;
}

// 等后台扫描跑完：以两个原子计数稳定下来为准（不依赖界面文案）
static IndexBuilder::ScanStats waitForScan(int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    IndexBuilder::ScanStats last = IndexBuilder::scanStats();
    QElapsedTimer stable;
    stable.start();
    while (timer.elapsed() < timeoutMs) {
        pump(20);
        const IndexBuilder::ScanStats now = IndexBuilder::scanStats();
        if (now.dirsVisited != last.dirsVisited || now.filesMatched != last.filesMatched) {
            last = now;
            stable.restart();
        } else if (stable.elapsed() > 300 && last.filesMatched > 0) {
            break;
        }
    }
    pump(150); // 让 finished 回调（填充文件清单等）跑完
    return IndexBuilder::scanStats();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTextStream out(stdout);

    // 独立配置命名空间：不读写用户真实 QSettings，也不会自动打开用户上次的目录
    QApplication::setOrganizationName(QStringLiteral("HandHammerProbe"));
    QApplication::setApplicationName(QStringLiteral("HandHammerProbe"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QTemporaryDir settingsDir;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid()) {
        out << QStringLiteral("无法创建临时目录\n");
        return 1;
    }

    const Corpus small = makeCorpus(QDir(tempRoot.path()).filePath(QStringLiteral("small")), 2, 5);
    const Corpus big = makeCorpus(QDir(tempRoot.path()).filePath(QStringLiteral("big")), 200, 50);
    out << QStringLiteral("合成语料：small %1 文件 / %2 目录；big %3 文件 / %4 目录\n")
               .arg(small.files)
               .arg(small.dirs)
               .arg(big.files)
               .arg(big.dirs);
    out.flush();

    const qint64 rssBefore = currentRssBytes();

    MainWindow window;
    window.show();
    pump(100);

    QTreeWidget *tree = projectTree(&window);
    check(tree != nullptr, QStringLiteral("找到左侧工程目录树"));
    if (!tree)
        return 1;

    // ---- 场景 1：打开只建根的一层 ----
    out << QStringLiteral("\n场景 1：打开只建根的一层\n");
    IndexBuilder::resetScanStats();
    QElapsedTimer openTimer;
    openTimer.start();
    window.openProjectDirectory(small.root);
    pump(50);
    const qint64 smallOpenMs = openTimer.elapsed();

    check(tree->topLevelItemCount() == 1, QStringLiteral("目录树只有一个根节点"));
    QTreeWidgetItem *rootItem = tree->topLevelItem(0);
    check(rootItem != nullptr, QStringLiteral("取到根节点"));
    check(rootItem && rootItem->childCount() == small.topLevel,
          QStringLiteral("根的直接子项数 = %1（实际 %2）")
              .arg(small.topLevel)
              .arg(rootItem ? rootItem->childCount() : -1));
    check(rootItem && countNodes(rootItem) == small.topLevel + 1,
          QStringLiteral("整棵树只有 1 + %1 个节点（实际 %2）")
              .arg(small.topLevel)
              .arg(countNodes(rootItem)));

    // ---- 场景 2：展开才建一层，未展开目录没有孙节点 ----
    out << QStringLiteral("\n场景 2：展开目录后才创建直接子项\n");
    const QString vendorPath = QDir(small.root).filePath(QStringLiteral("vendor"));
    QTreeWidgetItem *vendorItem = findItemByPath(rootItem, vendorPath);
    check(vendorItem != nullptr, QStringLiteral("找到 vendor 节点"));
    check(vendorItem && vendorItem->childCount() == 0,
          QStringLiteral("未展开的目录没有子项"));
    if (vendorItem) {
        vendorItem->setExpanded(true);
        pump(80);
        check(vendorItem->childCount() == 2,
              QStringLiteral("展开后创建 2 个直接子目录（实际 %1）").arg(vendorItem->childCount()));
        check(rootItem && countNodes(rootItem) == small.topLevel + 1 + 2,
              QStringLiteral("展开只增加一层节点（实际 %1）")
                  .arg(rootItem ? countNodes(rootItem) : -1));
        bool noGrandChildren = true;
        for (int i = 0; i < vendorItem->childCount(); ++i) {
            if (vendorItem->child(i)->childCount() != 0) {
                noGrandChildren = false;
                break;
            }
        }
        check(noGrandChildren, QStringLiteral("展开的目录的孙节点尚未创建"));
    }

    // ---- 场景 3：内容未变不重建，磁盘增删只增删差异节点 ----
    out << QStringLiteral("\n场景 3：内容未变不重建子项\n");
    QTreeWidgetItem *deepItem = vendorItem ? vendorItem->child(0) : nullptr;
    check(deepItem != nullptr, QStringLiteral("取到 vendor 的第一个子目录"));
    if (vendorItem && deepItem) {
        QTreeWidgetItem *firstDirItem = vendorItem->child(0);
        QTreeWidgetItem *secondDirItem = vendorItem->child(1);
        deepItem->setExpanded(true);
        pump(80);
        check(deepItem->childCount() == 5,
              QStringLiteral("展开后创建 5 个文件节点（实际 %1）").arg(deepItem->childCount()));

        QList<QTreeWidgetItem *> filesBefore;
        for (int i = 0; i < deepItem->childCount(); ++i)
            filesBefore.append(deepItem->child(i));

        // 内容未变时刷新两层：子项必须还是同一批指针，不能 takeChildren + addChildren 重建
        check(refreshDir(&window, vendorPath), QStringLiteral("调用 refreshTreeDir(vendor)"));
        check(refreshDir(&window, deepItem->data(0, Qt::UserRole).toString()),
              QStringLiteral("调用 refreshTreeDir(deep_000)"));
        pump(30);
        bool sameItems = deepItem->childCount() == filesBefore.size();
        for (int i = 0; sameItems && i < filesBefore.size(); ++i)
            sameItems = deepItem->child(i) == filesBefore.at(i);
        check(sameItems, QStringLiteral("内容未变时文件子项指针不变"));
        check(vendorItem->childCount() == 2 && vendorItem->child(0) == firstDirItem
                  && vendorItem->child(1) == secondDirItem,
              QStringLiteral("内容未变时目录子项指针不变"));

        // 磁盘新增目录：只补一个新节点，原有节点指针不变
        const QString newDir = QDir(small.root).filePath(QStringLiteral("vendor/deep_new"));
        QDir().mkpath(newDir);
        writeFile(QDir(newDir).filePath(QStringLiteral("n.cpp")),
                  QStringLiteral("int n() { return 0; }\n"));
        refreshDir(&window, vendorPath);
        pump(30);
        check(vendorItem->childCount() == 3,
              QStringLiteral("磁盘新增目录后只补一个子项（实际 %1）").arg(vendorItem->childCount()));
        check(vendorItem->childCount() == 3
                  && vendorItem->child(0) == firstDirItem
                  && vendorItem->child(1) == secondDirItem,
              QStringLiteral("新增目录后原有子项指针不变"));
        check(vendorItem->childCount() == 3
                  && QDir(vendorItem->child(2)->data(0, Qt::UserRole).toString()).absolutePath()
                         == newDir,
              QStringLiteral("新节点指向新增目录"));

        // 磁盘删除目录：只移除对应节点
        QDir(newDir).removeRecursively();
        refreshDir(&window, vendorPath);
        pump(30);
        check(vendorItem->childCount() == 2 && vendorItem->child(0) == firstDirItem
                  && vendorItem->child(1) == secondDirItem,
              QStringLiteral("磁盘删除目录后只移除对应子项"));
    }

    // ---- 场景 4/5：大语料下的节点数与后台扫描遍数 ----
    out << QStringLiteral("\n场景 4/5：打开 %1 文件语料\n").arg(big.files);
    IndexBuilder::resetScanStats();
    openTimer.restart();
    window.openProjectDirectory(big.root);
    pump(50);
    const qint64 bigOpenMs = openTimer.elapsed();

    check(tree->topLevelItemCount() == 1, QStringLiteral("切换目录后仍只有一个根节点"));
    QTreeWidgetItem *bigRoot = tree->topLevelItem(0);
    check(bigRoot && bigRoot->childCount() == big.topLevel,
          QStringLiteral("顶层子项数 = 根的直接子项数 %1（实际 %2），与总文件数无关")
              .arg(big.topLevel)
              .arg(bigRoot ? bigRoot->childCount() : -1));
    check(bigRoot && bigRoot->childCount() == small.topLevel,
          QStringLiteral("小/大语料的顶层子项数相同"));
    check(bigRoot && countNodes(bigRoot) == big.topLevel + 1,
          QStringLiteral("打开时只建根的一层（实际节点数 %1）")
              .arg(bigRoot ? countNodes(bigRoot) : -1));

    const IndexBuilder::ScanStats scan = waitForScan(120000);
    check(scan.dirsVisited == big.dirs,
          QStringLiteral("后台扫描每个目录只访问一次：%1（期望 %2）")
              .arg(scan.dirsVisited)
              .arg(big.dirs));
    check(scan.filesMatched == big.files,
          QStringLiteral("文件清单一次收集完成：%1（期望 %2）")
              .arg(scan.filesMatched)
              .arg(big.files));
    check(scan.binaryProbes == 0 && scan.probeBytes == 0,
          QStringLiteral("打开目录不读文件内容：嗅探 %1 次 / %2 字节")
              .arg(scan.binaryProbes)
              .arg(scan.probeBytes));

    // 非计数断言：只打印耗时，便于人工对照（不设硬阈值，避免机器负载造成假失败）
    out << QStringLiteral("  打开耗时：small %1 ms / big %2 ms（不含后台扫描）\n")
               .arg(smallOpenMs)
               .arg(bigOpenMs);

    // ---- 场景 4：RSS 增量 ----
    out << QStringLiteral("\n场景 4：进程 RSS 增量\n");
    const qint64 rssAfter = currentRssBytes();
    if (rssBefore > 0 && rssAfter > 0) {
        const double deltaMb = (rssAfter - rssBefore) / (1024.0 * 1024.0);
        out << QStringLiteral("  RSS 增量：%1 MB（阈值 200 MB）\n").arg(deltaMb, 0, 'f', 1);
        out.flush();
        check(deltaMb < 200.0, QStringLiteral("打开 %1 文件语料后 RSS 增量 < 200 MB")
                                   .arg(big.files));
    } else {
        out << QStringLiteral("  SKIP：当前平台读不到 /proc/self/statm\n");
    }

    out << (gFailures == 0 ? QStringLiteral("\n全部检查通过\n")
                           : QStringLiteral("\n失败 %1 项\n").arg(gFailures));
    out.flush();
    return gFailures == 0 ? 0 : 1;
}