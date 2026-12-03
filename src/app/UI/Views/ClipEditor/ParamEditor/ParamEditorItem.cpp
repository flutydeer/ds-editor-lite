#include "ParamEditorItem.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"

#include "SpeakerMixEditorView.h"
#include "UI/Utils/ScreenTextImage.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditUtils.h"
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorViewportScale.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Support/MathUtils.h>
#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

#include <QActionGroup>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QStyleHints>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {
    qreal rasterScale(const QQuickWindow *window) {
        // The scene graph uses float coordinates. Keep an effectively integral DPR
        // on the same raster path as the native cosmetic and dashed pens.
        return window ? qreal(float(window->effectiveDevicePixelRatio())) : 1.0;
    }
}

class ParamPlaybackLine final : public QQuickPaintedItem {
public:
    ParamPlaybackLine(Qt::PenStyle style, QQuickItem *parent)
        : QQuickPaintedItem(parent), m_style(style) {
        setAntialiasing(true);
        setWidth(4);
        setAcceptedMouseButtons(Qt::NoButton);
    }

    void setLine(double position, double extent, const QColor &color, const QPointF &phase) {
        setHeight(extent);
        const auto dpr = rasterScale(window());
        const auto origin = (std::floor(position * dpr) - 2) / dpr;
        setX(origin);
        const QPointF start(position - origin + phase.x() / dpr, phase.y() / dpr);
        if (m_start != start || m_color != color) {
            m_start = start;
            m_color = color;
            update();
        }
    }

    void paint(QPainter *painter) override {
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(m_color, 1.0, m_style));
        const auto dpr = rasterScale(window());
        const auto matrix = painter->deviceTransform();
        if (matrix.m11() > 0 && matrix.m22() > 0 &&
            (!qFuzzyCompare(float(matrix.m11()), float(dpr)) ||
             !qFuzzyCompare(float(matrix.m22()), float(dpr))))
            painter->scale(dpr / matrix.m11(), dpr / matrix.m22());
        painter->drawLine(QLineF(m_start, m_start + QPointF(0, height())));
    }

private:
    const Qt::PenStyle m_style;
    QColor m_color;
    QPointF m_start;
};

ParamCurveModel::ParamCurveModel(const ParamProperties &properties, bool background,
                                 QObject *parent)
    : QObject(parent), ParamCurveLayer(properties), m_background(background) {
}

void ParamCurveModel::setTrackColorIndex(int index) {
    if (m_trackColorIndex != index) {
        m_trackColorIndex = index;
        emit changed();
    }
}

void ParamCurveModel::applyCurveCursor(std::optional<Qt::CursorShape> shape) {
    emit cursorChanged(QCursor(shape.value_or(Qt::ArrowCursor)));
}

void ParamCurveModel::notifyEdit(EditNotification stage) {
    switch (stage) {
        case EditNotification::Started:
            emit editStarted();
            break;
        case EditNotification::Committed:
            emit editCommitted();
            break;
        case EditNotification::Discarded:
            emit editDiscarded();
            break;
    }
}

