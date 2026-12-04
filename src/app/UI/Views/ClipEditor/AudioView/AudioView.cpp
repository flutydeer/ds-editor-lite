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
#include "UI/Utils/QuickWidgetOrigin.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QEvent>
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
    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/AudioEditorPane.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"axisWidth", audioChannelAxisWidth}, {"rulerHeight", timelineViewHeight}}));
    if (!m_quickContent)
        qFatal("%s", qPrintable(component.errorString()));
    m_quickContent->setParent(this);
    connect(m_quickContent, &QQuickItem::windowChanged, this, [this] {
        const auto origin = quickRenderWindowOffset(*m_quickContent);
        m_quickContent->setProperty("sceneOrigin", origin);
        m_canvas->setRasterOrigin(origin);
        m_timelineView->setRasterOrigin(origin);
        m_axisView->setHostOrigin(origin);
        m_canvas->setPresentationEnabled(m_quickContent->window() != nullptr);
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &AudioView::updateQuickAppearance);
    qGuiApp->installEventFilter(this);
    updateQuickAppearance();

    connect(m_timelineView, &TimelineItem::wheelHorScale, this, &AudioView::onWheelHorScale);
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
    disconnect(m_quickContent, nullptr, this, nullptr);
    delete m_quickContent;
}

void AudioView::attachQuickPresentation(QQuickItem *slot) {
    m_quickContent->setParentItem(slot);
    if (slot && !m_canvas->parentItem()) {
        // Resolve the axis inset before the viewport fits the clip to its available width.
        const auto pane = [this](const char *name) {
            return m_quickContent->property(name).value<QQuickItem *>();
        };
        fillQuickSlot(*m_timelineView, *pane("timelineSlot"));
        fillQuickSlot(*m_axisView, *pane("axisSlot"));
        fillQuickSlot(*m_canvas, *pane("canvasSlot"));
    }
}

void AudioView::updateQuickAppearance() const {
    const auto *theme = ThemeManager::instance();
    m_quickContent->setProperty("panelColor",
                                theme->semanticColor(QStringLiteral("surface.panel")));
    m_quickContent->setProperty(
        "hintColor", theme->semanticColor(QStringLiteral("control.foreground.disabled")));
    m_quickContent->setProperty("hintText", tr("Select a clip to edit"));
    m_quickContent->setProperty("hintFont", QGuiApplication::font());
    m_axisView->setAxisFont(QGuiApplication::font());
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
    m_quickContent->setProperty("hasClip", m_clip != nullptr);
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

bool AudioView::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::ApplicationFontChange)
        updateQuickAppearance();
    return QObject::eventFilter(watched, event);
}
