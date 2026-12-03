#include "InfoLaneHeaderView.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"
#include <QEvent>

InfoLaneHeaderView::InfoLaneHeaderView(QWidget *parent, bool detachable)
    : QQuickWidget(parent), m_item(new InfoLaneItem(InfoLaneItem::Kind::Header, nullptr,
                                                    InfoLaneItem::ThemeSource::HostProperties)) {
    setFocusPolicy(Qt::NoFocus);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    if (detachable)
        m_presentation = new QuickWidgetPresentation(*this, *m_item);
    else
        setContent({}, nullptr, m_item);
    m_widgetBackground = observeQuickWidgetBackground(*this, *m_item, [this](QPointF origin) {
        if (!m_presentation || !m_presentation->isExternal())
            m_item->setRasterOrigin(origin);
    });
    m_item->setBackgroundProvider(m_widgetBackground);
    m_item->setLaneFont(font());
    connect(m_item, &QQuickItem::implicitWidthChanged, this, &QWidget::updateGeometry);
    connect(m_item, &QQuickItem::implicitHeightChanged, this, &QWidget::updateGeometry);
}

void InfoLaneHeaderView::attachQuickPresentation(QQuickItem *slot) {
    if (!m_presentation)
        return;
    m_presentation->attach(slot);
    m_item->setRasterOrigin(slot ? QPointF() : mapTo(window(), QPointF()));
    m_item->setBackgroundProvider(slot ? std::function<QImage()>() : m_widgetBackground);
}

bool InfoLaneHeaderView::event(QEvent *event) {
    const auto handled = QQuickWidget::event(event);
    if (event->type() == QEvent::FontChange)
        m_item->setLaneFont(font());
    return handled;
}

void InfoLaneHeaderView::setTitle(const QString &title) {
    setAccessibleName(title);
    m_item->setTitle(title);
}

void InfoLaneHeaderView::setTitleMargins(int left, int right) {
    m_item->setTitleMargins(left, right);
}

QSize InfoLaneHeaderView::sizeHint() const {
    return QSizeF(m_item->implicitWidth(), m_item->implicitHeight()).toSize();
}

QSize InfoLaneHeaderView::minimumSizeHint() const {
    return sizeHint();
}
