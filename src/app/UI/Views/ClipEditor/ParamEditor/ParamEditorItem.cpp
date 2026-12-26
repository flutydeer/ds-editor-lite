#include "ParamEditorItem.h"
#include "ParamCurveEditor.h"
#include "UI/Views/Common/EditorSceneNodes.h"
#include "SpeakerMixEditorView.h"
#include "Global/AppGlobal.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/EditorViewportScale.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Controls/WheelInputController.h>
#include <lite/Support/ObjectContext.h>

#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

ParamEditorItem::ParamEditorItem(const ParamProperties &foreground,
                                 const ParamProperties &background, QQuickItem *parent)
    : PixelAlignedItem(parent), m_context(SingletonRegistry::current()),
      m_curves(new ParamCurveEditor(*this, foreground, background)),
      m_speakerMixView(new SpeakerMixEditorView(this)), m_targetEditor(m_curves),
      m_font(QGuiApplication::font()) {
    ObjectContext::bind(this);
    setFlag(ItemIsFocusScope);
    m_playbackLine = new EditorPlayheadItem(this);
    m_lastPlaybackLine = new PreviousPlaybackLine(this);
    setClip(true);
    setFlag(ItemHasContents);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setFocus(true);
    m_speakerMixView->setVisible(false);
    m_lastPlaybackLine->setZ(1);
    m_playbackLine->setZ(2);
    connect(m_curves, &ParamCurveEditor::drawingChanged, this, &ParamEditorItem::requestDrawing);
    connect(m_curves, &ParamCurveEditor::horizontalPanRequested, this,
            &ParamEditorItem::edgeScrollRequested);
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
    if (m_curves->editing())
        m_curves->interruptPointer();
}

void ParamEditorItem::observeWindow(QQuickWindow *target) {
    disconnect(m_windowActivation);
    if (target) {
        m_windowActivation = connect(target, &QWindow::activeChanged, this, [this, target] {
            if (!target->isActive())
                interruptPointer();
        });
    }
}

void ParamEditorItem::refreshTheme() {
    const auto *theme = ThemeManager::instance();
    m_canvasColor = theme->semanticColor(ThemeToken::EditorCanvas);
    m_playheadColor = theme->semanticColor(ThemeToken::EditorPlayhead);
    m_lastPlayheadColor = theme->semanticColor(ThemeToken::EditorLastPlayhead);
    m_curves->refreshTheme(*theme);
    updatePlayheads();
    requestDrawing();
}

ParamCurveModel *ParamEditorItem::foregroundLayer() const {
    return m_curves->foregroundLayer();
}

void ParamEditorItem::setTrackColorIndex(int index) {
    m_curves->setTrackColorIndex(index);
}

void ParamEditorItem::setCanvasFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        requestDrawing();
    }
}

void ParamEditorItem::requestDrawing() {
    m_drawingDirty = true;
    polish();
    update();
}

void ParamEditorItem::updatePolish() {
    // Only time shares a coordinate system with the piano roll. Keep values
    // fixed relative to the panel when its vertical position changes.
    const auto dpr = ParamEditorRaster::scale(window());
    const auto target = clipRect();
    const QPointF phase(-target.x() * dpr, 0);
    // Moving between screens can change the playhead width without shifting the origin.
    if (m_pixelPhase != phase || m_raster.image().devicePixelRatio() != dpr) {
        m_pixelPhase = phase;
        m_speakerMixView->setPixelPhase(phase);
        updatePlayheads();
        m_drawingDirty = true;
    }
    if (m_target != target) {
        if (m_target.size() != target.size())
            m_drawingDirty = true;
        m_target = target;
        update();
    }
    if (!m_drawingDirty)
        return;
    const SingletonRegistry::Scope scope(m_context);
    m_drawingDirty = false;
    m_curves->render(m_raster, (target.size() * dpr).toSize(), dpr, m_pixelPhase, m_canvasColor,
                     m_font);
}