ParamEditorItem::ParamEditorItem(const ParamProperties &foreground,
                                 const ParamProperties &background, QQuickItem *parent)
    : QQuickPaintedItem(parent),
      AnchorOverlayPainter([this](double value) { return m_foreground->sceneYForValue(value); },
                           [this](double y) { return m_foreground->valueAtSceneY(y); }),
      m_context(SingletonRegistry::current()),
      m_foreground(new ParamCurveModel(foreground, false, this)),
      m_background(new ParamCurveModel(background, true, this)), m_font(QGuiApplication::font()) {
    ObjectContext::bind(this);
    setFlag(ItemIsFocusScope);
    m_speakerMixView = new SpeakerMixEditorView(this);
    m_playbackLine = new ParamPlaybackLine(Qt::SolidLine, this);
    m_lastPlaybackLine = new ParamPlaybackLine(Qt::DashLine, this);
    setClip(true);
    setAntialiasing(true);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setFocus(true);
    setDisplayMode(PitchDisplayMode::Anchor);
    setOverlayState(&m_anchorController.state());
    m_anchorController.setCoordinateMapper({
        [this](double x) { return qRound(sceneXToTick(x)); },
        [this](int tick) { return tickToSceneX(tick); },
        [this](double y) { return qRound(m_foreground->valueAtSceneY(y)); },
        [this](int value) { return m_foreground->sceneYForValue(value); },
    });
    m_anchorController.setHostCallbacks({
        [this] { return beginAnchorEditSession(); },
        [this](const QList<AnchorCurve *> &curves) { publishAnchors(curves); },
        [this](auto reason) { finishAnchorEditSession(reason); },
        [this] { onAnchorStateChanged(); },
    });
    m_speakerMixView->setVisible(false);
    m_lastPlaybackLine->setZ(1);
    m_playbackLine->setZ(2);
    connect(m_background, &ParamCurveModel::changed, this, &ParamEditorItem::requestDrawing);
    connect(m_foreground, &ParamCurveModel::changed, this, &ParamEditorItem::requestDrawing);
    connect(m_foreground, &ParamCurveModel::cursorChanged, this, &QQuickItem::setCursor);
    connect(m_foreground, &ParamCurveModel::editStarted, this, &ParamEditorItem::onEditStarted);
    connect(m_foreground, &ParamCurveModel::editCommitted, this, &ParamEditorItem::onEditCommitted);
    connect(m_foreground, &ParamCurveModel::editDiscarded, this, &ParamEditorItem::onEditDiscarded);
    connect(m_foreground, &ParamCurveModel::editCompleted, this, &ParamEditorItem::onEditCompleted);
    ObjectContext::connect(&m_edgeAutoScroller, &EdgeAutoScroller::frame, this, [this](double dt) {
        const auto delta = m_edgeAutoScroller.computeDragStep(m_lastPointer, boundingRect(), dt);
        if (delta.x() != 0) {
            emit horizontalPanRequested(-delta.x());
            m_anchorController.continueDragAtScene(
                canvasPosition(EdgeAutoScroller::clampToRect(m_lastPointer, boundingRect())));
        }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ParamEditorItem::refreshTheme);
    connect(this, &QQuickItem::windowChanged, this, &ParamEditorItem::observeWindow);
    observeWindow(window());
    refreshTheme();
}

ParamEditorItem::~ParamEditorItem() {
    // QQuickItem detaches from its window during base destruction.
    disconnect(this, &QQuickItem::windowChanged, this, &ParamEditorItem::observeWindow);
    disconnect(m_windowActivation);
    if (m_drawSessionId || m_anchorSessionId)
        interruptPointer();
    m_edgeAutoScroller.stopDrag();
}

void ParamEditorItem::observeWindow(QQuickWindow *target) {
    disconnect(m_windowActivation);
    if (target) {
        m_windowActivation = connect(target, &QWindow::activeChanged, this, [this, target] {
            if (!m_popupParent && !target->isActive())
                interruptPointer();
        });
    }
}

void ParamEditorItem::refreshTheme() {
    const auto *theme = ThemeManager::instance();
    m_canvasColor = theme->semanticColor(QStringLiteral("editor.canvas"));
    m_playheadColor = theme->semanticColor(QStringLiteral("editor.playhead"));
    m_lastPlayheadColor = theme->semanticColor(QStringLiteral("editor.lastPlayhead"));
    setParamGraduateColor(theme->semanticColor("curve.guide"));
    setParamOriginalCurveColor(theme->semanticColor("curve.original"));
    setParamEditedCurveColor(theme->semanticColor("curve.edited"));
    setParamUseTrackColorForEditedCurve(theme->colorType() == ThemeManager::ThemeColorType::Light);
    setParamBackgroundLayerColor(theme->semanticColor("editor.canvasAlternate"));
    setAnchorColor(theme->semanticColor("curve.anchor"));
    setAnchorSelectedColor(theme->semanticColor("curve.anchorSelected"));
    setAnchorCurveColor(theme->semanticColor("curve.anchor"));
    setAnchorPreviewColor(theme->semanticColor("curve.anchorSelected"));
    updatePlayheads();
    requestDrawing();
}

void ParamEditorItem::setPopupParent(QWidget *widget) {
    m_popupParent = widget;
    m_speakerMixView->setPopupParent(widget);
}

void ParamEditorItem::setTrackColorIndex(int index) {
    m_foreground->setTrackColorIndex(index);
    m_background->setTrackColorIndex(index);
}

void ParamEditorItem::setCanvasFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        requestDrawing();
    }
}

void ParamEditorItem::setWindowOrigin(const QPointF &position) {
    const auto dpr = rasterScale(window());
    const auto pixels = position * dpr;
    const auto phase = pixels - QPointF(qRound(pixels.x()), qRound(pixels.y()));
    if (m_pixelPhase == phase)
        return;
    // A window-aligned raster can begin between physical pixels. The Quick framebuffer
    // starts on the rounded pixel, so retain the fractional part for curve coverage.
    m_pixelPhase = phase;
    m_speakerMixView->setPixelPhase(phase);
    updatePlayheads();
    update();
}

void ParamEditorItem::requestDrawing() {
    m_drawingDirty = true;
    polish();
    update();
}

void ParamEditorItem::invalidateAnchors() {
    requestDrawing();
}

void ParamEditorItem::setHostBackground(std::function<QImage()> source) {
    m_hostBackgroundSource = std::move(source);
    polish();
    update();
}

void ParamEditorItem::updatePolish() {
    if (m_hostBackgroundSource)
        m_hostBackground = m_hostBackgroundSource();
    if (!m_drawingDirty)
        return;
    const SingletonRegistry::Scope scope(m_context);
    m_drawingDirty = false;
    m_transformLabel = {};
    QPicture drawing;
    QPainter painter(&drawing);
    painter.setFont(m_font);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto dpr = rasterScale(window());
    if (m_backgroundParam != ParamInfo::Unknown) {
        painter.save();
        m_background->draw(&painter, dpr);
        painter.restore();
    }
    if (!m_speakerMixMode) {
        painter.save();
        m_foreground->draw(&painter, dpr, &m_transformLabel);
        painter.restore();
    }
    painter.end();
    m_drawing = std::move(drawing);
    m_anchors = QPicture();
    if (!m_speakerMixMode) {
        QPainter anchors(&m_anchors);
        drawAnchors(&anchors, dpr);
    }
}

