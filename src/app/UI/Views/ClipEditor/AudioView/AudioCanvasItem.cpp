#include "AudioCanvasItem.h"

#include "AudioLaneGeometry.h"
#include "Global/AppGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/WaveformRhiUtils.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/AudioLoadHint.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorRhiGeometry.h"
#include "UI/Views/Common/EditorTouchController.h"
#include "UI/Views/Common/EditorViewportController.h"
#include "UI/Views/Common/EditorWheelController.h"
#include "UI/Views/Common/TimelineLineEmitter.h"
#include "UI/Views/TrackEditor/AudioWaveformSampler.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Support/ObjectContext.h>

#include <QGuiApplication>
#include <QFontMetricsF>
#include <QNativeGestureEvent>
#include <QQuickWindow>
#include <QTimer>
#include <QWheelEvent>

#include <cmath>
#include <memory>
#include <vector>
#include <utility>

using namespace ClipEditorGlobal;

class AudioCanvasItem::Private {
public:
    explicit Private(AudioCanvasItem *q) : q(q), viewport(nullptr), wheel(&viewport, q, q) {
        viewport.setPixelsPerQuarterNote(pixelsPerQuarterNote);
        viewport.setScaleBounds(0.01, 5.0, 1.0, 1.0);
        // The lanes tile the canvas, so the horizontal axis fills the viewport
        // while the vertical axis has neither content nor a scroll range
        viewport.setEnsureContentFillsViewport(true, false);
        viewport.setVerticalContent(0.0, 1.0);
        QObject::connect(&viewport, &EditorViewportController::viewportChanged, q, [this] {
            emit this->q->scrollMetricsChanged();
            this->q->notifyViewportChanged();
            scheduleSnapshot();
        });
        hintTicker.setInterval(16);
        QObject::connect(&hintTicker, &QTimer::timeout, q, [this] { scheduleSnapshot(); });
    }

    void updateLoadingAnimation() {
        const bool loading =
            content.isValid() && content.loadState == AppGlobal::AudioClipLoadState::Loading;
        if (loading && q->m_presentationEnabled && EditorInputSurface(q).isVisible()) {
            if (!hintTicker.isActive())
                hintTicker.start();
        } else {
            hintTicker.stop();
        }
    }

    [[nodiscard]] bool hasContent() const {
        return content.isValid() && q->width() > 0 && q->height() > 0;
    }

    void setContent(const AudioViewContent &newContent) {
        wheel.stop();
        viewport.stopAnimation();
        // Same clip means the user's place inside the material has to survive whatever
        // changed, so keep the local scroll offset and put it back after the range moves
        const auto sameClip = content.isValid() && content.clipId == newContent.clipId;
        const auto previousOffset = viewport.horizontalOffset();
        if (!sameClip)
            viewportPositionPending = true;
        content = newContent;
        rebuildSamplers();
        // The content range starts at the clip's first audible tick rather than at the
        // timeline origin, so the scroll range covers the material and nothing else.
        // The viewport keeps reporting global ticks, which is what the ruler, the
        // playhead and the peak caches work in
        viewport.setContentTickRange(
            content.contentStartTick(),
            std::max(content.contentStartTick(), content.materialEndTick()));
        // setContentTickRange keeps the previous *global* centre, which is the same
        // material position only while the clip stays where it was. The scene is
        // clip-local, so restoring the offset keeps the view on the same part of the
        // material when the clip is dragged.
        if (sameClip)
            viewport.setOffset({previousOffset, viewport.verticalOffset()});
        if (q->m_presentationEnabled && EditorInputSurface(q).isVisible())
            positionViewportAtContent();
        emit q->scrollMetricsChanged();
        updateLoadingAnimation();
        scheduleSnapshot();
    }

    void rebuildSamplers() {
        const auto lanes = static_cast<size_t>(content.isValid() ? content.laneCount() : 1);
        while (samplers.size() > lanes)
            samplers.pop_back();
        while (samplers.size() < lanes)
            samplers.push_back(std::make_unique<AudioWaveformSampler>());
        for (auto &sampler : samplers) {
            sampler->setPath(content.path);
            sampler->invalidate();
        }
    }

