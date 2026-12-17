// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "SystemInfo.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>

namespace {

// Run one fixed read-only command (no shell; arguments come from code) and kill it on timeout
QString runCommand(const QString &program, const QStringList &arguments, int timeoutMs,
                   QString *error)
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForStarted(500)) {
        if (error)
            *error = QStringLiteral("%1 not available").arg(program);
        return QString();
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(200);
        if (error)
            *error = QStringLiteral("%1 timed out").arg(program);
        return QString();
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error)
            *error = QStringLiteral("%1 exited with %2").arg(program).arg(process.exitCode());
        return QString();
    }
    return QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
}

qint64 toGiB(qint64 bytes)
{
    if (bytes <= 0)
        return -1;
    return qRound64(bytes / 1024.0 / 1024.0 / 1024.0);
}

// size() of files under /proc is always 0 and atEnd() returns true at once, so read in chunks until EOF
QByteArray readFileFully(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QByteArray();
    QByteArray data;
    while (true) {
        const QByteArray chunk = file.read(4096);
        if (chunk.isEmpty())
            break;
        data += chunk;
    }
    return data;
}

qint64 totalMemoryBytes()
{
#if defined(Q_OS_LINUX)
    // /proc/meminfo: "MemTotal:       65869800 kB"
    const QByteArray data = readFileFully(QStringLiteral("/proc/meminfo"));
    const QList<QByteArray> lines = data.split('\n');
    for (const QByteArray &line : lines) {
        if (!line.startsWith("MemTotal:"))
            continue;
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() < 2)
            return -1;
        bool ok = false;
        const qint64 kb = parts.at(1).toLongLong(&ok);
        return ok ? kb * 1024 : -1;
    }
    return -1;
#elif defined(Q_OS_MACOS)
    const QString out = runCommand(QStringLiteral("sysctl"),
                                   {QStringLiteral("-n"), QStringLiteral("hw.memsize")}, 1500,
                                   nullptr);
    bool ok = false;
    const qint64 bytes = out.toLongLong(&ok);
    return ok ? bytes : -1;
#elif defined(Q_OS_WIN)
    const QString out =
        runCommand(QStringLiteral("wmic"),
                   {QStringLiteral("ComputerSystem"), QStringLiteral("get"),
                    QStringLiteral("TotalPhysicalMemory"), QStringLiteral("/value")},
                   2500, nullptr);
    const QRegularExpression re(QStringLiteral("TotalPhysicalMemory=(\\d+)"));
    const QRegularExpressionMatch match = re.match(out);
    if (!match.hasMatch())
        return -1;
    bool ok = false;
    const qint64 bytes = match.captured(1).toLongLong(&ok);
    return ok ? bytes : -1;
#else
    return -1;
#endif
}

QString cpuModel()
{
#if defined(Q_OS_LINUX)
    const QByteArray data = readFileFully(QStringLiteral("/proc/cpuinfo"));
    const QList<QByteArray> lines = data.split('\n');
    for (const QByteArray &line : lines) {
        if (!line.startsWith("model name"))
            continue;
        const int colon = line.indexOf(':');
        if (colon >= 0) {
            const QString name = QString::fromLocal8Bit(line.mid(colon + 1)).trimmed();
            if (!name.isEmpty())
                return name;
        }
    }
    return QString();
#elif defined(Q_OS_MACOS)
    return runCommand(QStringLiteral("sysctl"),
                      {QStringLiteral("-n"), QStringLiteral("machdep.cpu.brand_string")}, 1500,
                      nullptr);
#elif defined(Q_OS_WIN)
    return QString::fromLocal8Bit(qgetenv("PROCESSOR_IDENTIFIER")).trimmed();
#else
    return QString();
#endif
}

// Unified GPU description: each probe only fills these fields
struct GpuInfo
{
    QString name;
    qint64 vramMiB = -1;
    QString driver;
    QString backend; // data source, for troubleshooting
};

using GpuParseFn = QList<GpuInfo> (*)(const QString &output);

QString formatGpu(const GpuInfo &gpu)
{
    QString line = gpu.name;
    if (gpu.vramMiB > 0)
        line += QStringLiteral(", %1 MiB VRAM").arg(gpu.vramMiB);
    if (!gpu.driver.isEmpty())
        line += QStringLiteral(", driver %1").arg(gpu.driver);
    return line;
}

