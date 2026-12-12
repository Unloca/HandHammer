// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QSettings>
#include <QStringList>

#include "AgentCli.h"
#include "MainWindow.h"

int main(int argc, char *argv[])
{
    // Headless mode: skip QApplication so no Qt platform plugin is needed without a display.
    QStringList arguments;
    arguments.reserve(argc);
    for (int i = 0; i < argc; ++i)
        arguments << QString::fromLocal8Bit(argv[i]);
    if (agentModeRequested(arguments)) {
        QCoreApplication app(argc, argv);
        QCoreApplication::setApplicationName(QStringLiteral("HandHammer"));
        QCoreApplication::setOrganizationName(QStringLiteral("HandHammer"));
        return runAgentCli(app.arguments());
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("HandHammer"));
    QApplication::setOrganizationName(QStringLiteral("HandHammer"));

    MainWindow window;
    window.show();

    // Allow `handhammer <dir>` to open a project directly at startup.
    if (argc > 1) {
        const QString dir = QString::fromLocal8Bit(argv[1]);
        if (QFileInfo(dir).isDir())
            window.openProjectDirectory(dir);
    }

    return app.exec();
}
