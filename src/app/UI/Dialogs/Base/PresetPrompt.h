#pragma once

#include <QString>
#include <QObject>
#include <functional>
#include <optional>

class QQuickView;
class QQuickWindow;

namespace PresetPrompt {
    class PromptSession final : public QObject {
        Q_OBJECT
    public:
        using QObject::QObject;
        Q_INVOKABLE void confirm(const QString &text) { answer = text; }
        std::optional<QString> answer;

    signals:
        void openRequested();
    };

    enum class Kind { Name, Confirmation };
    QQuickWindow *open(QQuickView &owner, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished,
                       const QString &controlPrefix = {});
}