QList<GpuInfo> parseNvidiaSmi(const QString &output)
{
    QList<GpuInfo> gpus;
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &raw : lines) {
        const QStringList fields = raw.split(QLatin1Char(','));
        GpuInfo gpu;
        gpu.name = fields.value(0).trimmed();
        if (gpu.name.isEmpty())
            continue;
        bool ok = false;
        const qint64 mib = fields.value(1).trimmed().toLongLong(&ok);
        if (ok && mib > 0)
            gpu.vramMiB = mib;
        gpu.driver = fields.value(2).trimmed();
        gpu.backend = QStringLiteral("nvidia-smi");
        gpus.append(gpu);
    }
    return gpus;
}

// Text output of rocm-smi --showproductname --showmeminfo vram:
//   GPU[0]  : Card series:       AMD Radeon RX 7900 XTX
//   GPU[0]  : VRAM Total Memory (B):  25753026560
QList<GpuInfo> parseRocmSmi(const QString &output)
{
    QMap<int, GpuInfo> byIndex;
    const QRegularExpression nameRe(
        QStringLiteral("GPU\\[(\\d+)\\][^:]*:\\s*Card (?:series|model):\\s*(.+)"));
    const QRegularExpression vramRe(
        QStringLiteral("GPU\\[(\\d+)\\][^:]*:\\s*VRAM Total Memory \\(B\\):\\s*(\\d+)"));

    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch nameMatch = nameRe.match(line);
        if (nameMatch.hasMatch()) {
            GpuInfo &gpu = byIndex[nameMatch.captured(1).toInt()];
            gpu.name = nameMatch.captured(2).trimmed();
            gpu.backend = QStringLiteral("rocm-smi");
        }
        const QRegularExpressionMatch vramMatch = vramRe.match(line);
        if (vramMatch.hasMatch()) {
            bool ok = false;
            const qint64 bytes = vramMatch.captured(2).toLongLong(&ok);
            if (ok && bytes > 0) {
                GpuInfo &gpu = byIndex[vramMatch.captured(1).toInt()];
                gpu.vramMiB = bytes / 1024 / 1024;
                gpu.backend = QStringLiteral("rocm-smi");
            }
        }
    }

    QList<GpuInfo> gpus;
    for (auto it = byIndex.constBegin(); it != byIndex.constEnd(); ++it) {
        if (!it->name.isEmpty())
            gpus.append(*it);
    }
    return gpus;
}

// clinfo device blocks: only devices whose Device Type contains GPU count as GPUs, excluding OpenCL CPU devices
QList<GpuInfo> parseClinfo(const QString &output)
{
    QList<GpuInfo> gpus;
    GpuInfo current;
    bool active = false;
    bool isGpu = false;

    auto flush = [&]() {
        if (active && isGpu && !current.name.isEmpty()) {
            current.backend = QStringLiteral("clinfo");
            gpus.append(current);
        }
        current = GpuInfo();
        active = false;
        isGpu = false;
    };

    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith(QStringLiteral("Device Name"))) {
            flush();
            active = true;
            current.name = line.mid(int(qstrlen("Device Name"))).trimmed();
            continue;
        }
        if (!active)
            continue;
        if (line.startsWith(QStringLiteral("Device Type"))) {
            isGpu = line.mid(int(qstrlen("Device Type"))).contains(QStringLiteral("GPU"));
        } else if (line.startsWith(QStringLiteral("Global memory size"))) {
            // "Global memory size   25393692672 (23.65GiB)"
            const QString value = line.mid(int(qstrlen("Global memory size"))).trimmed();
            bool ok = false;
            const qint64 bytes = value.section(QLatin1Char(' '), 0, 0).toLongLong(&ok);
            if (ok && bytes > 0)
                current.vramMiB = bytes / 1024 / 1024;
        } else if (line.startsWith(QStringLiteral("Driver Version"))) {
            current.driver = line.mid(int(qstrlen("Driver Version"))).trimmed();
        }
    }
    flush();
    return gpus;
}