QSGNode *ParamEditorItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    return EditorImageNode::sync(old, *window(), m_raster.image(), m_target);
}

double ParamEditorItem::pixelsPerTick() const {
    return m_scaleX * ClipEditorGlobal::pixelsPerQuarterNote / AppGlobal::ticksPerQuarterNote;
}

QRectF ParamEditorItem::visibleRect() const {
    return {m_scroll, 0, width(), height()};
}

void ParamEditorItem::updateViewport() {
    if (m_clip && !m_followsTimeViewport)
        m_scroll =
            std::clamp(m_scroll, 0.0, std::max(0.0, tickToSceneX(m_clip->length()) - width()));
    const auto visible = visibleRect();
    m_curves->setViewport(visible, pixelsPerTick());
    m_speakerMixView->setSize(size());
    m_speakerMixView->setViewport(visible.left(), pixelsPerTick());
    updatePlayheads();
    requestDrawing();
}

void ParamEditorItem::syncTimeViewport(double scale, double offset) {
    // The piano roll owns the time range, including its trailing space and rebound.
    m_followsTimeViewport = true;
    if (m_scaleX == scale && m_scroll == offset)
        return;
    m_scaleX = scale;
    m_scroll = offset;
    updateViewport();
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
    m_followsTimeViewport = false;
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
    const auto dpr = ParamEditorRaster::scale(window());
    const auto x = tickToSceneX(m_playbackTick - m_offset) - m_scroll;
    m_playbackLine->setX(-m_pixelPhase.x() / dpr);
    m_playbackLine->place(x * dpr + m_pixelPhase.x(), size(), dpr, m_playheadColor);
    m_lastPlaybackLine->setLine(tickToSceneX(m_lastPlaybackTick - m_offset) - m_scroll, height(),
                                m_lastPlayheadColor, m_pixelPhase);
}

void ParamEditorItem::geometryChange(const QRectF &current, const QRectF &previous) {
    PixelAlignedItem::geometryChange(current, previous);
    if (current.size() != previous.size())
        updateViewport();
}

void ParamEditorItem::itemChange(ItemChange change, const ItemChangeData &data) {
    PixelAlignedItem::itemChange(change, data);
    if (change == ItemTransformHasChanged)
        polish();
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange)
        requestDrawing();
    if ((change == ItemVisibleHasChanged && !data.boolValue) ||
        (change == ItemSceneChange && !data.window))
        interruptPointer();
}

void ParamEditorItem::mousePressEvent(QMouseEvent *event) {
    m_targetEditor->mousePressEvent(event);
}

void ParamEditorItem::mouseMoveEvent(QMouseEvent *event) {
    m_targetEditor->mouseMoveEvent(event);
}

void ParamEditorItem::mouseReleaseEvent(QMouseEvent *event) {
    m_targetEditor->mouseReleaseEvent(event);
}

void ParamEditorItem::mouseDoubleClickEvent(QMouseEvent *event) {
    m_targetEditor->mouseDoubleClickEvent(event);
}

void ParamEditorItem::mouseUngrabEvent() {
    m_targetEditor->mouseUngrabEvent();
}

void ParamEditorItem::leaveCanvas() {
    m_targetEditor->clearHover();
}

void ParamEditorItem::hoverEnterEvent(QHoverEvent *event) {
    hoverMoveEvent(event);
}

void ParamEditorItem::hoverMoveEvent(QHoverEvent *event) {
    m_targetEditor->hoverAt(event->position(), event->globalPosition());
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
    else if (event->modifiers() == Qt::ShiftModifier ||
             (event->modifiers() == Qt::NoModifier && WheelInput::isDirectScroll(event)))
        emit wheelHorScroll(event);
    else {
        event->ignore();
        return;
    }
    event->accept();
}

