#include "AudioExportView.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <QBuffer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QStyle>

namespace Audio::Internal {
    AudioExportView::AudioExportView(const QUrl &source, const QVariantMap &properties,
                                     QWidget *parent)
        : QQuickWidget(parent) {
        registerScreenControls();
        installEditorQuickIcons(*engine());
        setResizeMode(SizeRootObjectToView);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto initial = appearance();
        initial.insert(properties);
        setInitialProperties(initial);
        setSource(source);
        auto *root = rootObject();
        if (!root)
            qFatal("Could not create the audio export form");
        observeQuickWidgetOrigin(
            *this, *root, [root](QPointF origin) { root->setProperty("rootOrigin", origin); });
        connect(root, &QQuickItem::implicitWidthChanged, this, &QWidget::updateGeometry);
        connect(root, &QQuickItem::implicitHeightChanged, this, &QWidget::updateGeometry);
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &AudioExportView::refreshAppearance);
        refreshAppearance();
        initializeAnimation();
    }

    bool AudioExportView::event(QEvent *event) {
        const auto handled = QQuickWidget::event(event);
        if (rootObject() &&
            (event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange ||
             event->type() == QEvent::PaletteChange ||
             event->type() == QEvent::DevicePixelRatioChange))
            refreshAppearance();
        return handled;
    }

    void AudioExportView::updateAnimation() {
        if (auto *root = rootObject())
            root->setProperty("motionDuration", getEffectiveAnimationTime(250));
    }

    QVariantMap AudioExportView::appearance() {
        auto *owner = window();
        owner->ensurePolished();
        const auto surface = owner->palette().color(owner->backgroundRole());
        setClearColor(surface);
        const auto *theme = ThemeManager::instance();
        QVariantMap colors;
        for (const auto *key : {"surface.panel",
                                "surface.popup",
                                "surface.input",
                                "text.primary",
                                "text.secondary",
                                "icon.primary",
                                "control.fill.default",
                                "control.fill.hover",
                                "control.fill.pressed",
                                "control.fill.disabled",
                                "control.border.default",
                                "control.border.focus",
                                "control.border.checked",
                                "control.foreground.default",
                                "control.foreground.disabled",
                                "selection.fill",
                                "selection.text",
                                "accent.default",
                                "accent.hover",
                                "status.info",
                                "status.warning",
                                "status.error",
                                "tooltip.background",
                                "tooltip.text",
                                "tooltip.border",
                                "border.subtle",
                                "border.strong",
                                "selection.inactiveFill",
                                "selection.textFill",
                                "text.accent",
                                "control.foreground.pressed",
                                "status.warning.surface",
                                "status.warning.border",
                                "status.warning.text",
                                "checkBox.fill.unchecked",
                                "checkBox.fill.uncheckedHover",
                                "checkBox.fill.uncheckedPressed",
                                "control.fill.checked",
                                "control.fill.checkedDisabled",
                                "control.fill.checkedHover",
                                "control.fill.checkedPressed",
                                "control.border.disabled",
                                "switch.trackOff",
                                "switch.trackOn",
                                "switch.thumbOff",
                                "switch.thumbOn"}) {
            const auto token = QString::fromLatin1(key);
            colors.insert(token, theme->semanticColor(token));
        }
        colors.insert(QStringLiteral("surface.window"), surface);
        const auto icon = style()
                              ->standardIcon(QStyle::SP_MessageBoxWarning)
                              .pixmap(QSize(16, 16), devicePixelRatioF());
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        icon.save(&buffer, "PNG");
        return {
            {"colors",      colors                                                                },
            {"controlFont", font()                                                                },
            {"warningIcon", QUrl(QStringLiteral("data:image/png;base64,") +
                                 QString::fromLatin1(bytes.toBase64()))}
        };
    }

    void AudioExportView::refreshAppearance() {
        if (auto *root = rootObject()) {
            const auto values = appearance();
            for (auto it = values.cbegin(); it != values.cend(); ++it)
                root->setProperty(it.key().toLatin1().constData(), it.value());
        }
    }

    QSize AudioExportView::sizeHint() const {
        auto *root = rootObject();
        return root ? QSize(qCeil(root->implicitWidth()), qCeil(root->implicitHeight()))
                    : QQuickWidget::sizeHint();
    }

    QSize AudioExportView::minimumSizeHint() const {
        auto *root = rootObject();
        if (!root)
            return {};
        return {qCeil(root->property("minimumContentWidth").toReal()),
                qCeil(root->property("minimumContentHeight").toReal())};
    }
}
