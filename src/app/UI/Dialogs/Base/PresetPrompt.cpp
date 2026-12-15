#include "PresetPrompt.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <QTimer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickView>
#include <QQuickWindow>
#include <QVariantMap>
#include <memory>

namespace PresetPrompt {
    QQuickWindow *open(QQuickView &owner, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished,
                       const QString &controlPrefix) {
        auto &engine = *owner.engine();
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/PresetPrompt.qml")));
        auto *session = new PromptSession(&owner);
        QVariantMap properties{{"session", QVariant::fromValue(session)},
                               {"naming", kind == Kind::Name},
                               {"message", message}, {"initialText", initialText}};
        if (!controlPrefix.isEmpty())
            properties.insert(QStringLiteral("controlPrefix"), controlPrefix);
        auto *window =
            qobject_cast<QQuickWindow *>(component.createWithInitialProperties(properties));
        if (!window)
            qFatal("Cannot construct preset prompt: %s", qPrintable(component.errorString()));
        window->QObject::setParent(&owner);
        session->setParent(window);
        window->setTransientParent(&owner);
        window->setScreen(owner.screen());
        QObject::connect(&owner, &QWindow::visibleChanged, window, [window](bool visible) {
            if (!visible)
                window->close();
        });
        const auto ownerContext = ObjectContext::of(&owner);
        const auto context = ownerContext ? ownerContext : SingletonRegistry::current();
        auto busy = std::make_shared<WindowDialogs::DialogExecution>(&owner);
        auto closed = [window, session, &owner, context, finished = std::move(finished),
                       busy = std::move(busy)](bool visible) mutable {
            if (visible || !finished)
                return;
            const auto answer = session->answer;
            window->deleteLater();
            QTimer::singleShot(0, &owner, [&owner, context, answer, busy = std::move(busy),
                                            finish = std::move(finished)] {
                const SingletonRegistry::Scope scope(context);
                if (owner.isVisible())
                    finish(answer);
            });
        };
        QObject::connect(window, &QWindow::visibleChanged, &owner, std::move(closed));
        // Let the initiating Quick pointer event release its grab before activating the prompt.
        QTimer::singleShot(0, window, [&owner, window, session] {
            if (owner.isVisible())
                emit session->openRequested();
            else
                window->deleteLater();
        });
        return window;
    }
}