    void positionViewportAtContent() {
        if (!content.isValid() || !viewportPositionPending || q->width() <= 0)
            return;
        viewportPositionPending = false;
        // The clip is the whole content, so the first frame starts at its left end. Centring
        // would land in the middle of the material, which is not where the clip begins
        viewport.setOffset({0.0, viewport.verticalOffset()});
    }

    void scheduleSnapshot() {
        q->requestSnapshot();
    }

    void rebuildSnapshot(EditorRhiFrameData &frame) {
        vertices = std::move(frame.solidVertices);
        vertices.clear();
        drawList = std::move(frame.drawList);
        drawList.clear();
        frame.textureBatches.clear();
        dpr = q->deviceScale();
        glyphAtlas.beginFrame();

        if (hasContent()) {
            appendBackground();
            appendTimeline();
            appendWaveforms();
            appendLoadHint();
            appendClipMask();
            appendLastPlaybackIndicator();
        }

        frame.clearColor = content.isValid() ? laneBackgroundColor : emptyViewBackgroundColor;
        frame.physicalCameraOffset = viewport.offset() * dpr;
        drawList.finish(vertices.size());
        glyphAtlas.populateTextureBatches(frame.textureBatches);
        frame.solidVertices = std::move(vertices);
        frame.drawList = std::move(drawList);
    }

    void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const {
        if (hasContent()) {
            const auto currentX = viewport.tickToSceneX(playbackPosition) * dpr;
            EditorRhiGeometry::appendAntialiasedVerticalOverlay(
                rects, currentX - viewport.horizontalOffset() * dpr, 0.0,
                q->physicalViewportSize().height(), dpr, playPosIndicatorColor);
        }
    }

    [[nodiscard]] QRectF laneSceneRect(const int lane) const {
        return AudioLaneGeometry::laneRect(viewport.visibleSceneRect(), content.channels(), lane);
    }

    void appendVertex(const double x, const double y, const QColor &color,
                      const float coverage = 1.0f) {
        const auto alpha = static_cast<float>(color.alphaF());
        vertices.append({static_cast<float>(x), static_cast<float>(y),
                         static_cast<float>(color.redF()) * alpha,
                         static_cast<float>(color.greenF()) * alpha,
                         static_cast<float>(color.blueF()) * alpha, alpha, coverage});
    }

    void appendPhysicalRect(const double left, const double top, const double right,
                            const double bottom, const QColor &color) {
        if (right <= left || bottom <= top || color.alpha() == 0)
            return;
        appendVertex(left, top, color);
        appendVertex(right, top, color);
        appendVertex(right, bottom, color);
        appendVertex(left, top, color);
        appendVertex(right, bottom, color);
        appendVertex(left, bottom, color);
    }

    void appendSceneRect(const QRectF &rect, const QColor &color) {
        appendPhysicalRect(rect.left() * dpr, rect.top() * dpr, rect.right() * dpr,
                           rect.bottom() * dpr, color);
    }

    void appendPixelAlignedVerticalLine(const double x, const double top, const double bottom,
                                        const QColor &color, const double logicalWidth = 1.0) {
        EditorRhiGeometry::appendAntialiasedVerticalLine(vertices, x * dpr, top * dpr, bottom * dpr,
                                                         logicalWidth * dpr, color,
                                                         viewport.horizontalOffset() * dpr);
    }

    void appendHorizontalLine(const double y, const double left, const double right,
                              const QColor &color) {
        EditorRhiGeometry::appendAntialiasedHorizontalLine(vertices, y * dpr, left * dpr,
                                                           right * dpr, dpr, color,
                                                           viewport.verticalOffset() * dpr);
    }

