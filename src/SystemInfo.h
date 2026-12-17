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

// Tool capability snapshot: tells an external backend up front which tools are available
// locally and which are not, avoiding trial-and-error (e.g. starting a GUI without an X
// display, or assuming rg exists).
struct ToolEnvironment
{
    QString display;          // DISPLAY value; empty when unset
    QString kicadCli;         // kicad-cli path
    QString kicadCliVersion;
    QString eeschema;         // eeschema path (only used to warn against interactive driving)
    QString rg;               // rg path
    QString python3;          // python3 path
    QString python3Version;
    QString pcbnew;           // pcbnew module version; empty when not importable
};

// Collects tool capabilities. Cached in-process for 5 minutes so turns do not keep spawning processes.
ToolEnvironment collectToolEnvironment();

// Environment facts for the model; empty string means there is nothing to report.
QString toolEnvironmentSummary(const ToolEnvironment &env);

#endif // SYSTEMINFO_H