QList<GpuInfo> parseSystemProfiler(const QString &output)
{
    QList<GpuInfo> gpus;
    GpuInfo current;
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QStringLiteral("Chipset Model:"))) {
            if (!current.name.isEmpty()) {
                current.backend = QStringLiteral("system_profiler");
                gpus.append(current);
                current = GpuInfo();
            }
            current.name = line.mid(int(qstrlen("Chipset Model:"))).trimmed();
        } else if (line.startsWith(QStringLiteral("VRAM (Total):")) && !current.name.isEmpty()) {
            const QString value = line.mid(int(qstrlen("VRAM (Total):"))).trimmed();
            bool ok = false;
            const double gb = value.section(QLatin1Char(' '), 0, 0).toDouble(&ok);
            if (ok && gb > 0)
                current.vramMiB = qRound64(gb * 1024);
        }
    }
    if (!current.name.isEmpty()) {
        current.backend = QStringLiteral("system_profiler");
        gpus.append(current);
    }
    return gpus;
}

// Layer 3: no vendor tool required. On Linux, take the model from lspci and VRAM from sysfs
QList<GpuInfo> probeLinuxGeneric()
{
    QList<GpuInfo> gpus;

    QStringList slotOrder;
    QHash<QString, QString> nameBySlot;
    for (const QString &deviceClass : {QStringLiteral("::0300"), QStringLiteral("::0302")}) {
        const QString out = runCommand(QStringLiteral("lspci"),
                                       {QStringLiteral("-d"), deviceClass, QStringLiteral("-nn")},
                                       2000, nullptr);
        const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &raw : lines) {
            const QString line = raw.trimmed();
            const QString slot = line.section(QLatin1Char(' '), 0, 0);
            const int colon = line.indexOf(QStringLiteral(": "));
            if (slot.isEmpty() || colon < 0)
                continue;
            QString name = line.mid(colon + 2);
            // Strip the trailing [10de:2204] and (rev a1), keeping only the readable model name
            name.remove(QRegularExpression(QStringLiteral(
                "\\s*\\[[0-9a-fA-F]{4}:[0-9a-fA-F]{4}\\]")));
            name.remove(QRegularExpression(QStringLiteral("\\s*\\(rev [^)]*\\)\\s*$")));
            name = name.trimmed();
            if (name.isEmpty() || nameBySlot.contains(slot))
                continue;
            nameBySlot.insert(slot, name);
            slotOrder.append(slot);
        }
    }
    if (slotOrder.isEmpty())
        return gpus;

    // Drivers such as amdgpu expose total VRAM in sysfs; uevent maps the card number back to the PCI slot
    QHash<QString, qint64> vramBySlot;
    const QDir drm(QStringLiteral("/sys/class/drm"));
    const QStringList cards =
        drm.entryList({QStringLiteral("card[0-9]*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &card : cards) {
        if (card.contains(QLatin1Char('-')))
            continue; // connector directories such as card0-DP-1
        const QString deviceDir = drm.absoluteFilePath(card + QStringLiteral("/device"));
        QFile uevent(deviceDir + QStringLiteral("/uevent"));
        if (!uevent.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        const QString ueventText = QString::fromLocal8Bit(uevent.readAll());
        const QRegularExpressionMatch slotMatch =
            QRegularExpression(QStringLiteral("PCI_SLOT_NAME=([0-9a-fA-F:.]+)")).match(ueventText);
        if (!slotMatch.hasMatch())
            continue;
        const QString fullSlot = slotMatch.captured(1);
        const QString shortSlot = fullSlot.mid(fullSlot.indexOf(QLatin1Char(':')) + 1);

        QFile vramFile(deviceDir + QStringLiteral("/mem_info_vram_total"));
        if (!vramFile.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        bool ok = false;
        const qint64 bytes = vramFile.readAll().trimmed().toLongLong(&ok);
        if (ok && bytes > 0)
            vramBySlot.insert(shortSlot, bytes / 1024 / 1024);
    }

    for (const QString &slot : slotOrder) {
        GpuInfo gpu;
        gpu.name = nameBySlot.value(slot);
        gpu.vramMiB = vramBySlot.value(slot, -1);
        gpu.backend = QStringLiteral("lspci/sysfs");
        gpus.append(gpu);
    }
    return gpus;
}

QList<GpuInfo> probeWindowsGeneric()
{
    QList<GpuInfo> gpus;
#if defined(Q_OS_WIN)
    // AdapterRAM is a 32-bit field that overflows above 8 GB, so it is only used as a fallback
    const QString out = runCommand(
        QStringLiteral("powershell"),
        {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"),
         QStringLiteral("Get-CimInstance Win32_VideoController | Select-Object Name,AdapterRAM,"
                        "DriverVersion | ConvertTo-Json -Compress")},
        6000, nullptr);
    const QJsonDocument doc = QJsonDocument::fromJson(out.toUtf8());
    QJsonArray array;
    if (doc.isArray()) {
        array = doc.array();
    } else if (doc.isObject()) {
        array.append(doc.object());
    }
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        GpuInfo gpu;
        gpu.name = object.value(QStringLiteral("Name")).toString().trimmed();
        if (gpu.name.isEmpty())
            continue;
        gpu.driver = object.value(QStringLiteral("DriverVersion")).toString().trimmed();
        const double adapterRam = object.value(QStringLiteral("AdapterRAM")).toDouble();
        if (adapterRam > 0)
            gpu.vramMiB = qRound64(adapterRam / (1024.0 * 1024.0));
        gpu.backend = QStringLiteral("wmi");
        gpus.append(gpu);
    }
#elif defined(Q_OS_MACOS)
    const QString out = runCommand(QStringLiteral("system_profiler"),
                                   {QStringLiteral("SPDisplaysDataType")}, 5000, nullptr);
    gpus = parseSystemProfiler(out);
#endif
    return gpus;
}

QList<GpuInfo> probeGenericGpus()
{
#if defined(Q_OS_LINUX)
    return probeLinuxGeneric();
#else
    return probeWindowsGeneric();
#endif
}

// Return one descriptive line per GPU, and best-effort CUDA / ROCm versions
QStringList detectGpus(QString *cuda, QStringList *notes)
{
    struct VendorProbe
    {
        QString program;
        QStringList arguments;
        int timeoutMs;
        GpuParseFn parse;
    };
    const QList<VendorProbe> vendorProbes = {
        {QStringLiteral("nvidia-smi"),
         {QStringLiteral("--query-gpu=name,memory.total,driver_version"),
          QStringLiteral("--format=csv,noheader,nounits")},
         2500, &parseNvidiaSmi},
        {QStringLiteral("rocm-smi"),
         {QStringLiteral("--showproductname"), QStringLiteral("--showmeminfo"),
          QStringLiteral("vram")},
         3000, &parseRocmSmi},
    };

    QList<GpuInfo> gpus;
    QString firstError;

    // Layer 1: vendor tools, first one to answer wins
    for (const VendorProbe &probe : vendorProbes) {
        QString error;
        const QString output = runCommand(probe.program, probe.arguments, probe.timeoutMs, &error);
        if (!output.isEmpty()) {
            gpus = probe.parse(output);
            if (!gpus.isEmpty())
                break;
        }
        if (firstError.isEmpty())
            firstError = error;
    }

    // Layer 2: cross-vendor runtimes; clinfo enumerates the NVIDIA/AMD/Intel OpenCL implementations
    if (gpus.isEmpty()) {
        const QString output = runCommand(QStringLiteral("clinfo"), {}, 3000, nullptr);
        if (!output.isEmpty())
            gpus = parseClinfo(output);
    }

    // Layer 3: zero-dependency fallback, enumerating display controllers wherever the system has them
    if (gpus.isEmpty())
        gpus = probeGenericGpus();

    bool hasNvidia = false;
    bool hasAmd = false;
    for (const GpuInfo &gpu : gpus) {
        if (gpu.name.contains(QStringLiteral("NVIDIA"), Qt::CaseInsensitive)
            || gpu.backend == QStringLiteral("nvidia-smi"))
            hasNvidia = true;
        if (gpu.name.contains(QStringLiteral("AMD"), Qt::CaseInsensitive)
            || gpu.name.contains(QStringLiteral("Radeon"), Qt::CaseInsensitive)
            || gpu.backend == QStringLiteral("rocm-smi"))
            hasAmd = true;
    }

    if (cuda) {
        if (hasNvidia) {
            // The CUDA version reported by the driver says more about the runnable environment than nvcc does
            const QString smi = runCommand(QStringLiteral("nvidia-smi"), {}, 2500, nullptr);
            const QRegularExpressionMatch match =
                QRegularExpression(QStringLiteral("CUDA Version:\\s*([0-9.]+)")).match(smi);
            if (match.hasMatch()) {
                *cuda = match.captured(1);
            } else {
                const QString nvcc =
                    runCommand(QStringLiteral("nvcc"), {QStringLiteral("--version")}, 2000, nullptr);
                const QRegularExpressionMatch nvccMatch =
                    QRegularExpression(QStringLiteral("release ([0-9.]+)")).match(nvcc);
                if (nvccMatch.hasMatch())
                    *cuda = nvccMatch.captured(1);
            }
        } else if (hasAmd) {
            const QString version =
                runCommand(QStringLiteral("rocm-smi"), {QStringLiteral("--version")}, 2000,
                           nullptr);
            const QRegularExpressionMatch match =
                QRegularExpression(QStringLiteral("ROCm version:\\s*([0-9.]+)")).match(version);
            if (match.hasMatch())
                *cuda = match.captured(1);
        }
    }

    QStringList result;
    for (const GpuInfo &gpu : gpus)
        result.append(formatGpu(gpu));

    if (result.isEmpty() && notes && !firstError.isEmpty())
        notes->append(QStringLiteral("GPU (%1)").arg(firstError));
    return result;
}

} // namespace

SystemInfo collectSystemInfo(const QString &diskPath)
{
    // Hardware rarely changes, so cache for 5 minutes; repeated tool calls do not spawn processes each time
    struct CacheEntry
    {
        qint64 stamp = 0;
        SystemInfo info;
    };
    static QHash<QString, CacheEntry> cache;
    constexpr qint64 kCacheTtlMs = 5 * 60 * 1000;

    const QString key = diskPath.isEmpty() ? QStringLiteral("/") : diskPath;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto hit = cache.constFind(key);
    if (hit != cache.constEnd() && now - hit->stamp < kCacheTtlMs)
        return hit->info;

    SystemInfo info;
    info.os = QStringLiteral("%1 (kernel %2)")
                  .arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion());
    info.cpu = cpuModel();
    info.cpuThreads = QThread::idealThreadCount();

    const qint64 memoryBytes = totalMemoryBytes();
    info.memoryGiB = toGiB(memoryBytes);
    if (info.memoryGiB <= 0)
        info.notes.append(QStringLiteral("physical memory"));

    QStorageInfo storage(diskPath);
    if (!storage.isValid() || !storage.isReady())
        storage = QStorageInfo::root();
    if (storage.isValid() && storage.isReady()) {
        info.diskPath = storage.rootPath();
        info.diskFreeGiB = toGiB(storage.bytesAvailable());
        info.diskTotalGiB = toGiB(storage.bytesTotal());
    } else {
        info.notes.append(QStringLiteral("disk space"));
    }

    info.gpus = detectGpus(&info.cuda, &info.notes);

    CacheEntry entry;
    entry.stamp = now;
    entry.info = info;
    cache.insert(key, entry);
    return info;
}