    void appendBackground() {
        const auto lanes = content.laneCount();
        const auto visible = viewport.visibleSceneRect();
        for (auto lane = 0; lane < lanes; lane++) {
            const auto band = laneSceneRect(lane);
            if (band.isEmpty())
                continue;
            appendSceneRect(band, laneBackgroundColor);
            if (lane > 0)
                appendHorizontalLine(qRound(band.top()) + 0.5, visible.left(), visible.right(),
                                     laneSeparatorColor);
        }
    }

    void appendTimeline() {
        const auto visible = viewport.visibleSceneRect();
        const auto width = std::max(1.0, visible.width());
        const auto top = visible.top();
        const auto bottom = top + q->physicalViewportSize().height() / dpr;
        timelineEmitter.emitLines(
            appModel->timeline(), appStatus->pianoRollQuantize, viewport.startTick(),
            viewport.endTick(), width, barLineColor, beatLineColor, commonLineColor,
            [this, top, bottom](const int tick, const QColor &color) {
                appendPixelAlignedVerticalLine(viewport.tickToSceneX(tick), top, bottom, color);
            });
    }

    void appendWaveforms() {
        const auto visible = viewport.visibleSceneRect();
        const auto lanes = content.laneCount();
        const auto color = AppColorPalette::instance()->baseColor(content.trackColorIndex);
        const auto loaded = content.loadState == AppGlobal::AudioClipLoadState::Loaded;
        for (auto lane = 0; lane < lanes; lane++) {
            const auto band = laneSceneRect(lane);
            if (band.isEmpty())
                continue;
            // The silence line stays visible whatever the waveform does
            appendHorizontalLine(qRound(band.center().y()) + 0.5, band.left(), band.right(),
                                 waveformCenterLineColor);
            if (!loaded)
                continue;

            const auto &sampler = samplers.at(static_cast<size_t>(lane));
            const auto waveform = sampler->sample({
                .audioInfo = &content.audioInfo,
                .timeline = &content.timeline,
                .materialStartTick = content.start,
                .visibleStartTick = content.contentStartTick(),
                .channel = lane,
                .previewSceneRect = band,
                .visibleSceneRect = visible,
                .horizontalScale = viewport.horizontalScale(),
                .pixelsPerQuarterNote = pixelsPerQuarterNote,
                .leftMarginPx = 0.0,
                .sceneTickOffset = content.contentStartTick(),
                .devicePixelRatio = dpr,
            });
            WaveformRhiUtils::appendWaveform(
                vertices, waveform,
                QRectF(band.left() * dpr, band.top() * dpr, band.width() * dpr, band.height() * dpr),
                color, dpr, viewport.offset() * dpr);
        }
    }

    // Decoding shows a turning ring and a label. Missing material shows the label alone.
    void appendLoadHint() {
        const auto text = AudioLoadHint::textFor(content.loadState, content.errorMessage);
        if (text.isEmpty())
            return;
        const auto animated = content.loadState == AppGlobal::AudioClipLoadState::Loading;
        auto color = AudioLoadHint::colorFor(
            content.loadState, AppColorPalette::instance()->baseColor(content.trackColorIndex));

        // Centred in the visible canvas rather than in the whole material: the lanes tile the
        // viewport, so a clip scrolled far from its own centre still shows the hint
        auto labelRect = viewport.visibleSceneRect();
        labelRect = QRectF(labelRect.left() * dpr, labelRect.top() * dpr, labelRect.width() * dpr,
                           labelRect.height() * dpr);
        if (labelRect.isEmpty())
            return;

        const QFont &font = q->m_font;
        const QFontMetricsF metrics(font);
        const auto textSize = QSizeF(std::ceil(metrics.horizontalAdvance(text) * dpr),
                                     std::ceil(metrics.height() * dpr));
        auto topLeft =
            labelRect.center() - QPointF(textSize.width() * 0.5, textSize.height() * 0.5);
        if (animated) {
            const auto block = AudioLoadHint::layout(labelRect, textSize.width(), dpr);
            auto trackColor = color;
            trackColor.setAlphaF(trackColor.alphaF() * AudioLoadHint::trackAlpha);
            QVector<EditorRhiSolidVertex> ringVertices;
            EditorRhiGeometry::appendAntialiasedStroke(
                ringVertices, AudioLoadHint::trackCenterline(block.ringCenter, block.ringRadius),
                AudioLoadHint::ringStrokeWidth * dpr, trackColor);
            EditorRhiGeometry::appendAntialiasedStroke(
                ringVertices,
                AudioLoadHint::arcCenterline(block.ringCenter, block.ringRadius,
                                             AudioLoadHint::clockMs()),
                AudioLoadHint::ringStrokeWidth * dpr, color);
            EditorRhiGeometry::appendClippedTriangles(vertices, ringVertices, labelRect);
            topLeft.setX(block.textLeft);
        }
        const auto span = glyphAtlas.appendText(text, font, topLeft, color, labelRect, dpr,
                                                viewport.offset() * dpr, q->physicalWindowOffset());
        drawList.appendTexture(span, vertices.size());
    }

