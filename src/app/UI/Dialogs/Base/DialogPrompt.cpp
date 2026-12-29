#include "DialogPrompt.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/Support/ObjectContext.h>
#include <QTimer>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickView>
#include <QQuickWindow>
#include <QVariantMap>
#include <memory>

namespace DialogPrompt {
    QQuickWindow *open(QQuickWindow &owner, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished,
                       const QString &controlPrefix) {
        auto *view = qobject_cast<QQuickView *>(&owner);
        auto *engine = view ? view->engine() : &sharedEditorQmlEngine();
        QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/DialogPrompt.qml")));
        auto *session = new PromptSession(&owner);
        QVariantMap properties{{"session", QVariant::fromValue(session)},
                               {"asksForText", kind == Kind::TextInput},
                               {"message", message}, {"initialText", initialText}};
        if (!controlPrefix.isEmpty())
            properties.insert(QStringLiteral("controlPrefix"), controlPrefix);
        auto *object = component.createWithInitialProperties(properties);
        auto *window = qobject_cast<QQuickWindow *>(object);
        if (!window) {
            qWarning() << "Cannot construct dialog prompt" << component.errorString();
            delete object;
            delete session;
            Toast::show(QCoreApplication::translate("DialogPrompt", "Could not open the prompt."));
            QTimer::singleShot(0, &owner, [finish = std::move(finished)] {
                if (finish)
                    finish(std::nullopt);
            });
            return nullptr;
        }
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
                if (!owner.isVisible())
                    return;
                const auto *focus = QGuiApplication::focusWindow();
                if (!focus || !focus->isVisible())
                    owner.requestActivate();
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