QString systemInfoSummary(const SystemInfo &info)
{
    QStringList lines;
    lines << QStringLiteral("Machine environment (measured locally by HandHammer on the user's "
                            "computer; treat as facts and do not claim you cannot access the "
                            "machine):");

    bool amd = false;
    bool nvidia = false;
    for (const QString &gpu : info.gpus) {
        if (gpu.contains(QStringLiteral("Radeon"), Qt::CaseInsensitive)
            || gpu.contains(QStringLiteral("AMD"), Qt::CaseInsensitive))
            amd = true;
        if (gpu.contains(QStringLiteral("NVIDIA"), Qt::CaseInsensitive)
            || gpu.contains(QStringLiteral("GeForce"), Qt::CaseInsensitive))
            nvidia = true;
    }
    const bool hasComputeVendor = amd || nvidia;
    const QString computeLabel = (amd && !nvidia) ? QStringLiteral("ROCm") : QStringLiteral("CUDA");

    const QString os = info.os.trimmed();
    if (!os.isEmpty())
        lines << QStringLiteral("OS: %1").arg(os);
    if (!info.cpu.isEmpty()) {
        if (info.cpuThreads > 0)
            lines << QStringLiteral("CPU: %1 (%2 threads)").arg(info.cpu).arg(info.cpuThreads);
        else
            lines << QStringLiteral("CPU: %1").arg(info.cpu);
    }
    if (info.memoryGiB > 0)
        lines << QStringLiteral("RAM: %1 GiB").arg(info.memoryGiB);
    if (info.diskTotalGiB > 0) {
        lines << QStringLiteral("Disk (%1): %2 GiB free of %3 GiB")
                     .arg(info.diskPath)
                     .arg(info.diskFreeGiB)
                     .arg(info.diskTotalGiB);
    }
    if (info.gpus.isEmpty())
        lines << QStringLiteral("GPU: none detected (no vendor tool, OpenCL runtime or display "
                                "controller found)");
    else
        lines << QStringLiteral("GPU: %1").arg(info.gpus.join(QStringLiteral("; ")));
    if (hasComputeVendor && !info.cuda.isEmpty())
        lines << QStringLiteral("%1: %2").arg(computeLabel, info.cuda);
    else if (hasComputeVendor && !info.gpus.isEmpty())
        lines << QStringLiteral("%1: not reported (no vendor toolchain detected)").arg(computeLabel);
    for (const QString &note : info.notes)
        lines << QStringLiteral("Unavailable: %1").arg(note);
    return lines.join(QLatin1Char('\n'));
}