    void appendClipMask() {
        const auto visible = viewport.visibleSceneRect();
        const auto contentStart = viewport.tickToSceneX(content.contentStartTick());
        const auto contentEnd = viewport.tickToSceneX(content.contentEndTick());
        if (visible.left() < contentStart) {
            const auto right = std::min(visible.right(), contentStart);
            appendSceneRect(
                QRectF(visible.left(), visible.top(), right - visible.left(), visible.height()),
                clipRangeOverlayColor);
        }
        if (visible.right() > contentEnd) {
            const auto left = std::max(visible.left(), contentEnd);
            appendSceneRect(QRectF(left, visible.top(), visible.right() - left, visible.height()),
                            clipRangeOverlayColor);
        }
    }

    void appendLastPlaybackIndicator() {
        const auto visible = viewport.visibleSceneRect();
        const auto x = viewport.tickToSceneX(lastPlaybackPosition);
        for (auto top = visible.top(); top < visible.bottom(); top += 6.0) {
            appendPixelAlignedVerticalLine(x, top, std::min(top + 4.0, visible.bottom()),
                                           lastPlayPosIndicatorColor);
        }
    }

    AudioCanvasItem *q = nullptr;
    EditorViewportController viewport;
    EditorWheelController wheel;
    TimelineLineEmitter timelineEmitter;
    AudioViewContent content;
    std::vector<std::unique_ptr<AudioWaveformSampler>> samplers;
    EditorGlyphAtlas glyphAtlas;
    EditorTouchController *touchController = nullptr;
    // Turns the loading ring, stopped as soon as the clip has something to draw
    QTimer hintTicker;

    QVector<EditorRhiSolidVertex> vertices;
    EditorRhiDrawList drawList;
    double dpr = 1.0;
    double playbackPosition = 0.0;
    double lastPlaybackPosition = 0.0;
    bool viewportPositionPending = false;

    QColor laneBackgroundColor = {32, 35, 43};
    QColor laneSeparatorColor = {60, 65, 78};
    QColor waveformCenterLineColor = {60, 65, 78};
    QColor clipRangeOverlayColor = {0, 0, 0, 64};
    QColor barLineColor = {8, 9, 10};
    QColor beatLineColor = {22, 25, 28};
    QColor commonLineColor = {28, 32, 36};
    QColor playPosIndicatorColor = {255, 255, 255};
    QColor lastPlayPosIndicatorColor = {120, 120, 120};
    QColor emptyViewBackgroundColor = {24, 26, 32};
};

AudioCanvasItem::AudioCanvasItem(QQuickItem *parent, ThemeSource theme)
    : EditorCanvasItem(parent), m_document(SingletonRegistry::current()),
      m_font(QGuiApplication::font()), d(std::make_unique<Private>(this)) {
    ObjectContext::bind(this);
    setAcceptTouchEvents(true);
    d->touchController = new EditorTouchController(this, this);
    if (theme == ThemeSource::ApplicationPalette) {
        applyTheme();
        ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                               &AudioCanvasItem::applyTheme);
        qGuiApp->installEventFilter(this);
    } else {
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &AudioCanvasItem::requestSnapshot);
    }
    connect(appModel, &AppModel::timelineChanged, this, &AudioCanvasItem::requestSnapshot);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, this, &AudioCanvasItem::requestSnapshot);
    watchWindow(window());
}

