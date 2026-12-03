#include "AudioChannelAxisView.h"

#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <QEvent>

AudioChannelAxisView::AudioChannelAxisView(QWidget *parent)
    : QQuickWidget(parent),
      m_item(new AudioChannelAxisItem(nullptr, AudioChannelAxisItem::ThemeSource::HostProperties)) {
    setObjectName(QStringLiteral("audioChannelAxisView"));
    setFixedWidth(ClipEditorGlobal::audioChannelAxisWidth);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setFocusPolicy(Qt::NoFocus);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_item->setAxisFont(font());
    m_presentation = new QuickWidgetPresentation(*this, *m_item);
    m_item->setHostBackground(observeEmbeddedQuickWidgetBackground(
        *this, *m_item, [item = m_item](QPointF offset) { item->setHostOrigin(offset); }));
}

void AudioChannelAxisView::attachQuickPresentation(QQuickItem *slot) {
    m_presentation->attach(slot);
}

void AudioChannelAxisView::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange)
        m_item->setAxisFont(font());
}

void AudioChannelAxisView::setChannelCount(int count) {
    m_item->setChannelCount(count);
}

int AudioChannelAxisView::channelCount() const {
    return m_item->channelCount();
}

QColor AudioChannelAxisView::tickColor() const {
    return m_item->tickColor();
}

void AudioChannelAxisView::setTickColor(const QColor &color) {
    m_item->setTickColor(color);
}

QColor AudioChannelAxisView::labelColor() const {
    return m_item->labelColor();
}

void AudioChannelAxisView::setLabelColor(const QColor &color) {
    m_item->setLabelColor(color);
}

QColor AudioChannelAxisView::infiniteLabelColor() const {
    return m_item->infiniteLabelColor();
}

void AudioChannelAxisView::setInfiniteLabelColor(const QColor &color) {
    m_item->setInfiniteLabelColor(color);
}

QColor AudioChannelAxisView::separatorColor() const {
    return m_item->separatorColor();
}

void AudioChannelAxisView::setSeparatorColor(const QColor &color) {
    m_item->setSeparatorColor(color);
}

QColor AudioChannelAxisView::channelTagColor() const {
    return m_item->channelTagColor();
}

void AudioChannelAxisView::setChannelTagColor(const QColor &color) {
    m_item->setChannelTagColor(color);
}

QColor AudioChannelAxisView::laneBackgroundColor() const {
    return m_item->laneBackgroundColor();
}

void AudioChannelAxisView::setLaneBackgroundColor(const QColor &color) {
    m_item->setLaneBackgroundColor(color);
}