void ParamEditorItem::paint(QPainter *painter) {
    // A Quick texture rounds each dimension independently at fractional scale.
    const auto dpr = rasterScale(window());
    const auto matrix = painter->deviceTransform();
    if (matrix.m11() > 0 && matrix.m22() > 0)
        painter->scale(dpr / matrix.m11(), dpr / matrix.m22());
    const auto bounds = boundingRect();
    const auto physicalPaintTransform = painter->worldTransform();
    const auto radius = std::min({6.0, bounds.width(), bounds.height()});
    const auto right = bounds.right() + m_pixelPhase.x() / dpr;
    const auto bottom = bounds.bottom() + m_pixelPhase.y() / dpr;
    QPainterPath backdrop;
    backdrop.moveTo(0, 0);
    backdrop.lineTo(bounds.width(), 0);
    backdrop.lineTo(bounds.width(), bottom - radius);
    backdrop.lineTo(right, bottom - radius);
    backdrop.arcTo(right - 2 * radius, bottom - 2 * radius, 2 * radius, 2 * radius, 0, -90);
    backdrop.lineTo(right - radius, bounds.height());
    backdrop.lineTo(0, bounds.height());
    backdrop.closeSubpath();
    if (m_hostBackground.isNull())
        painter->fillPath(backdrop, m_canvasColor);
    else
        painter->drawImage(QPointF(), m_hostBackground);
    painter->translate(m_pixelPhase / dpr);
    painter->drawPicture(QPointF(), m_drawing);
    if (!m_transformLabel.text.isEmpty()) {
        painter->setFont(m_font);
        painter->setPen(m_transformLabel.color);
        ScreenTextImage::drawText(*painter, m_transformLabel.bounds, Qt::AlignCenter,
                                  m_transformLabel.text);
    }
    if (!m_anchors.isNull())
        painter->drawPicture(QPointF(), m_anchors);
    if (m_hostBackground.isNull() && !m_pixelPhase.isNull()) {
        // A rounded offscreen texture can contain part of the adjacent panel border.
        // Keep that coverage transparent when the two surfaces are composed.
        const QRectF pixels(QPointF(), QSizeF(qRound(width() * dpr), qRound(height() * dpr)) / dpr);
        const auto aligned = bounds.translated(m_pixelPhase / dpr);
        painter->save();
        painter->setWorldTransform(physicalPaintTransform);
        painter->setCompositionMode(QPainter::CompositionMode_DestinationOut);
        if (aligned.right() < pixels.right())
            painter->fillRect(
                QRectF(aligned.right(), 0, pixels.right() - aligned.right(), pixels.height()),
                Qt::black);
        if (aligned.bottom() < pixels.bottom())
            painter->fillRect(
                QRectF(0, aligned.bottom(), pixels.width(), pixels.bottom() - aligned.bottom()),
                Qt::black);
        if (aligned.left() > 0)
            painter->fillRect(QRectF(0, 0, aligned.left(), pixels.height()), Qt::black);
        if (aligned.top() > 0)
            painter->fillRect(QRectF(0, 0, pixels.width(), aligned.top()), Qt::black);
        painter->restore();
    }
}

double ParamEditorItem::pixelsPerTick() const {
    return m_scaleX * ClipEditorGlobal::pixelsPerQuarterNote / AppGlobal::ticksPerQuarterNote;
}

QRectF ParamEditorItem::visibleRect() const {
    return {double(m_scroll), 0, width(), height()};
}

void ParamEditorItem::updateViewport() {
    if (m_clip)
        m_scroll =
            std::clamp(m_scroll, 0, std::max(0, qRound(tickToSceneX(m_clip->length()) - width())));
    const auto visible = visibleRect();
    m_foreground->setGeometry(visible, pixelsPerTick(), height());
    m_background->setGeometry(visible, pixelsPerTick(), height());
    setAnchorViewport(visible, pixelsPerTick());
    m_speakerMixView->setSize(size());
    m_speakerMixView->setViewport(visible.left(), pixelsPerTick());
    updatePlayheads();
    requestDrawing();
}

void ParamEditorItem::setScaleX(double scale) {
    if (EditorViewportScale::isUsable(scale) && m_scaleX != scale) {
        m_scaleX = scale;
        updateViewport();
    }
}

bool ParamEditorItem::setViewportScale(double horizontal, double vertical) {
    if (!EditorViewportScale::isUsable(horizontal) || !EditorViewportScale::isUsable(vertical))
        return false;
    const double extent = m_clip
                              ? double(m_clip->length()) * ClipEditorGlobal::pixelsPerQuarterNote /
                                    AppGlobal::ticksPerQuarterNote
                              : 0.0;
    const double minimum =
        EditorViewportScale::effectiveMinimum(true, width(), extent, 0.0001, 3.0);
    setScaleX(EditorViewportScale::bounded(horizontal, m_scaleX, minimum, 3.0));
    return true;
}

