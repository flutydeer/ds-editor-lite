#include "QuickWidgetOrigin.h"

#include <QEvent>
#include <QGuiApplication>
#include <QPainter>
#include <QPointer>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QQuickRenderControl>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QStyle>
#include <QStyleOption>
#include <lite/GUI/Theme/ThemeManager.h>
#include <limits>
#include <utility>

namespace {
    class OriginObserver final : public QObject {
    public:
        OriginObserver(QQuickWidget &host, QQuickItem &item, std::function<void(QPointF)> changed,
                       bool renderBackground = false)
            : QObject(&item), host(host), item(item), changed(std::move(changed)),
              renderBackground(renderBackground) {
            observeParents();
            updateOrigin();
            if (renderBackground)
                host.setClearColor(panelColor());
        }

        QImage background() {
            const auto pixels = host.size() * host.devicePixelRatioF();
            if (pixels.isEmpty())
                return {};
            if (!dirty && backdrop.size() == pixels &&
                backdrop.devicePixelRatio() == host.devicePixelRatioF())
                return backdrop;
            dirty = false;
            if (pixels != backdrop.size())
                backdrop = QImage(pixels, QImage::Format_RGB32);
            backdrop.setDevicePixelRatio(host.devicePixelRatioF());
            backdrop.fill(panelColor());
            QPainter painter(&backdrop);
            const auto physical = host.mapTo(host.window(), QPointF()) * host.devicePixelRatioF();
            painter.translate((physical - QPointF(physical.toPoint())) / host.devicePixelRatioF());
            for (auto it = parents.crbegin(); it != parents.crend(); ++it) {
                const QWidget *widget = it->data();
                if (!widget ||
                    (widget != &host && !widget->testAttribute(Qt::WA_StyledBackground) &&
                     !widget->autoFillBackground() && widget->styleSheet().isEmpty()))
                    continue;
                painter.save();
                painter.translate(-host.mapTo(widget, QPointF()));
                if (widget->autoFillBackground())
                    painter.fillRect(widget->rect(),
                                     widget->palette().brush(widget->backgroundRole()));
                QStyleOption option;
                option.initFrom(widget);
                widget->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, widget);
                painter.restore();
            }
            painter.end();
            return backdrop;
        }

    private:
        QColor panelColor() const {
            const auto *theme = ThemeManager::instance();
            const auto panel = theme ? theme->semanticColor(QStringLiteral("surface.panel")) : QColor{};
            if (panel.isValid() && panel.alpha() == 255)
                return panel;
            auto base = QGuiApplication::palette().color(QPalette::Window);
            base.setAlpha(255);
            if (!panel.isValid())
                return base;
            QImage pixel(1, 1, QImage::Format_RGB32);
            pixel.fill(base);
            QPainter painter(&pixel);
            const auto window = theme->semanticColor(QStringLiteral("surface.window"));
            if (window.isValid())
                painter.fillRect(pixel.rect(), window);
            painter.fillRect(pixel.rect(), panel);
            painter.end();
            return pixel.pixelColor(0, 0);
        }

