// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef SYSTEMINFO_H
#define SYSTEMINFO_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

// Snapshot of the local environment: hardware facts the AI needs to judge whether this machine can run a model.
// Read-only collection; no command string from external input is accepted.
struct SystemInfo
{
    QString os;              // Distro + kernel
    QString cpu;             // CPU model
    int cpuThreads = -1;     // Logical core count
    qint64 memoryGiB = -1;   // Physical memory
    QString diskPath;        // Partition being measured (usually the one holding the project root)
    qint64 diskFreeGiB = -1;
    qint64 diskTotalGiB = -1;
    QStringList gpus;        // One line per card: model / VRAM / driver version
    QString cuda;            // CUDA version (driver first, then nvcc)
    QStringList notes;       // Notes on failed or degraded collection
};

// Collects the local environment. Cached in-process for 5 minutes so repeated turns do not keep calling nvidia-smi.
SystemInfo collectSystemInfo(const QString &diskPath = QString());

// Compact text for the model: one item per line; failures explicitly say 「未能获取」
QString systemInfoSummary(const SystemInfo &info);

// One-line summary: always sent with requests, negligible cost
QString systemInfoOneLine(const SystemInfo &info);

// Structured result of the system_info tool
QJsonObject systemInfoJson(const SystemInfo &info);

#endif // SYSTEMINFO_H