QString systemInfoOneLine(const SystemInfo &info)
{
    QStringList parts;
    if (!info.cpu.isEmpty()) {
        parts << (info.cpuThreads > 0
                      ? QStringLiteral("%1 (%2 threads)").arg(info.cpu).arg(info.cpuThreads)
                      : info.cpu);
    }
    if (info.memoryGiB > 0)
        parts << QStringLiteral("%1 GiB RAM").arg(info.memoryGiB);
    if (info.diskTotalGiB > 0)
        parts << QStringLiteral("%1 GiB free on %2").arg(info.diskFreeGiB).arg(info.diskPath);
    if (info.gpus.isEmpty()) {
        parts << QStringLiteral("no GPU detected");
    } else {
        for (const QString &gpu : info.gpus)
            parts << gpu;
    }
    if (!info.cuda.isEmpty()) {
        bool amd = false;
        for (const QString &gpu : info.gpus) {
            if (gpu.contains(QStringLiteral("Radeon"), Qt::CaseInsensitive)
                || gpu.contains(QStringLiteral("AMD"), Qt::CaseInsensitive))
                amd = true;
        }
        parts << QStringLiteral("%1 %2").arg(amd ? QStringLiteral("ROCm") : QStringLiteral("CUDA"),
                                             info.cuda);
    }
    return parts.join(QStringLiteral(", "));
}

