#pragma once

#include <QString>
#include <functional>
#include <optional>

class QQuickItem;
class QQuickView;
class QQuickWindow;

namespace PresetPrompt {
    enum class Kind { Name, Confirmation };
    QQuickWindow *open(QQuickView &owner, QQuickItem &form, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished,
                       const QString &controlPrefix = {});
}