void ParamEditorItem::setHorizontalBarValue(int pixels) {
    if (m_scroll == pixels)
        return;
    m_scroll = pixels;
    updateViewport();
}

void ParamEditorItem::setViewportStartTick(double tick) {
    if (std::isfinite(tick))
        setHorizontalBarValue(qRound(tickToSceneX(tick - m_offset)));
}

void ParamEditorItem::setViewportCenterAtTick(double tick) {
    setViewportStartTick(tick - (endTick() - startTick()) / 2);
}

void ParamEditorItem::setPlaybackPosition(double tick) {
    m_playbackTick = tick;
    updatePlayheads();
}

void ParamEditorItem::setLastPlaybackPosition(double tick) {
    m_lastPlaybackTick = tick;
    updatePlayheads();
}

void ParamEditorItem::updatePlayheads() {
    m_playbackLine->setLine(tickToSceneX(m_playbackTick - m_offset) - m_scroll, height(),
                            m_playheadColor, m_pixelPhase);
    m_lastPlaybackLine->setLine(tickToSceneX(m_lastPlaybackTick - m_offset) - m_scroll, height(),
                                m_lastPlayheadColor, m_pixelPhase);
}

void ParamEditorItem::geometryChange(const QRectF &current, const QRectF &previous) {
    QQuickPaintedItem::geometryChange(current, previous);
    if (current.size() != previous.size())
        updateViewport();
}

void ParamEditorItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickPaintedItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange)
        requestDrawing();
    if (((change == ItemVisibleHasChanged && !data.boolValue) ||
         (change == ItemSceneChange && !data.window)) &&
        (m_drawSessionId || m_anchorSessionId))
        interruptPointer();
}

void ParamEditorItem::mousePressEvent(QMouseEvent *event) {
    if (!m_clip || m_speakerMixMode) {
        event->ignore();
        return;
    }
    forceActiveFocus(Qt::MouseFocusReason);
    m_lastPointer = event->position();
    m_edgeAutoScroller.prepareDrag(m_lastPointer);
    if (anchorActive())
        m_anchorController.pressAt(canvasPosition(m_lastPointer), event->button());
    else
        m_foreground->pressAt(m_lastPointer, event->button());
    event->accept();
}

void ParamEditorItem::mouseMoveEvent(QMouseEvent *event) {
    m_lastPointer = event->position();
    if (anchorActive()) {
        m_anchorController.moveAt(canvasPosition(m_lastPointer), event->buttons());
        m_edgeAutoScroller.setDragAxes(m_anchorController.edgeAutoScrollAxes());
        m_edgeAutoScroller.updateDragState(m_lastPointer, boundingRect(),
                                           QGuiApplication::styleHints()->startDragDistance());
    } else if (!m_speakerMixMode) {
        m_foreground->moveAt(m_lastPointer);
    }
    event->accept();
}

void ParamEditorItem::mouseReleaseEvent(QMouseEvent *event) {
    if (anchorActive())
        m_anchorController.releaseAt(canvasPosition(event->position()), event->button());
    else if (!m_speakerMixMode)
        m_foreground->releaseAt(event->position(), event->button());
    m_edgeAutoScroller.stopDrag();
    event->accept();
}

void ParamEditorItem::mouseDoubleClickEvent(QMouseEvent *event) {
    if (anchorActive()) {
        m_anchorController.doubleClickAt(canvasPosition(event->position()), event->button());
        event->accept();
    } else {
        mousePressEvent(event);
    }
}

void ParamEditorItem::mouseUngrabEvent() {
    m_foreground->ungrab();
    if (m_anchorController.state().dragging)
        m_anchorController.cancel();
    m_edgeAutoScroller.stopDrag();
}

void ParamEditorItem::hoverAt(const QPointF &position) {
    if (anchorActive()) {
        if (EditorPenController::eraseHintActive())
            m_anchorController.suspendHoverFeedback();
        else {
            m_anchorController.hoverEnter();
            m_anchorController.hoverMoveAt(canvasPosition(position));
        }
    } else if (!m_speakerMixMode)
        m_foreground->hoverAt(position);
}

void ParamEditorItem::leaveCanvas() {
    m_anchorController.hoverLeave();
    m_foreground->leave();
}

void ParamEditorItem::hoverEnterEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void ParamEditorItem::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void ParamEditorItem::hoverLeaveEvent(QHoverEvent *) {
    leaveCanvas();
}

void ParamEditorItem::wheelEvent(QWheelEvent *event) {
    routeWheel(event);
}

void ParamEditorItem::routeWheel(QWheelEvent *event) {
    if (event->modifiers() == Qt::ControlModifier)
        emit wheelHorScale(event);
    else if (event->modifiers() == Qt::ShiftModifier)
        emit wheelHorScroll(event);
    else {
        event->ignore();
        return;
    }
    event->accept();
}