void ParamEditorItem::interruptPointer() {
    const SingletonRegistry::Scope scope(m_context);
    m_targetEditor->interruptPointer();
}

void ParamEditorItem::keyPressEvent(QKeyEvent *event) {
    if (m_targetEditor->handleEditorKey(event->key(), true))
        event->accept();
    else
        QQuickItem::keyPressEvent(event);
}

bool ParamEditorItem::event(QEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    if (event->type() == QEvent::ContextMenu) {
        auto *menu = static_cast<QContextMenuEvent *>(event);
        const bool keyboard = menu->reason() == QContextMenuEvent::Keyboard;
        const auto position = keyboard ? QPointF(menu->pos()) : mapFromScene(menu->pos());
        if (!keyboard && !contains(position)) {
            menu->ignore();
            return false;
        }
        m_targetEditor->showContextMenu(position, menu->globalPos());
        menu->accept();
        return true;
    }
    if (event->type() == QEvent::ShortcutOverride &&
        m_targetEditor->handleEditorKey(static_cast<QKeyEvent *>(event)->key(), false)) {
        event->accept();
        return true;
    }
    return PixelAlignedItem::event(event);
}

void ParamEditorItem::setDataContext(SingingClip *clip) {
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    m_clip = clip;
    m_offset = clip ? clip->start() : 0;
    m_curves->setDataContext(clip);
    m_speakerMixView->setDataContext(clip);
    setEnabled(clip != nullptr);
    if (clip)
        connect(clip, &SingingClip::propertyChanged, this, &ParamEditorItem::onClipPropertyChanged);
    updateViewport();
}

void ParamEditorItem::onClipPropertyChanged() {
    m_offset = m_clip->start();
    updateViewport();
}

bool ParamEditorItem::fingerEditingEnabled() const {
    return m_targetEditor->fingerEditingEnabled();
}

EditorPenEraser ParamEditorItem::penEraserAction() const {
    return m_targetEditor->penEraserAction();
}

void ParamEditorItem::beginPenEraserStroke() {
    m_curves->beginPenEraserStroke();
}

void ParamEditorItem::endPenEraserStroke() {
    m_curves->endPenEraserStroke();
}

void ParamEditorItem::discardAction() {
    m_targetEditor->discardAction();
}

void ParamEditorItem::commitAction() {
    m_targetEditor->commitAction();
}

void ParamEditorItem::deleteSelection() {
    m_targetEditor->deleteSelection();
}

void ParamEditorItem::setEditMode(ParamEditorEditMode mode) {
    m_curves->setEditMode(mode);
}

ParamEditorEditMode ParamEditorItem::editMode() const {
    return m_curves->editMode();
}

std::pair<double, double> ParamEditorItem::normalizedValueViewport() const {
    return foregroundLayer()->normalizedValueViewport();
}

bool ParamEditorItem::setValueViewport(double centerRatio, double verticalScale) {
    return m_targetEditor->setValueViewport(centerRatio, verticalScale);
}

void ParamEditorItem::setForegroundBaseCurveVisible(bool visible) {
    foregroundLayer()->setBaseCurveVisible(visible);
}

void ParamEditorItem::setBackgroundBaseCurveVisible(bool visible) {
    m_curves->setBackgroundBaseCurveVisible(visible);
}

void ParamEditorItem::setForeground(ParamInfo::Name name, const ParamProperties &properties) {
    m_targetEditor->clearHover();
    m_targetEditor->discardAction();
    if (name == ParamInfo::SpeakerMix) {
        m_curves->clearForeground();
        m_targetEditor = m_speakerMixView;
        m_speakerMixView->setVisible(true);
    } else {
        m_speakerMixView->setVisible(false);
        m_targetEditor = m_curves;
        m_curves->setForeground(name, properties);
    }
    requestDrawing();
}

void ParamEditorItem::setBackground(ParamInfo::Name name, const ParamProperties &properties) {
    m_curves->setBackground(name, properties);
}
