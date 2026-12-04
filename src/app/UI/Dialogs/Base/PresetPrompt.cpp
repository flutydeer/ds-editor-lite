#include "PresetPrompt.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <QDialogButtonBox>
#include <QMetaProperty>
#include <QTimer>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QStyleOption>
#include <memory>

namespace PresetPrompt {
    namespace {
        class QuestionIcon final : public QQuickImageProvider {
        public:
            explicit QuestionIcon(QWidget &owner)
                : QQuickImageProvider(Pixmap), m_owner(&owner) {}

            QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
                if (!m_owner)
                    return {};
                const auto *style = m_owner->style();
                const int side = style->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, m_owner);
                const auto icon = style->standardIcon(QStyle::SP_MessageBoxQuestion, nullptr, m_owner);
                const qreal ratio = id.section('/', -1).toDouble();
                auto pixels = icon.pixmap(QSize(side, side), ratio > 0 ? ratio : 1);
                if (size)
                    *size = pixels.size();
                pixels.setDevicePixelRatio(1);
                return pixels;
            }
        private:
            QPointer<QWidget> m_owner;
        };
    }

    void installIcons(QQmlEngine &engine, QWidget &owner) {
        if (!engine.imageProvider(QStringLiteral("preset-prompt")))
            engine.addImageProvider(QStringLiteral("preset-prompt"), new QuestionIcon(owner));
    }

    QVariantMap layout(const QWidget &owner) {
        QStyleOption option;
        option.initFrom(&owner);
        const auto metric = [&](QStyle::PixelMetric key) {
            return owner.style()->pixelMetric(key, &option, &owner);
        };
        const auto order = owner.style()->styleHint(QStyle::SH_DialogButtonLayout, &option, &owner);
        return {{"margin", metric(QStyle::PM_LayoutLeftMargin)},
                {"spacing", qMax(0, metric(QStyle::PM_LayoutVerticalSpacing))},
                {"iconSide", metric(QStyle::PM_MessageBoxIconSize)},
                {"reverseButtons", order == QDialogButtonBox::MacLayout || order == QDialogButtonBox::GnomeLayout}};
    }

    QQuickWindow *open(QDialog &owner, QQuickWidget &form, Kind kind, const QString &message,
                       const QString &initialText,
                       std::function<void(std::optional<QString>)> finished) {
        installIcons(*form.engine(), owner);
        QQmlComponent component(form.engine(), QUrl(QStringLiteral("qrc:/ui/PresetPrompt.qml")));
        auto *formRoot = form.rootObject();
        const auto *formType = formRoot->metaObject();
        const auto formColors = formType->property(formType->indexOfProperty("colors"));
        const QVariantMap properties{{"controlFont", form.font()},
                                     {"colors", formColors.read(formRoot)},
                                     {"metrics", layout(owner)},
                                     {"naming", kind == Kind::Name},
                                     {"message", message}, {"initialText", initialText}};
        auto *window =
            qobject_cast<QQuickWindow *>(component.createWithInitialProperties(properties));
        if (!window)
            qFatal("Cannot construct preset prompt: %s", qPrintable(component.errorString()));
        window->QObject::setParent(&owner);
        window->setTransientParent(owner.windowHandle());
        QObject::connect(&owner, &QDialog::finished, window, &QWindow::close);
        QMetaObject::connect(formRoot, formColors.notifySignal(), window,
                             [formRoot, formColors, window] {
            window->setProperty("colors", formColors.read(formRoot));
        });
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