void AudioCanvasItem::applyTheme() {
    auto *theme = ThemeManager::instance();
    const auto load = [theme](QColor &target, const QString &token) {
        const auto color = theme->semanticColor(token);
        if (color.isValid())
            target = color;
    };
    load(d->laneBackgroundColor, QStringLiteral("editor.canvasAlternate"));
    load(d->emptyViewBackgroundColor, QStringLiteral("editor.canvasAlternate"));
    load(d->laneSeparatorColor, QStringLiteral("border.subtle"));
    load(d->waveformCenterLineColor, QStringLiteral("piano.roll.octaveDivider"));
    load(d->clipRangeOverlayColor, QStringLiteral("piano.roll.overlay"));
    load(d->barLineColor, QStringLiteral("editor.grid.bar"));
    load(d->beatLineColor, QStringLiteral("editor.grid.beat"));
    load(d->commonLineColor, QStringLiteral("editor.grid.subdivision"));
    load(d->playPosIndicatorColor, QStringLiteral("editor.playhead"));
    load(d->lastPlayPosIndicatorColor, QStringLiteral("editor.lastPlayhead"));
    requestSnapshot();
}

AudioCanvasItem::~AudioCanvasItem() = default;

void AudioCanvasItem::setContent(const AudioViewContent &content) {
    d->setContent(content);
}

const AudioViewContent &AudioCanvasItem::content() const {
    return d->content;
}

double AudioCanvasItem::startTick() const {
    return d->viewport.startTick();
}

double AudioCanvasItem::endTick() const {
    return d->viewport.endTick();
}

double AudioCanvasItem::viewCenterTick() const {
    return (startTick() + endTick()) * 0.5;
}

double AudioCanvasItem::scaleX() const {
    return d->viewport.horizontalScale();
}

int AudioCanvasItem::horizontalBarValue() const {
    return qRound(d->viewport.horizontalOffset());
}

bool AudioCanvasItem::centerAt(const double center) {
    if (!std::isfinite(center) || center < 0.0)
        return false;
    d->wheel.stop();
    return d->viewport.centerAt(center, 0.0);
}

bool AudioCanvasItem::setTimeViewport(const double center, const double horizontalScale) {
    if (!std::isfinite(center) || center < 0.0 || !std::isfinite(horizontalScale) ||
        horizontalScale <= 0.0) {
        return false;
    }
    d->wheel.stop();
    const auto anchor = QPointF(width() * 0.5, height() * 0.5);
    const auto previousScale = d->viewport.horizontalScale();
    const auto previousCenter = viewCenterTick();
    if (!d->viewport.setScale(horizontalScale, 1.0, anchor))
        return false;
    if (centerAt(center))
        return true;
    d->viewport.setScale(previousScale, 1.0, anchor);
    centerAt(previousCenter);
    return false;
}

void AudioCanvasItem::positionViewportAtContent() {
    d->positionViewportAtContent();
    d->scheduleSnapshot();
}

void AudioCanvasItem::setHorizontalBarValue(const int value) {
    d->wheel.stop();
    d->viewport.setOffset({static_cast<double>(value), d->viewport.verticalOffset()});
}

void AudioCanvasItem::setPlaybackPosition(const double tick) {
    d->playbackPosition = tick;
    requestFrame();
}

void AudioCanvasItem::setLastPlaybackPosition(const double tick) {
    d->lastPlaybackPosition = tick;
    d->scheduleSnapshot();
}

void AudioCanvasItem::onWheelHorScale(QWheelEvent *event) {
    if (d->content.isValid())
        d->wheel.horizontalScale(event);
}

void AudioCanvasItem::onWheelHorScroll(QWheelEvent *event) {
    d->wheel.horizontalScroll(event);
}

