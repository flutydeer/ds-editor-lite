#include "AudioView.h"

#include "AudioChannelAxisItem.h"
#include "AudioCanvasItem.h"
#include "../QuickSlotLayout.h"
#include "Controller/AudioDecodingController.h"
#include "Global/AppGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/EditorCanvasDiagnostics.h"
#include "UI/Views/Common/TimelineItem.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QWheelEvent>

using namespace ClipEditorGlobal;

AudioView::AudioView(QObject *parent)
    : QObject(parent), m_canvas(new AudioCanvasItem), m_timelineView(new TimelineItem),
      m_axisView(new AudioChannelAxisItem) {
    setObjectName(QStringLiteral("AudioView"));
    m_canvas->setParent(this);
    m_timelineView->setParent(this);
    m_axisView->setParent(this);
    bindEditorCanvasDiagnostics(*m_canvas, QStringLiteral("AudioViewRhi"));
    m_canvas->setPresentationEnabled(false);
    m_timelineView->setObjectName(QStringLiteral("audioViewTimelineView"));
    m_timelineView->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timelineView->setQuantize(appStatus->pianoRollQuantize);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, m_timelineView,
            &TimelineItem::setQuantize);

    registerScreenControls();
    auto &engine = sharedEditorQmlEngine();
    QQmlComponent component(&engine,
                            QUrl(QStringLiteral("qrc:/ui/AudioEditorPane.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"controller", QVariant::fromValue(this)},
         {"axisWidth", audioChannelAxisWidth}, {"rulerHeight", timelineViewHeight}}));
    if (!m_quickContent)
        qFatal("%s", qPrintable(component.errorString()));
    if (!m_timelinePane || !m_axisPane || !m_canvasPane)
        qFatal("Incomplete audio editor panes");
    m_quickContent->setParent(this);
    connect(m_quickContent, &QQuickItem::windowChanged, this, [this] {
        m_canvas->setPresentationEnabled(m_quickContent->window() != nullptr);
    });
    const auto updateFont = [this] { m_axisView->setAxisFont(QGuiApplication::font()); };
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, updateFont);
    updateFont();

    connect(m_timelineView, &TimelineItem::wheelHorScale, this, &AudioView::onWheelHorScale);
    // A decode finishing writes audioInfo without touching the clip's own signals, so the load
    // state has to come from the controller that owns it
    connect(audioDecodingController, &AudioDecodingController::loadStateChanged, this,
            [this](const int clipId, const AppGlobal::AudioClipLoadState) {
                if (m_clip && m_clip->id() == clipId)
                    refreshContent();
            });
    connectCanvas();
}

AudioView::~AudioView() {
    disconnect(m_quickContent, nullptr, this, nullptr);
    delete m_quickContent;
}

void AudioView::registerPanes(QQuickItem *timeline, QQuickItem *axis, QQuickItem *canvas) {
    m_timelinePane = timeline;
    m_axisPane = axis;
    m_canvasPane = canvas;
}

void AudioView::attachQuickPresentation(QQuickItem *slot) {
    m_quickContent->setParentItem(slot);
    if (!slot || m_canvas->parentItem())
        return;
    // The first nonempty canvas width sets the zoom. Let the axis anchors settle first.
    fillQuickSlot(*m_timelineView, *m_timelinePane);
    fillQuickSlot(*m_axisView, *m_axisPane);
    fillQuickSlot(*m_canvas, *m_canvasPane);
}

void AudioView::connectCanvas() {
    connect(m_canvas, &AudioCanvasItem::timeRangeChanged, m_timelineView,
            &TimelineItem::setTimeRange);
    connect(m_canvas, &AudioCanvasItem::scaleChanged, this, &AudioView::scaleChanged);
    connect(m_canvas, &AudioCanvasItem::horizontalBarValueChanged, this,
            &AudioView::horizontalBarValueChanged);
    m_timelineView->setTimeRange(m_canvas->startTick(), m_canvas->endTick());
}

void AudioView::setDataContext(AudioClip *clip) {
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    const bool wasVisible = hasClip();
    m_clip = clip;
    if (m_clip) {
        connect(m_clip, &Clip::propertyChanged, this, &AudioView::refreshContent);
        connect(m_clip, &AudioClip::pathChanged, this, &AudioView::refreshContent);
        connect(m_clip, &AudioClip::sourceChanged, this, &AudioView::refreshContent);
        connect(m_clip, &AudioClip::pathStatusChanged, this,
                [this](AudioClip::PathStatus) { refreshContent(); });
    }
    applyContent();
    if (wasVisible != hasClip())
        emit hasClipChanged();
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