        void invalidateBackground() {
            if (renderBackground) {
                dirty = true;
                item.polish();
                item.update();
            }
        }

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
            observeWindow();
        }

        void observeWindow() {
            auto *handle = host.window()->windowHandle();
            if (handle == topLevel)
                return;
            if (topLevel)
                topLevel->removeEventFilter(this);
            topLevel = handle;
            if (topLevel)
                topLevel->installEventFilter(this);
        }

        void updateOrigin() {
            const auto point = host.mapTo(host.window(), QPointF());
            // Accessibility uses the render window's screen position. Moving a
            // dialog moves its children without sending them their own move event.
            if (host.isVisible() && host.quickWindow()) {
                const auto global = host.mapToGlobal(QPoint());
                if (host.quickWindow()->position() != global)
                    host.quickWindow()->setPosition(global);
            }
            const auto scale = host.devicePixelRatioF();
            if (point != origin || scale != dpr) {
                origin = point;
                dpr = scale;
                if (changed)
                    changed(point);
            }
        }

        bool eventFilter(QObject *watched, QEvent *event) override {
            if (watched == topLevel) {
                // Window managers may reposition a modal frame after QWidget::showEvent.
                if (!originUpdatePending && (event->type() == QEvent::Expose ||
                                             event->type() == QEvent::Move)) {
                    originUpdatePending = true;
                    QMetaObject::invokeMethod(this, [this] {
                        originUpdatePending = false;
                        updateOrigin();
                    }, Qt::QueuedConnection);
                }
                return false;
            }
            switch (event->type()) {
                case QEvent::ParentChange:
                    observeParents();
                    [[fallthrough]];
                case QEvent::Show:
                case QEvent::WinIdChange:
                    observeWindow();
                    [[fallthrough]];
                case QEvent::Move:
                case QEvent::DevicePixelRatioChange:
                    updateOrigin();
                    invalidateBackground();
                    break;
                case QEvent::Resize:
                case QEvent::PaletteChange:
                case QEvent::StyleChange:
                case QEvent::EnabledChange:
                case QEvent::Enter:
                case QEvent::Leave:
                case QEvent::Polish:
                case QEvent::DynamicPropertyChange:
                    invalidateBackground();
                    break;
                default:
                    break;
            }
            return false;
        }

        QQuickWidget &host;
        QQuickItem &item;
        const std::function<void(QPointF)> changed;
        QList<QPointer<QWidget>> parents;
        QPointer<QWindow> topLevel;
        bool originUpdatePending = false;
        QPointF origin;
        qreal dpr = 0;
        const bool renderBackground;
        bool dirty = true;
        QImage backdrop;
    };

    class WidgetBackground final : public QQuickPaintedItem {
    public:
        WidgetBackground(QQuickWidget &host, QQuickItem &content,
                         std::function<void(QPointF)> originChanged)
            : QQuickPaintedItem(&content) {
            // Quick Controls put their own backgrounds below the content item.
            setZ(std::numeric_limits<qreal>::lowest());
            setOpaquePainting(true);
            const auto resize = [this, &content] { setSize(content.size()); };
            connect(&content, &QQuickItem::widthChanged, this, resize);
            connect(&content, &QQuickItem::heightChanged, this, resize);
            resize();
            snapshot = observeQuickWidgetBackground(host, *this, std::move(originChanged));
            polish();
        }

        void updatePolish() override {
            background = snapshot();
            QQuickPaintedItem::updatePolish();
        }

        void paint(QPainter *painter) override {
            painter->drawImage(boundingRect(), background);
        }

    private:
        std::function<QImage()> snapshot;
        QImage background;
    };
}

void observeQuickWidgetOrigin(QQuickWidget &host, QQuickItem &item,
                              std::function<void(QPointF)> changed) {
    new OriginObserver(host, item, std::move(changed));
}

std::function<QImage()> observeQuickWidgetBackground(QQuickWidget &host, QQuickItem &item,
                                                     std::function<void(QPointF)> originChanged) {
    auto *observer = new OriginObserver(host, item, std::move(originChanged), true);
    return [observer] { return observer->background(); };
}

void addQuickWidgetBackground(QQuickWidget &host, QQuickItem &content,
                              std::function<void(QPointF)> originChanged) {
    new WidgetBackground(host, content, std::move(originChanged));
}

QQuickItem *addEmbeddedQuickWidgetBackground(QQuickWidget &host, QQuickItem &content,
                                            std::function<void(QPointF)> widgetOriginChanged) {
    const auto embedded = [&host, &content] {
        return content.window() && content.window() == host.quickWindow();
    };
    auto *backdrop = new WidgetBackground(host, content, [embedded, widgetOriginChanged](QPointF origin) {
        if (embedded() && widgetOriginChanged)
            widgetOriginChanged(origin);
    });
    backdrop->setVisible(embedded());
    QObject::connect(&content, &QQuickItem::windowChanged, backdrop,
                     [backdrop, &host, embedded, widgetOriginChanged] {
        const bool inWidget = embedded();
        backdrop->setVisible(inWidget);
        if (!inWidget)
            return;
        if (widgetOriginChanged)
            widgetOriginChanged(host.mapTo(host.window(), QPointF()));
        backdrop->polish();
        backdrop->update();
    });
    return backdrop;
}

QPointF quickRenderWindowOffset(const QQuickItem &item) {
    QPoint offset;
    if (auto *scene = item.window())
        QQuickRenderControl::renderWindowFor(scene, &offset);
    return offset;
}

std::function<QImage()>
    observeEmbeddedQuickWidgetBackground(QQuickWidget &host, QQuickItem &item,
                                         std::function<void(QPointF)> originChanged) {
    const auto embedded = [&host, &item] { return item.window() == host.quickWindow(); };
    const auto backdrop =
        observeQuickWidgetBackground(host, item, [embedded, originChanged](QPointF origin) {
            if (embedded())
                originChanged(origin);
        });
    QObject::connect(&item, &QQuickItem::windowChanged, &item,
                     [&host, &item, embedded, originChanged] {
                         originChanged(embedded() ? host.mapTo(host.window(), QPointF())
                                                  : quickRenderWindowOffset(item));
                         item.polish();
                         item.update();
                     });
    return [embedded, backdrop] { return embedded() ? backdrop() : QImage(); };
}

QPointF quickItemWindowOrigin(const QQuickItem &item) {
    return item.mapToScene(QPointF()) + quickRenderWindowOffset(item);
}
