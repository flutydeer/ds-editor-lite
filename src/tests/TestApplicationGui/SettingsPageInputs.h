#pragma once

#include <QStringList>

class QJsonObject;
class QQuickItem;
class AppOptionsDialog;
class RestartDialog;

namespace TestSupport {
    RestartDialog *restartPrompt(const AppOptionsDialog &page);
    void deferRestart(AppOptionsDialog &page);
    QStringList optionPaths(QQuickItem *control);
    void readSavedOptions(QJsonObject &options);
}
