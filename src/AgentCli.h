// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef AGENTCLI_H
#define AGENTCLI_H

#include <QStringList>

// Headless runner entry point. main() detects --agent before creating the QApplication
// and instead creates the app object as a QCoreApplication, then calls runAgentCli.
bool agentModeRequested(const QStringList &arguments);

// Run one headless task (or resume from a suspended snapshot). Returns the process exit code:
// 0 success, 1 failure, 2 budget/time ran out unfinished, 3 approval denied, 64 bad arguments.
int runAgentCli(const QStringList &arguments);

#endif // AGENTCLI_H