QJsonObject systemInfoJson(const SystemInfo &info)
{
    QJsonObject result;
    if (!info.os.isEmpty())
        result.insert(QStringLiteral("os"), info.os);
    if (!info.cpu.isEmpty()) {
        result.insert(QStringLiteral("cpu"), info.cpu);
        if (info.cpuThreads > 0)
            result.insert(QStringLiteral("cpu_threads"), info.cpuThreads);
    }
    if (info.memoryGiB > 0)
        result.insert(QStringLiteral("ram_gib"), info.memoryGiB);
    if (info.diskTotalGiB > 0) {
        result.insert(QStringLiteral("disk"),
                      QJsonObject{{QStringLiteral("path"), info.diskPath},
                                  {QStringLiteral("free_gib"), info.diskFreeGiB},
                                  {QStringLiteral("total_gib"), info.diskTotalGiB}});
    }
    if (!info.gpus.isEmpty()) {
        QJsonArray gpus;
        for (const QString &gpu : info.gpus)
            gpus.append(gpu);
        result.insert(QStringLiteral("gpus"), gpus);
    }
    if (!info.cuda.isEmpty()) {
        bool amd = false;
        for (const QString &gpu : info.gpus) {
            if (gpu.contains(QStringLiteral("Radeon"), Qt::CaseInsensitive)
                || gpu.contains(QStringLiteral("AMD"), Qt::CaseInsensitive))
                amd = true;
        }
        result.insert(amd ? QStringLiteral("rocm") : QStringLiteral("cuda"), info.cuda);
    }
    if (!info.notes.isEmpty()) {
        QJsonArray notes;
        for (const QString &note : info.notes)
            notes.append(note);
        result.insert(QStringLiteral("unavailable"), notes);
    }
    if (result.isEmpty())
        result.insert(QStringLiteral("error"), QStringLiteral("no hardware information available"));
    return result;
}

