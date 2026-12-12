#pragma once

#include <QString>
#include <functional>
#include <optional>

class QQuickView;
class QQuickWindow;

namespace PresetPrompt {
    enum class Kind { Name, Confirmation };
    QQuickWindow *open(QQuickView &owner, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished,
                       const QString &controlPrefix = {});
}
