#include "AudioView.h"

#include "AudioChannelAxisView.h"
#include "AudioViewRhiWidget.h"
#include "Controller/AudioDecodingController.h"
#include "Global/AppGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/TimelineView.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/QuickWidgetOrigin.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

using namespace ClipEditorGlobal;

AudioView::AudioView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground);

    m_canvas = new AudioViewRhiWidget(this);

    m_timelineView = new TimelineView(this, true);
    m_timelineView->setObjectName("audioViewTimelineView");
    m_timelineView->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timelineView->setQuantize(appStatus->pianoRollQuantize);
    m_timelineView->setFixedHeight(timelineViewHeight);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, m_timelineView,
            &TimelineView::setQuantize);

    m_axisView = new AudioChannelAxisView(this);

    connect(m_timelineView, &TimelineView::wheelHorScale, this, &AudioView::onWheelHorScale);
    // A decode finishing writes audioInfo without touching the clip's own signals, so the load
    // state has to come from the controller that owns it
    connect(audioDecodingController, &AudioDecodingController::loadStateChanged, this,
            [this](const int clipId, const AppGlobal::AudioClipLoadState) {
                if (m_clip && m_clip->id() == clipId)
                    refreshContent();
            });
    connectCanvas();
    updateContentVisibility();
}

AudioView::~AudioView() {
    disconnect(m_slotDestroyed);
}

void AudioView::createStandaloneLayout() {
    m_axisColumn = new QWidget(this);
    m_axisColumn->setObjectName("audioViewAxisColumn");
    m_axisColumn->setFixedWidth(audioChannelAxisWidth);
    auto *topLeftSpacing = new QWidget(m_axisColumn);
    topLeftSpacing->setObjectName("audioViewTopLeftSpacing");
    topLeftSpacing->setFixedHeight(timelineViewHeight);
    topLeftSpacing->setFixedWidth(audioChannelAxisWidth);
    auto *axisLayout = new QVBoxLayout(m_axisColumn);
    axisLayout->setContentsMargins(0, 0, 0, 0);
    axisLayout->setSpacing(0);
    axisLayout->addWidget(topLeftSpacing);
    axisLayout->addWidget(m_axisView, 1);

    m_lbTip = new QLabel(tr("Select a clip to edit"), this);
    m_lbTip->setObjectName("lbNullClipTip");
    m_lbTip->setAlignment(Qt::AlignCenter);

    auto *rightLayout = new QVBoxLayout;
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addWidget(m_timelineView);
    rightLayout->addWidget(m_canvas);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_axisColumn);
    layout->addLayout(rightLayout, 1);
    layout->addWidget(m_lbTip, 1);
}

void AudioView::showEvent(QShowEvent *event) {
    if (!m_quickSlot && !layout()) {
        createStandaloneLayout();
        updateContentVisibility();
    }
    QWidget::showEvent(event);
}

void AudioView::attachQuickPresentation(QQuickItem *slot) {
    if (!m_quickContent && !slot)
        return;
    if (!m_quickContent) {
        registerScreenControls();
        QQmlComponent component(m_canvas->engine(), QUrl(QStringLiteral("qrc:/ui/AudioEditorPane.qml")));
        m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
            {{"axisWidth", audioChannelAxisWidth}, {"rulerHeight", timelineViewHeight}}));
        if (!m_quickContent)
            qFatal("%s", qPrintable(component.errorString()));
        m_quickContent->setParent(this);
        connect(m_quickContent, &QQuickItem::windowChanged, this, [this] {
            m_quickContent->setProperty("sceneOrigin", quickRenderWindowOffset(*m_quickContent));
        });
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &AudioView::updateQuickAppearance);
        updateQuickAppearance();
    }
    disconnect(m_slotDestroyed);
    m_quickSlot = slot;
    m_quickContent->setParentItem(slot);
    const auto pane = [this, slot](const char *name) {
        return slot ? m_quickContent->property(name).value<QQuickItem *>() : nullptr;
    };
    m_timelineView->attachQuickPresentation(pane("timelineSlot"));
    m_axisView->attachQuickPresentation(pane("axisSlot"));
    m_canvas->attachQuickPresentation(pane("canvasSlot"));
    if (slot)
        m_slotDestroyed = connect(slot, &QObject::destroyed, this,
                                  [this] { attachQuickPresentation(nullptr); });
    else if (isVisible() && !layout())
        createStandaloneLayout();
    updateContentVisibility();
}