ToolEnvironment collectToolEnvironment()
{
    // Tool availability rarely changes: cache for 5 minutes so turns do not keep spawning processes
    struct CacheEntry
    {
        qint64 stamp = 0;
        ToolEnvironment env;
    };
    static CacheEntry cache;
    constexpr qint64 kCacheTtlMs = 5 * 60 * 1000;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (cache.stamp != 0 && now - cache.stamp < kCacheTtlMs)
        return cache.env;

    ToolEnvironment env;
    env.display = qEnvironmentVariable("DISPLAY").trimmed();
    env.kicadCli = QStandardPaths::findExecutable(QStringLiteral("kicad-cli"));
    if (!env.kicadCli.isEmpty())
        env.kicadCliVersion =
            runCommand(env.kicadCli, {QStringLiteral("--version")}, 1500, nullptr);
    env.eeschema = QStandardPaths::findExecutable(QStringLiteral("eeschema"));
    env.rg = QStandardPaths::findExecutable(QStringLiteral("rg"));
    env.python3 = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (!env.python3.isEmpty()) {
        env.python3Version =
            runCommand(env.python3, {QStringLiteral("--version")}, 1500, nullptr);
        env.pcbnew = runCommand(
            env.python3,
            {QStringLiteral("-c"),
             QStringLiteral("import pcbnew; print(pcbnew.GetBuildVersion())")},
            3000, nullptr);
    }

    cache.stamp = now;
    cache.env = env;
    return env;
}

QString toolEnvironmentSummary(const ToolEnvironment &env)
{
    QStringList lines;
    lines << QStringLiteral("Local tool environment (measured by HandHammer on this machine; "
                            "treat as facts instead of probing by trial and error):");
#if defined(Q_OS_LINUX)
    if (env.display.isEmpty())
        lines << QStringLiteral("- DISPLAY: unset. There is no X display, so GUI apps "
                                "(eeschema, pcbnew GUI, Xvfb screenshots) cannot open a display; "
                                "use kicad-cli for schematic/PCB export instead of the GUI");
    else
        lines << QStringLiteral("- DISPLAY: %1").arg(env.display);
#endif
    if (env.kicadCli.isEmpty()) {
        lines << QStringLiteral("- kicad-cli: not found in PATH");
    } else {
        QString line = QStringLiteral("- kicad-cli: %1").arg(env.kicadCli);
        if (!env.kicadCliVersion.isEmpty())
            line += QStringLiteral(" (%1)").arg(env.kicadCliVersion);
        lines << line;
    }
    if (!env.eeschema.isEmpty())
        lines << QStringLiteral("- eeschema GUI: installed at %1; do not drive it interactively, "
                                "use kicad-cli for exports")
                     .arg(env.eeschema);
    if (env.rg.isEmpty())
        lines << QStringLiteral("- rg: not found in PATH; use grep or search_text with "
                                "path/glob/limit instead");
    else
        lines << QStringLiteral("- rg: %1").arg(env.rg);
    if (env.python3.isEmpty()) {
        lines << QStringLiteral("- python3: not found in PATH");
    } else {
        QString line = QStringLiteral("- python3: %1").arg(env.python3);
        if (!env.python3Version.isEmpty())
            line += QStringLiteral(" (%1)").arg(env.python3Version);
        lines << line;
        if (env.pcbnew.isEmpty())
            lines << QStringLiteral("- pcbnew Python module: not importable from python3");
        else
            lines << QStringLiteral("- pcbnew Python module: %1").arg(env.pcbnew);
    }
    return lines.join(QLatin1Char('\n'));
}