void AudioCanvasItem::stopTouchViewportAnimation() {
    d->viewport.stopAnimation();
}

void AudioCanvasItem::panTouchViewportBy(const QPointF &deltaPixels) {
    // Only the time axis can move: the lanes always fill the canvas
    d->viewport.scrollBy(QPointF(-deltaPixels.x(), 0.0));
}

void AudioCanvasItem::zoomTouchViewportBy(const double horizontalFactor,
                                             const double verticalFactor, const QPointF &anchor) {
    Q_UNUSED(verticalFactor)
    d->viewport.setScale(d->viewport.horizontalScale() * horizontalFactor, 1.0, anchor);
}

EditorTouchTarget::ContentHit
    AudioCanvasItem::touchContentAt(const QPointF &viewportPosition) const {
    Q_UNUSED(viewportPosition)
    return ContentHit::None;
}

EditorTouchTarget::BlankDragAction AudioCanvasItem::touchBlankDragAction() const {
    return BlankDragAction::Pan;
}

bool AudioCanvasItem::touchFingerEdits() const {
    return false;
}

void AudioCanvasItem::setCanvasFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        requestSnapshot();
    }
}

void AudioCanvasItem::setRasterOrigin(const QPointF &origin) {
    if (m_hostOrigin != origin) {
        m_hostOrigin = origin;
        requestSnapshot();
    }
}

qreal AudioCanvasItem::deviceScale() const {
    return window() ? window()->effectiveDevicePixelRatio() : 1.0;
}

QPointF AudioCanvasItem::physicalWindowOffset() const {
    return (m_hostOrigin + mapToScene(QPointF())) * deviceScale();
}

QSize AudioCanvasItem::physicalViewportSize() const {
    return (size() * deviceScale()).toSize();
}

QSizeF AudioCanvasItem::scrollContentSize() const {
    return d->content.isValid()
               ? QSizeF(d->viewport.tickToSceneX(d->content.materialEndTick()), height())
               : size();
}

QPointF AudioCanvasItem::scrollOffset() const {
    return d->viewport.offset();
}

void AudioCanvasItem::cancelNavigation() {
    d->touchController->cancel();
    d->wheel.cancelGesture();
    d->viewport.stopAnimation();
}

bool AudioCanvasItem::routeNativeGesture(QNativeGestureEvent *event) {
    return d->wheel.handleNativeGesture(event);
}

bool AudioCanvasItem::event(QEvent *event) {
    if (d && d->touchController) {
        const SingletonRegistry::Scope scope(m_document);
        if (d->wheel.handleTouchpadEvent(event) || d->touchController->handleEvent(event))
            return true;
        if (event->type() == QEvent::NativeGesture &&
            routeNativeGesture(static_cast<QNativeGestureEvent *>(event))) {
            event->accept();
            return true;
        }
    }
    return EditorCanvasItem::event(event);
}

bool AudioCanvasItem::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qGuiApp) {
        if (event->type() == QEvent::ApplicationFontChange)
            setCanvasFont(QGuiApplication::font());
        if (event->type() == QEvent::LanguageChange)
            requestSnapshot();
    }
    return EditorCanvasItem::eventFilter(watched, event);
}

void AudioCanvasItem::wheelEvent(QWheelEvent *event) {
    if (d->wheel.handleWheel(event))
        event->accept();
    else
        EditorCanvasItem::wheelEvent(event);
}

void AudioCanvasItem::geometryChange(const QRectF &next, const QRectF &previous) {
    EditorCanvasItem::geometryChange(next, previous);
    if (!d)
        return;
    if (next.size() != previous.size()) {
        d->viewport.setViewportSize(next.size());
        d->positionViewportAtContent();
        emit scrollMetricsChanged();
    }
    requestSnapshot();
}