void ParamEditorItem::contextMenuAt(const QPointF &position, const QPoint &globalPosition) {
    if (m_speakerMixMode)
        m_speakerMixView->showContextMenu(position, globalPosition);
    else if (anchorActive())
        showAnchorContextMenu(canvasPosition(position), globalPosition);
}

void ParamEditorItem::interruptPointer() {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_anchorContextMenu)
        discardAction();
    m_edgeAutoScroller.stopDrag();
}

bool ParamEditorItem::handleEditorKey(int key, bool activate) {
    if (anchorActive() && AnchorEditor::AnchorEditController::handlesKey(key)) {
        if (activate) {
            m_anchorController.handleKeyPress(key);
            if (key == Qt::Key_Escape)
                m_edgeAutoScroller.stopDrag();
        }
        return true;
    }
    if (key == Qt::Key_Escape || (m_speakerMixMode && key == Qt::Key_Delete)) {
        if (activate) {
            if (key == Qt::Key_Delete)
                deleteSelection();
            else
                discardAction();
        }
        return true;
    }
    return false;
}

void ParamEditorItem::keyPressEvent(QKeyEvent *event) {
    if (handleEditorKey(event->key(), true))
        event->accept();
    else
        QQuickItem::keyPressEvent(event);
}

bool ParamEditorItem::event(QEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    if (event->type() == QEvent::ContextMenu) {
        auto *menu = static_cast<QContextMenuEvent *>(event);
        const bool keyboard = menu->reason() == QContextMenuEvent::Keyboard;
        const auto position = keyboard ? QPointF(menu->pos()) : mapFromGlobal(menu->globalPos());
        if (!keyboard && !contains(position)) {
            menu->ignore();
            return false;
        }
        contextMenuAt(position, menu->globalPos());
        menu->accept();
        return true;
    }
    if (event->type() == QEvent::ShortcutOverride &&
        handleEditorKey(static_cast<QKeyEvent *>(event)->key(), false)) {
        event->accept();
        return true;
    }
    return QQuickPaintedItem::event(event);
}

void ParamEditorItem::setDataContext(SingingClip *clip) {
    m_anchorController.cancel();
    m_foreground->discardAction();
    m_speakerMixView->discard();
    m_edgeAutoScroller.stopDrag();
    clip == nullptr ? moveToNullClipState() : moveToSingingClipState(clip);
}

QColor ParamEditorItem::paramGraduateColor() const {
    return m_foreground->graduateColor();
}

void ParamEditorItem::setParamGraduateColor(const QColor &color) {
    m_foreground->setGraduateColor(color);
    m_background->setGraduateColor(color);
}

QColor ParamEditorItem::paramOriginalCurveColor() const {
    return m_foreground->originalCurveColor();
}

void ParamEditorItem::setParamOriginalCurveColor(const QColor &color) {
    m_foreground->setOriginalCurveColor(color);
    m_background->setOriginalCurveColor(color);
}

QColor ParamEditorItem::paramEditedCurveColor() const {
    return m_foreground->editedCurveColor();
}

void ParamEditorItem::setParamEditedCurveColor(const QColor &color) {
    m_foreground->setEditedCurveColor(color);
    m_background->setEditedCurveColor(color);
}

bool ParamEditorItem::paramUseTrackColorForEditedCurve() const {
    return m_foreground->useTrackColorForEditedCurve();
}

void ParamEditorItem::setParamUseTrackColorForEditedCurve(bool on) {
    m_foreground->setUseTrackColorForEditedCurve(on);
    m_background->setUseTrackColorForEditedCurve(on);
}

QColor ParamEditorItem::paramBackgroundLayerColor() const {
    return m_foreground->backgroundLayerColor();
}

void ParamEditorItem::setParamBackgroundLayerColor(const QColor &color) {
    m_foreground->setBackgroundLayerColor(color);
    m_background->setBackgroundLayerColor(color);
}

bool ParamEditorItem::fingerEditingEnabled() const {
    // Read once per gesture, straight from the options singleton: the settings
    // page takes effect on the next gesture, and a stream already in flight
    // keeps the mode it started with. The speaker mix editor is its own editing
    // surface and keeps the finger tool driven (the setting names parameter
    // curves, and those are not what it draws).
    if (m_speakerMixMode)
        return true;
    return appOptions->general()->drawParamWithFinger;
}

EditorPenEraser ParamEditorItem::penEraserAction() const {
    if (m_speakerMixMode || !m_clip)
        return EditorPenEraser::Unsupported;
    return EditorPenPolicy::parameterEditor(m_editMode);
}

void ParamEditorItem::beginPenEraserStroke() {
    // Borrow the erase variant of the armed tool for this stroke: the toolbar
    // is left alone, so the highlight never jumps.
    if (m_foreground)
        m_foreground->setEraseMode(true);
}

void ParamEditorItem::endPenEraserStroke() {
    if (!m_foreground)
        return;
    m_foreground->setEraseMode(m_editMode == ParamEditorEditMode::Erase);
    m_foreground->setTraceMode(m_editMode == ParamEditorEditMode::Trace);
}

