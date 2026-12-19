#include "Restarter.h"

#include <QCoreApplication>
#include <QDebug>
#include <QtCore/QProcess>
#include <QVariant>

namespace {
    constexpr auto restartKey = "restart";
}

Restarter::Restarter(const QString &workingDir) : m_workingDir(workingDir) {
}

void Restarter::requestRestart() {
    QCoreApplication::instance()->setProperty(restartKey, true);
}

bool Restarter::restartRequested() {
    const auto *application = QCoreApplication::instance();
    return application && application->property(restartKey).toBool();
}

int Restarter::restartOrExit(int exitCode) const {
    return restartRequested() ? restart(exitCode) : exitCode;
}

int Restarter::restart(int exitCode) const {
    const auto applicationFilePath = QCoreApplication::applicationFilePath();
    const auto applicationArguments = QCoreApplication::arguments().mid(1);
    const auto started =
        QProcess::startDetached(applicationFilePath, applicationArguments, m_workingDir);
    if (started)
        qDebug() << "Restarting application..." << applicationFilePath << applicationArguments;
    else
        qWarning() << "Failed to restart application" << applicationFilePath;
    return exitCode;
}
