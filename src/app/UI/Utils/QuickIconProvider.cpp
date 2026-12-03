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
            if (parts.size() < 4 || parts.size() > 5)
                return {};
            const auto dimensions = parts.at(1).split(QLatin1Char('x'));
            if (dimensions.size() > 2)
                return {};
            const int width = dimensions.front().toInt();
            const int height = dimensions.back().toInt();
            const QColor color = QColor::fromString(QLatin1Char('#') + parts.at(2));
            // Use the scene graph's precision when choosing a cached icon density.
            const qreal dpr = float(parts.at(3).toDouble());
            if (!color.isValid() || width <= 0 || height <= 0 || dpr <= 0)
                return {};
            const auto path = QStringLiteral(":/svg/icons/%1.svg").arg(parts.front());
            const QSize logical(width, height);
            const auto mode = parts.value(4);
            QPixmap image;
            if (mode == QLatin1String("svg")) {
                image = IconUtils::renderTintedSvgPixmap(path, logical, color, dpr);
            } else {
                auto icon = IconUtils::createTintedSvgIcon(path, logical, color, color);
                if (mode == QLatin1String("label"))
                    icon = QIcon(icon.pixmap(logical));
                image = icon.pixmap(logical, dpr);
            }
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
