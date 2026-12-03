#pragma once

#include <QPointF>
#include <QImage>
#include <functional>

class QQuickWidget;
class QQuickItem;

// A widget-backed Quick scene starts at zero even when its top-left corner
// lies between physical pixels in the top-level window.
void observeQuickWidgetOrigin(QQuickWidget &host, QQuickItem &item,
                              std::function<void(QPointF)> changed);

// Quick surfaces are composed before ordinary widgets. Call the returned provider
// from GUI-thread polish to capture the styled backdrop at the host's physical size.
std::function<QImage()> observeQuickWidgetBackground(QQuickWidget &host, QQuickItem &item,
                                                     std::function<void(QPointF)> originChanged = {});

void addQuickWidgetBackground(QQuickWidget &host, QQuickItem &content,
                              std::function<void(QPointF)> originChanged = {});

// Supply the widget backdrop only while the item is rendered in that widget.
std::function<QImage()> observeEmbeddedQuickWidgetBackground(
    QQuickWidget &host, QQuickItem &item, std::function<void(QPointF)> originChanged);

// Apply the widget backdrop only while content belongs to its original Quick scene.
QQuickItem *addEmbeddedQuickWidgetBackground(QQuickWidget &host, QQuickItem &content,
                                            std::function<void(QPointF)> widgetOriginChanged = {});

QPointF quickRenderWindowOffset(const QQuickItem &item);
QPointF quickItemWindowOrigin(const QQuickItem &item);