void ParamEditorItem::discardAction() {
    if (m_speakerMixMode) {
        m_speakerMixView->discard();
        return;
    }
    if (m_editMode == ParamEditorEditMode::Anchor) {
        m_anchorController.cancel();
        m_edgeAutoScroller.stopDrag();
        return;
    }
    if (m_editMode == ParamEditorEditMode::Shape || m_editMode == ParamEditorEditMode::Scale) {
        if (m_foreground)
            m_foreground->discardAction();
        return;
    }
    if (appStatus->currentEditObject != AppStatus::EditObjectType::Param)
        return;
    if (m_foreground)
        m_foreground->discardAction();
}

void ParamEditorItem::commitAction() {
    if (m_speakerMixMode || appStatus->currentEditObject != AppStatus::EditObjectType::Param)
        return;
    if (m_editMode == ParamEditorEditMode::Anchor)
        return;
    if (m_foreground)
        m_foreground->commitAction();
}

void ParamEditorItem::setEditMode(const ParamEditorEditMode mode) {
    if (m_editMode == mode)
        return;
    if (m_editMode == ParamEditorEditMode::Anchor)
        m_anchorController.setEditActive(false);
    else
        m_foreground->discardAction();
    m_edgeAutoScroller.stopDrag();

    m_editMode = mode;
    const bool anchorActive = mode == ParamEditorEditMode::Anchor && !m_speakerMixMode;
    m_foreground->setEraseMode(mode == ParamEditorEditMode::Erase);
    m_foreground->setTraceMode(mode == ParamEditorEditMode::Trace);
    refreshCurveTransformMode();
    m_anchorController.setEditActive(anchorActive);
}

ParamEditorEditMode ParamEditorItem::editMode() const {
    return m_editMode;
}

std::pair<double, double> ParamEditorItem::normalizedValueViewport() const {
    return m_foreground->normalizedValueViewport();
}

bool ParamEditorItem::setValueViewport(const double centerRatio, const double verticalScale) {
    if (m_speakerMixMode || !std::isfinite(centerRatio) || centerRatio < 0.0 || centerRatio > 1.0 ||
        !std::isfinite(verticalScale) || verticalScale < 1.0) {
        return false;
    }
    const auto span = 1.0 / verticalScale;
    const auto minimum = std::clamp(centerRatio - span * 0.5, 0.0, 1.0 - span);
    const auto maximum = minimum + span;
    if (!m_foreground->setNormalizedValueViewport(minimum, maximum) ||
        !m_background->setNormalizedValueViewport(minimum, maximum)) {
        return false;
    }
    requestDrawing();
    return true;
}

void ParamEditorItem::setForegroundBaseCurveVisible(const bool visible) {
    m_foreground->setBaseCurveVisible(visible);
}

void ParamEditorItem::setBackgroundBaseCurveVisible(const bool visible) {
    m_background->setBaseCurveVisible(visible);
}

void ParamEditorItem::setForeground(const ParamInfo::Name name, const ParamProperties &properties) {
    if (m_editMode == ParamEditorEditMode::Anchor)
        m_anchorController.cancel();
    else
        m_foreground->discardAction();
    m_edgeAutoScroller.stopDrag();
    m_foregroundParam = name;
    if (name == ParamInfo::SpeakerMix) {
        if (m_editMode == ParamEditorEditMode::Anchor)
            m_anchorController.setEditActive(false);
        m_anchorController.setAlwaysVisible(false);
        m_speakerMixMode = true;
        requestDrawing();
        updateSpeakerMixViewData();
        m_speakerMixView->setVisible(true);
        return;
    }

    if (m_speakerMixMode) {
        m_speakerMixMode = false;
        m_speakerMixView->setVisible(false);
        requestDrawing();
    }

    m_foreground->setParamProperties(properties);
    refreshCurveTransformMode();
    if (!m_clip) {
        m_foreground->clearParams();
        m_anchorController.loadFromModel({});
        m_anchorController.setAlwaysVisible(false);
        return;
    }
    updateForeground(Param::Original, *m_clip->params.getParamByName(m_foregroundParam));
    updateForeground(Param::Edited, *m_clip->params.getParamByName(m_foregroundParam));
    m_anchorController.setAlwaysVisible(true);
    if (m_editMode == ParamEditorEditMode::Anchor) {
        m_anchorController.setEditActive(true);
    }
}

void ParamEditorItem::setBackground(const ParamInfo::Name name, const ParamProperties &properties) {
    m_backgroundParam = name;
    const bool none = name == ParamInfo::Unknown;
    requestDrawing();
    m_background->setParamProperties(properties);
    if (!m_clip || none) {
        m_background->clearParams();
        return;
    }
    updateBackground(Param::Original, *m_clip->params.getParamByName(m_backgroundParam));
    updateBackground(Param::Edited, *m_clip->params.getParamByName(m_backgroundParam));
}