void AudioView::updateQuickAppearance() const {
    if (!m_quickContent)
        return;
    const auto *theme = ThemeManager::instance();
    m_quickContent->setProperty("panelColor",
                                theme->semanticColor(QStringLiteral("surface.panel")));
    m_quickContent->setProperty(
        "hintColor", theme->semanticColor(QStringLiteral("control.foreground.disabled")));
    m_quickContent->setProperty("hintText", tr("Select a clip to edit"));
    m_quickContent->setProperty("hintFont", font());
}

void AudioView::connectCanvas() {
    connect(m_canvas, &AudioViewRhiWidget::timeRangeChanged, m_timelineView,
            &TimelineView::setTimeRange);
    connect(m_canvas, &AudioViewRhiWidget::scaleChanged, this, &AudioView::scaleChanged);
    connect(m_canvas, &AudioViewRhiWidget::horizontalBarValueChanged, this,
            &AudioView::horizontalBarValueChanged);
    m_timelineView->setTimeRange(m_canvas->startTick(), m_canvas->endTick());
}

void AudioView::setDataContext(AudioClip *clip) {
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    m_clip = clip;
    if (m_clip) {
        connect(m_clip, &Clip::propertyChanged, this, &AudioView::refreshContent);
        connect(m_clip, &AudioClip::pathChanged, this, &AudioView::refreshContent);
        connect(m_clip, &AudioClip::sourceChanged, this, &AudioView::refreshContent);
        connect(m_clip, &AudioClip::pathStatusChanged, this,
                [this](AudioClip::PathStatus) { refreshContent(); });
    }
    applyContent();
    updateContentVisibility();
}

void AudioView::refreshContent() {
    applyContent();
}

AudioViewContent AudioView::buildContent() const {
    AudioViewContent content;
    if (!m_clip)
        return content;
    content.clipId = m_clip->id();
    content.start = m_clip->start();
    content.clipStart = m_clip->clipStart();
    content.clipLen = m_clip->clipLen();
    content.length = m_clip->length();
    content.path = m_clip->path();
    content.audioInfo = m_clip->audioInfo();
    content.timeline = appModel->timeline();
    content.loadState = audioDecodingController->loadState(m_clip);
    content.trackColorIndex = m_trackColorIndex;
    return content;
}

void AudioView::setTrackColorIndex(const int index) {
    if (m_trackColorIndex == index)
        return;
    m_trackColorIndex = index;
    applyContent();
}

void AudioView::applyContent() {
    const auto content = buildContent();
    m_axisView->setChannelCount(content.isValid() ? content.channels() : 1);
    m_canvas->setContent(content);
}

void AudioView::updateContentVisibility() const {
    const auto hasClip = m_clip != nullptr;
    if (m_quickContent)
        m_quickContent->setProperty("hasClip", hasClip);
    const bool standalone = layout() && !m_quickSlot;
    m_timelineView->setVisible(hasClip && standalone);
    m_canvas->setVisible(hasClip && standalone);
    m_axisView->setVisible(hasClip && standalone);
    if (m_axisColumn) {
        m_axisColumn->setVisible(hasClip && standalone);
        m_lbTip->setVisible(!hasClip && standalone);
    }
}

PianoRollViewState AudioView::viewState() const {
    const auto center = m_canvas->viewCenterTick();
    // The audio view has no pitch axis and no vertical zoom, so the vertical half
    // of the state is a constant and the edit mode is never anything but Select
    return {center, 60.0, scaleX(), 1.0, Select};
}

bool AudioView::centerAt(const double tick) const {
    return m_canvas->centerAt(tick);
}

bool AudioView::setTimeViewport(const double centerTick, const double horizontalScale) const {
    return m_canvas->setTimeViewport(centerTick, horizontalScale);
}

double AudioView::scaleX() const {
    return m_canvas->scaleX();
}

int AudioView::horizontalBarValue() const {
    return m_canvas->horizontalBarValue();
}

void AudioView::onWheelHorScale(QWheelEvent *event) const {
    m_canvas->onWheelHorScale(event);
}

void AudioView::onWheelHorScroll(QWheelEvent *event) const {
    m_canvas->onWheelHorScroll(event);
}

void AudioView::setHorizontalBarValue(const int value) const {
    m_canvas->setHorizontalBarValue(value);
}

void AudioView::setPlaybackPosition(const double tick) const {
    m_canvas->setPlaybackPosition(tick);
}

void AudioView::setLastPlaybackPosition(const double tick) const {
    m_canvas->setLastPlaybackPosition(tick);
}

void AudioView::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange && m_lbTip)
        m_lbTip->setText(tr("Select a clip to edit"));
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange)
        updateQuickAppearance();
}
