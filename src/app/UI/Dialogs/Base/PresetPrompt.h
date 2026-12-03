#pragma once

#include <QVariantMap>
#include <optional>

class QQmlEngine;
class QQuickWidget;
class QWidget;

namespace PresetPrompt {
    enum class Kind { Name, Confirmation };
    void installIcons(QQmlEngine &engine, QWidget &owner);
    QVariantMap layout(const QWidget &owner);
    std::optional<QString> ask(QWidget &owner, QQuickWidget &form, Kind kind,
                               const QString &message, const QString &initialText = {});
}