void ParamEditorItem::updateForeground(const Param::Type type, const Param &param) {
    if (type == Param::Original) {
        m_foreground->loadOriginal(getDrawCurves(param.curves(Param::Original)));
    } else if (type == Param::Edited) {
        m_foreground->loadEdited(getDrawCurves(param.curves(Param::Edited)));
        m_anchorController.loadFromModel(getAnchorCurves(param.curves(Param::Edited)));
    } else if (type == Param::Envelope) {
        // TODO: handle envelope param
    }
}

void ParamEditorItem::updateBackground(const Param::Type type, const Param &param) const {
    if (type == Param::Original) {
        m_background->loadOriginal(getDrawCurves(param.curves(Param::Original)));
    } else if (type == Param::Edited) {
        m_background->loadEdited(getDrawCurves(param.curves(Param::Edited)));
        m_background->loadAnchorEdited(getAnchorCurves(param.curves(Param::Edited)));
    } else if (type == Param::Envelope) {
        // TODO: handle envelope param
    }
}

void ParamEditorItem::onClipPropertyChanged() {
    m_offset = m_clip->start();
    updateViewport();
}

void ParamEditorItem::onParamChanged(const ParamInfo::Name name, const Param::Type type) {
    const auto param = m_clip->params.getParamByName(name);
    if (m_foregroundParam == name)
        updateForeground(type, *param);
    if (m_backgroundParam == name)
        updateBackground(type, *param);
}

void ParamEditorItem::onSpeakerMixChanged() const {
    updateSpeakerMixViewData();
}

void ParamEditorItem::onEditCompleted(const QList<DrawCurve *> &curves) {
    if (!m_clip)
        return;
    const auto *param = m_clip->params.getParamByName(m_foregroundParam);
    auto list = AnchorEditor::replaceDrawCurves(param->curves(Param::Edited), curves);
    clipController->onParamEdited(m_foregroundParam, list);
    qDeleteAll(list);
}

void ParamEditorItem::onEditStarted() {
    if (!m_clip || m_speakerMixMode)
        return;
    if (m_drawSessionId != 0 || editSessionManager->hasActiveTransaction())
        return;
    m_drawSessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Param, m_clip->id(), {}, {}, {}, {m_foregroundParam});
    if (m_drawSessionId != 0)
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
}

