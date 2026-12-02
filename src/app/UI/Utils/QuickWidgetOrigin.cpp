#include "QuickWidgetOrigin.h"

#include <QEvent>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWidget>
#include <utility>

namespace {
    class OriginObserver final : public QObject {
    public:
        OriginObserver(QQuickWidget &host, QQuickItem &item, std::function<void(QPointF)> changed)
            : QObject(&item), host(host), changed(std::move(changed)) {
            observeParents();
            updateOrigin();
        }

    private:
        void observeParents() {
            for (const auto &widget : std::as_const(parents)) {
                if (widget)
                    widget->removeEventFilter(this);
            }
            parents.clear();
            for (QWidget *widget = &host; widget; widget = widget->parentWidget()) {
                widget->installEventFilter(this);
                parents.append(widget);
                if (widget->isWindow())
                    break;
            }
        }

        void updateOrigin() {
            const auto point = host.mapTo(host.window(), QPointF());
            const auto scale = host.devicePixelRatioF();
            if (point != origin || scale != dpr) {
                origin = point;
                dpr = scale;
                changed(point);
            }
        }

        bool eventFilter(QObject *, QEvent *event) override {
            switch (event->type()) {
                case QEvent::ParentChange:
                    observeParents();
                    [[fallthrough]];
                case QEvent::Show:
                case QEvent::Move:
                case QEvent::DevicePixelRatioChange:
                    updateOrigin();
                    break;
                default:
                    break;
            }
            return false;
        }

        QQuickWidget &host;
        const std::function<void(QPointF)> changed;
        QList<QPointer<QWidget>> parents;
        QPointF origin;
        qreal dpr = 0;
    };
}

void observeQuickWidgetOrigin(QQuickWidget &host, QQuickItem &item,
                              std::function<void(QPointF)> changed) {
    new OriginObserver(host, item, std::move(changed));
}
