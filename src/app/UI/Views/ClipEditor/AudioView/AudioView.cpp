#include "AudioView.h"

#include "AudioChannelAxisView.h"
#include "AudioViewRhiWidget.h"
#include "Controller/AudioDecodingController.h"
#include "Global/AppGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/TimelineView.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QWheelEvent>

using namespace ClipEditorGlobal;

AudioView::AudioView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground);

    m_canvas = new AudioViewRhiWidget(this);

    m_timelineView = new TimelineView;
    m_timelineView->setObjectName("audioViewTimelineView");
    m_timelineView->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timelineView->setQuantize(appStatus->pianoRollQuantize);
    m_timelineView->setFixedHeight(timelineViewHeight);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, m_timelineView,
            &TimelineView::setQuantize);

    m_axisView = new AudioChannelAxisView;

    const auto topLeftSpacing = new QWidget();
    topLeftSpacing->setObjectName("audioViewTopLeftSpacing");
    topLeftSpacing->setFixedHeight(timelineViewHeight);
    topLeftSpacing->setFixedWidth(audioChannelAxisWidth);

    m_axisColumn = new QWidget;
    m_axisColumn->setObjectName("audioViewAxisColumn");
    m_axisColumn->setFixedWidth(audioChannelAxisWidth);
    const auto axisLayout = new QVBoxLayout;
    axisLayout->setContentsMargins(0, 0, 0, 0);
    axisLayout->setSpacing(0);
    axisLayout->addWidget(topLeftSpacing);
    axisLayout->addWidget(m_axisView, 1);
    m_axisColumn->setLayout(axisLayout);

    m_lbTip = new QLabel(tr("Select a clip to edit"));
    m_lbTip->setObjectName("lbNullClipTip");
    m_lbTip->setAlignment(Qt::AlignCenter);

    auto *rightLayout = new QVBoxLayout;
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addWidget(m_timelineView);
    rightLayout->addWidget(m_canvas);

    const auto layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_axisColumn);
    layout->addLayout(rightLayout, 1);
    layout->addWidget(m_lbTip, 1);
    setLayout(layout);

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

AudioView::~AudioView() = default;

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
    m_timelineView->setVisible(hasClip);
    m_canvas->setVisible(hasClip);
    m_axisColumn->setVisible(hasClip);
    m_lbTip->setVisible(!hasClip);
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
    if (event->type() == QEvent::LanguageChange)
        m_lbTip->setText(tr("Select a clip to edit"));
}