void ParamEditorItem::onEditCommitted() {
    const auto sessionId = m_drawSessionId;
    m_drawSessionId = 0;
    if (sessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == sessionId) {
        editSessionManager->endTransaction(sessionId, EditSessionEndReason::Commit);
    }
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

void ParamEditorItem::onEditDiscarded() {
    const auto sessionId = m_drawSessionId;
    m_drawSessionId = 0;
    if (sessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == sessionId) {
        editSessionManager->endTransaction(sessionId, EditSessionEndReason::Discard);
    }
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

void ParamEditorItem::deleteSelection() {
    if (m_speakerMixMode) {
        m_speakerMixView->deleteSelection();
    } else if (m_editMode == ParamEditorEditMode::Anchor) {
        m_anchorController.deleteSelectedNodes();
    }
}

void ParamEditorItem::moveToNullClipState() {
    m_anchorController.setEditActive(false);
    m_anchorController.setAlwaysVisible(false);
    m_anchorController.loadFromModel({});
    setEnabled(false);
    m_offset = 0;
    m_background->clearParams();
    m_foreground->clearParams();
    if (m_clip) {
        disconnect(m_clip, nullptr, this, nullptr);
    }
    m_clip = nullptr;
    updateViewport();
    updateSpeakerMixViewData();
}

void ParamEditorItem::moveToSingingClipState(SingingClip *clip) {
    if (m_clip) {
        disconnect(m_clip, nullptr, this, nullptr);
    }

    m_clip = clip;
    setEnabled(true);
    m_offset = clip->start();
    updateViewport();
    updateSpeakerMixViewData();

    if (!m_speakerMixMode) {
        const auto *foreground = m_clip->params.getParamByName(m_foregroundParam);
        updateForeground(Param::Original, *foreground);
        updateForeground(Param::Edited, *foreground);
    }
    if (m_backgroundParam != ParamInfo::Unknown) {
        updateBackground(Param::Original, *m_clip->params.getParamByName(m_backgroundParam));
        updateBackground(Param::Edited, *m_clip->params.getParamByName(m_backgroundParam));
    }
    const bool anchorActive = m_editMode == ParamEditorEditMode::Anchor && !m_speakerMixMode;
    m_anchorController.setAlwaysVisible(!m_speakerMixMode);
    m_anchorController.setEditActive(anchorActive);

    connect(clip, &SingingClip::propertyChanged, this, &ParamEditorItem::onClipPropertyChanged);
    connect(clip, &SingingClip::paramChanged, this, &ParamEditorItem::onParamChanged);
    connect(clip, &SingingClip::voiceContextChanged, this,
            [this](const VoiceContextChange &) { onSpeakerMixChanged(); });
}

void ParamEditorItem::updateSpeakerMixViewData() const {
    if (!m_speakerMixView)
        return;

    if (!m_clip) {
        m_speakerMixView->setReferenceSpeakers({});
        m_speakerMixView->setSpeakerMixData({});
        return;
    }

    m_speakerMixView->setReferenceSpeakers(m_clip->singerInfo().speakers());
    m_speakerMixView->setSpeakerMixData(m_clip->speakerMixData());
}

QList<DrawCurve *> ParamEditorItem::getDrawCurves(const QList<Curve *> &curves) {
    QList<DrawCurve *> result;
    for (const auto curve : curves)
        if (curve->type() == Curve::Draw)
            MathUtils::binaryInsert(result, static_cast<DrawCurve *>(curve));
    return result;
}

QList<AnchorCurve *> ParamEditorItem::getAnchorCurves(const QList<Curve *> &curves) {
    QList<AnchorCurve *> result;
    for (auto *curve : curves) {
        if (curve->type() == Curve::Anchor)
            MathUtils::binaryInsert(result, static_cast<AnchorCurve *>(curve));
    }
    return result;
}

bool ParamEditorItem::beginAnchorEditSession() {
    if (!m_clip || m_speakerMixMode)
        return false;
    if (m_anchorSessionId != 0)
        return true;
    if (editSessionManager->hasActiveTransaction())
        return false;
    m_anchorSessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Param, m_clip->id(), {}, {}, {}, {m_foregroundParam});
    if (m_anchorSessionId != 0)
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
    return m_anchorSessionId != 0;
}

void ParamEditorItem::publishAnchors(const QList<AnchorCurve *> &curves) {
    if (!m_clip || m_speakerMixMode)
        return;
    const auto *param = m_clip->params.getParamByName(m_foregroundParam);
    auto edited = AnchorEditor::replaceAnchors(param->curves(Param::Edited), curves);
    clipController->onParamEdited(m_foregroundParam, edited);
    qDeleteAll(edited);
}

void ParamEditorItem::finishAnchorEditSession(const AnchorEditor::EditFinishReason reason) {
    const auto sessionId = m_anchorSessionId;
    m_anchorSessionId = 0;
    if (sessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == sessionId) {
        editSessionManager->endTransaction(sessionId,
                                           reason == AnchorEditor::EditFinishReason::Commit
                                               ? EditSessionEndReason::Commit
                                               : EditSessionEndReason::Discard);
    }
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

void ParamEditorItem::onAnchorStateChanged() {
    if (m_renderedAnchorRevision != m_anchorController.curveRevision()) {
        m_renderedAnchorRevision = m_anchorController.curveRevision();
        m_foreground->loadAnchorEdited(m_anchorController.curves());
    }
    requestDrawing();
}

void ParamEditorItem::refreshCurveTransformMode() {
    std::optional<CurveTransform::Kind> kind;
    if (m_editMode == ParamEditorEditMode::Shape)
        kind = CurveTransform::Kind::Shape;
    else if (m_editMode == ParamEditorEditMode::Scale)
        kind = CurveTransform::Kind::Scale;

    std::function<double(int)> tickToMilliseconds;
    if (kind) {
        tickToMilliseconds = [this](const int localTick) {
            const auto clipStart = m_clip ? m_clip->start() : 0;
            return appModel->tickToMs(clipStart + localTick);
        };
    }
    m_foreground->setCurveTransformMode(kind, std::move(tickToMilliseconds));
}

void ParamEditorItem::showAnchorContextMenu(const QPointF scenePos, const QPoint screenPos) {
    AnchorEditor::MenuInfo info;
    if (!m_anchorController.prepareMenu(scenePos, info))
        return;

    auto actions = std::make_unique<Menu>(m_popupParent);
    auto &menu = *actions;
    auto *linear = menu.addAction(QCoreApplication::translate("ParamEditorGraphicsView", "Linear"));
    linear->setCheckable(true);
    linear->setChecked(!info.mixedInterpolation && info.interpolation == AnchorNode::Linear);
    linear->setEnabled(info.interpolationEnabled);
    connect(linear, &QAction::triggered, this,
            [this] { m_anchorController.setSelectedInterpolation(AnchorNode::Linear); });

    auto *hermite =
        menu.addAction(QCoreApplication::translate("ParamEditorGraphicsView", "Hermite"));
    hermite->setCheckable(true);
    hermite->setChecked(!info.mixedInterpolation && info.interpolation == AnchorNode::Hermite);
    hermite->setEnabled(info.interpolationEnabled);
    connect(hermite, &QAction::triggered, this,
            [this] { m_anchorController.setSelectedInterpolation(AnchorNode::Hermite); });

    auto *interpolationGroup = new QActionGroup(&menu);
    interpolationGroup->setExclusive(true);
    interpolationGroup->addAction(linear);
    interpolationGroup->addAction(hermite);

    menu.addSeparator();
    auto *remove =
        menu.addAction(QCoreApplication::translate("ParamEditorGraphicsView", "&Delete"));
    remove->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
    connect(remove, &QAction::triggered, this,
            [this] { m_anchorController.deleteSelectedNodes(); });
    // Popup activation must preserve the selection used by the menu actions.
    m_anchorContextMenu = actions.get();
    EditorContextMenuPresenter::popup(std::move(actions), this, screenPos);
}