void AudioCanvasItem::watchWindow(QQuickWindow *quick) {
    disconnect(m_visibility);
    disconnect(m_active);
    if (quick) {
        auto *display = EditorInputSurface(this).renderWindow();
        if (display) {
            m_visibility = connect(display, &QWindow::visibleChanged, this, [this](bool visible) {
                if (!visible)
                    cancelNavigation();
                d->updateLoadingAnimation();
            });
            m_active = connect(display, &QWindow::activeChanged, this, [this, display] {
                if (!display->isActive())
                    cancelNavigation();
            });
        }
    }
    d->updateLoadingAnimation();
}

void AudioCanvasItem::setPresentationEnabled(bool enabled) {
    m_presentationEnabled = enabled;
    if (enabled) {
        watchWindow(window());
        d->positionViewportAtContent();
        requestSnapshot();
    } else {
        cancelNavigation();
        d->updateLoadingAnimation();
    }
}

void AudioCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    EditorCanvasItem::itemChange(change, data);
    if (!d || !d->touchController)
        return;
    if (change == ItemSceneChange) {
        cancelNavigation();
        watchWindow(data.window);
    } else if (change == ItemVisibleHasChanged) {
        if (data.boolValue)
            d->positionViewportAtContent();
        else
            cancelNavigation();
        d->updateLoadingAnimation();
    } else if (change == ItemTransformHasChanged) {
        requestSnapshot();
    }
}

void AudioCanvasItem::updatePolish() {
    const SingletonRegistry::Scope scope(m_document);
    EditorCanvasItem::updatePolish();
}

void AudioCanvasItem::rebuildSnapshot(EditorRhiFrameData &frame) {
    d->rebuildSnapshot(frame);
}

void AudioCanvasItem::appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const {
    d->appendPlaybackOverlay(rects);
}

void AudioCanvasItem::notifyViewportChanged() {
    emit timeRangeChanged(startTick(), endTick());
    emit scaleChanged(scaleX());
    emit horizontalBarValueChanged(horizontalBarValue());
}

QColor AudioCanvasItem::laneBackgroundColor() const {
    return d->laneBackgroundColor;
}

void AudioCanvasItem::setLaneBackgroundColor(const QColor &color) {
    d->laneBackgroundColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::laneSeparatorColor() const {
    return d->laneSeparatorColor;
}

void AudioCanvasItem::setLaneSeparatorColor(const QColor &color) {
    d->laneSeparatorColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::waveformCenterLineColor() const {
    return d->waveformCenterLineColor;
}

void AudioCanvasItem::setWaveformCenterLineColor(const QColor &color) {
    d->waveformCenterLineColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::clipRangeOverlayColor() const {
    return d->clipRangeOverlayColor;
}

void AudioCanvasItem::setClipRangeOverlayColor(const QColor &color) {
    d->clipRangeOverlayColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::barLineColor() const {
    return d->barLineColor;
}

void AudioCanvasItem::setBarLineColor(const QColor &color) {
    d->barLineColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::beatLineColor() const {
    return d->beatLineColor;
}

void AudioCanvasItem::setBeatLineColor(const QColor &color) {
    d->beatLineColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::commonLineColor() const {
    return d->commonLineColor;
}

void AudioCanvasItem::setCommonLineColor(const QColor &color) {
    d->commonLineColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::playPosIndicatorColor() const {
    return d->playPosIndicatorColor;
}

void AudioCanvasItem::setPlayPosIndicatorColor(const QColor &color) {
    d->playPosIndicatorColor = color;
    requestFrame();
}

QColor AudioCanvasItem::lastPlayPosIndicatorColor() const {
    return d->lastPlayPosIndicatorColor;
}

void AudioCanvasItem::setLastPlayPosIndicatorColor(const QColor &color) {
    d->lastPlayPosIndicatorColor = color;
    d->scheduleSnapshot();
}

QColor AudioCanvasItem::emptyViewBackgroundColor() const {
    return d->emptyViewBackgroundColor;
}

void AudioCanvasItem::setEmptyViewBackgroundColor(const QColor &color) {
    d->emptyViewBackgroundColor = color;
    d->scheduleSnapshot();
}
