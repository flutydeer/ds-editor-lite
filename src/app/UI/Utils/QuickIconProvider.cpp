#include "QuickIconProvider.h"

#include <lite/GUI/Utils/IconUtils.h>

#include <QQmlEngine>
#include <QQuickImageProvider>

namespace {
    class QuickIconProvider final : public QQuickImageProvider {
    public:
        QuickIconProvider() : QQuickImageProvider(Pixmap) {
        }

        QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
            const auto parts = id.split(QLatin1Char('/'));
            if (parts.size() != 4)
                return {};
            const int side = parts.at(1).toInt();
            const QColor color = QColor::fromString(QLatin1Char('#') + parts.at(2));
            // Use the scene graph's precision when choosing a cached icon density.
            const qreal dpr = float(parts.at(3).toDouble());
            if (!color.isValid() || side <= 0 || dpr <= 0)
                return {};
            const auto path = QStringLiteral(":/svg/icons/%1.svg").arg(parts.front());
            const QSize logical(side, side);
            // QIcons built for buttons use the same densities as the other application controls.
            QPixmap image = parts.front() == QLatin1String("chevron_down_16_regular")
                                ? IconUtils::renderTintedSvgPixmap(path, logical, color, dpr)
                                : IconUtils::createTintedSvgIcon(path, logical, color, color)
                                      .pixmap(logical, dpr);
            if (size)
                *size = image.size();
            image.setDevicePixelRatio(1);
            return image;
        }
    };
}

void installEditorQuickIcons(QQmlEngine &engine) {
    if (!engine.imageProvider(QStringLiteral("editor-icons")))
        engine.addImageProvider(QStringLiteral("editor-icons"), new QuickIconProvider);
}
