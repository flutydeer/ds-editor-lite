#include "QuickIconProvider.h"

#include <lite/GUI/Utils/IconUtils.h>

#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QPainter>

#include <cmath>
#include <utility>

namespace {
    class QuickIconProvider final : public QQuickImageProvider {
    public:
        QuickIconProvider() : QQuickImageProvider(Pixmap) {
        }

        QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
            const auto parts = id.split(QLatin1Char('/'));
            const auto mode = parts.value(4);
            const bool point = mode == QLatin1String("point");
            if (parts.size() < 4 || (point ? parts.size() != 7 : parts.size() > 5))
                return {};
            const auto dimensions = parts.at(1).split(QLatin1Char('x'));
            if (dimensions.size() > 2)
                return {};
            const int width = dimensions.front().toInt();
            const int height = dimensions.back().toInt();
            const QColor color = QColor::fromString(QLatin1Char('#') + parts.at(2));
            // Use the scene graph's precision when choosing a cached icon density.
            const qreal dpr = float(parts.at(3).toDouble());
            if (!color.isValid() || width <= 0 || height <= 0 || !std::isfinite(dpr) || dpr <= 0)
                return {};
            const auto path = QStringLiteral(":/svg/icons/%1.svg").arg(parts.front());
            const QSize logical(width, height);
            QPixmap image;
            if (point) {
                bool validX, validY;
                const QPointF phase(parts.at(5).toDouble(&validX), parts.at(6).toDouble(&validY));
                if (!validX || !validY || !std::isfinite(phase.x()) || !std::isfinite(phase.y()) ||
                    std::abs(phase.x()) > 0.5 || std::abs(phase.y()) > 0.5)
                    return {};
                const auto icon = IconUtils::createTintedSvgIcon(path, logical, color, color);
                const auto source = icon.pixmap(logical);
                QImage cell(qCeil(width * dpr) + 2, qCeil(height * dpr) + 2,
                            QImage::Format_ARGB32_Premultiplied);
                cell.setDevicePixelRatio(dpr);
                cell.fill(Qt::transparent);
                QPainter painter(&cell);
                painter.drawPixmap((QPointF(1, 1) + phase) / dpr, source);
                painter.end();
                image = QPixmap::fromImage(std::move(cell));
            } else if (mode == QLatin1String("svg")) {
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
