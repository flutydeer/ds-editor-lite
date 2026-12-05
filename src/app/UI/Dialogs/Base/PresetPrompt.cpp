#include "PresetPrompt.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <QApplication>
#include <QDialogButtonBox>
#include <QMetaProperty>
#include <QTimer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWindow>
#include <QStyleOption>
#include <QVariantMap>
#include <memory>

namespace PresetPrompt {
    namespace {
        class QuestionIcon final : public QQuickImageProvider {
        public:
            QuestionIcon() : QQuickImageProvider(Pixmap) {}

            QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
                const auto *style = QApplication::style();
                const int side = style->pixelMetric(QStyle::PM_MessageBoxIconSize);
                const auto icon = style->standardIcon(QStyle::SP_MessageBoxQuestion);
                const qreal ratio = id.section('/', -1).toDouble();
                auto pixels = icon.pixmap(QSize(side, side), ratio > 0 ? ratio : 1);
                if (size)
                    *size = pixels.size();
                pixels.setDevicePixelRatio(1);
                return pixels;
            }
        };

        QVariantMap layoutMetrics() {
            QStyleOption option;
            option.state = QStyle::State_Window;
            const auto *style = QApplication::style();
            const auto metric = [&](QStyle::PixelMetric key) {
                return style->pixelMetric(key, &option);
            };
            const auto order = style->styleHint(QStyle::SH_DialogButtonLayout, &option);
            return {{"margin", metric(QStyle::PM_LayoutLeftMargin)},
                    {"spacing", qMax(0, metric(QStyle::PM_LayoutVerticalSpacing))},
                    {"iconSide", metric(QStyle::PM_MessageBoxIconSize)},
                    {"reverseButtons", order == QDialogButtonBox::MacLayout ||
                                           order == QDialogButtonBox::GnomeLayout}};
        }
    }

    QQuickWindow *open(QQuickView &owner, QQuickItem &form, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished,
                       const QString &controlPrefix) {
        auto &engine = *owner.engine();
        if (!engine.imageProvider(QStringLiteral("preset-prompt")))
            engine.addImageProvider(QStringLiteral("preset-prompt"), new QuestionIcon);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/PresetPrompt.qml")));
        QVariantMap properties{{"controlFont", form.property("controlFont")},
                               {"colors", form.property("colors")},
                               {"metrics", layoutMetrics()},
                               {"naming", kind == Kind::Name},
                               {"message", message}, {"initialText", initialText}};
        if (!controlPrefix.isEmpty())
            properties.insert(QStringLiteral("controlPrefix"), controlPrefix);
        auto *window =
            qobject_cast<QQuickWindow *>(component.createWithInitialProperties(properties));
        if (!window)
            qFatal("Cannot construct preset prompt: %s", qPrintable(component.errorString()));
        window->QObject::setParent(&owner);
        window->setTransientParent(&owner);
        window->setScreen(owner.screen());
        QObject::connect(&owner, &QWindow::visibleChanged, window, [window](bool visible) {
            if (!visible)
                window->close();
        });
        const auto *formType = form.metaObject();
        for (const auto *name : {"colors", "controlFont"}) {
            const auto property = formType->property(formType->indexOfProperty(name));
            QMetaObject::connect(&form, property.notifySignal(), window,
                                 [&form, property, window] {
                window->setProperty(property.name(), property.read(&form));
            });
        }
        const auto ownerContext = ObjectContext::of(&owner);
        const auto context = ownerContext ? ownerContext : SingletonRegistry::current();
        auto busy = std::make_shared<WindowDialogs::DialogExecution>(&owner);
        auto closed = [window, &owner, context, finished = std::move(finished),
                       busy = std::move(busy)](bool visible) mutable {
            if (visible || !finished)
                return;
            std::optional<QString> answer;
            if (window->property("accepted").toBool())
                answer = window->property("inputText").toString();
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
        QTimer::singleShot(0, window, [&owner, window] {
            if (owner.isVisible())
                QMetaObject::invokeMethod(window, "openForOwner");
            else
                window->deleteLater();
        });
        return window;
    }
}
