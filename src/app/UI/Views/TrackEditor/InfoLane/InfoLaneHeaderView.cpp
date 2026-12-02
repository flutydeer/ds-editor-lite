#include "InfoLaneHeaderView.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <QEvent>

InfoLaneHeaderView::InfoLaneHeaderView(QWidget *parent)
    : QQuickWidget(parent), m_item(new InfoLaneItem(InfoLaneItem::Kind::Header, nullptr,
                                                    InfoLaneItem::ThemeSource::HostProperties)) {
    setFocusPolicy(Qt::NoFocus);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setContent({}, nullptr, m_item);
    m_item->setBackgroundProvider(observeQuickWidgetBackground(
        *this, *m_item, [item = m_item](QPointF origin) { item->setRasterOrigin(origin); }));
    m_item->setLaneFont(font());
    connect(m_item, &QQuickItem::implicitWidthChanged, this, &QWidget::updateGeometry);
    connect(m_item, &QQuickItem::implicitHeightChanged, this, &QWidget::updateGeometry);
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
