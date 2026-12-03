#include "PresetPrompt.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QDialogButtonBox>
#include <QEventLoop>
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

    std::optional<QString> ask(QWidget &owner, QQuickWidget &form, Kind kind,
                               const QString &message, const QString &initialText) {
        installIcons(*form.engine(), owner);
        QQmlComponent component(form.engine(), QUrl(QStringLiteral("qrc:/ui/PresetPrompt.qml")));
        const QVariantMap properties{{"controlFont", form.font()},
                                     {"colors", form.rootObject()->property("colors")},
                                     {"metrics", layout(owner)},
                                     {"naming", kind == Kind::Name},
                                     {"message", message}, {"initialText", initialText}};
        std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
        auto *window = qobject_cast<QQuickWindow *>(object.get());
        if (!window)
            qFatal("Cannot construct preset prompt: %s", qPrintable(component.errorString()));
        window->setTransientParent(owner.window()->windowHandle());
        QEventLoop wait;
        QObject::connect(window, &QWindow::visibleChanged, &wait, [&](bool visible) {
            if (!visible)
                wait.quit();
        });
        QObject::connect(&owner, &QObject::destroyed, &wait, &QEventLoop::quit);
        const WindowDialogs::DialogExecution blocked(&owner);
        QMetaObject::invokeMethod(window, "openForOwner");
        if (window->isVisible())
            wait.exec(QEventLoop::DialogExec);
        if (!window->property("accepted").toBool())
            return std::nullopt;
        return window->property("inputText").toString();
    }
}
