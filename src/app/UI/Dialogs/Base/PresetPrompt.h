#pragma once

#include <QVariantMap>
#include <functional>
#include <optional>

class QQmlEngine;
class QDialog;
class QQuickWindow;
class QQuickWidget;
class QWidget;

namespace PresetPrompt {
    enum class Kind { Name, Confirmation };
    void installIcons(QQmlEngine &engine, QWidget &owner);
    QVariantMap layout(const QWidget &owner);
    QQuickWindow *open(QDialog &owner, QQuickWidget &form, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished);
}
