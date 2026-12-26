#include "PianoRollCanvasItem.h"
#include "PianoRollController.h"
#include "UI/Controls/PianoPaintUtils.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/Common/EditorScrollBars.h"
#include "NoteHandleGeometry.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/Support/ObjectContext.h>
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QThread>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHoverEvent>
#include <QQuickWindow>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace ClipEditorGlobal;

PianoRollCanvasItem::PianoRollCanvasItem(QQuickItem *parent)
    : EditorCanvasItem(parent), EditorTouchTarget(this), m_context(SingletonRegistry::current()) {
    ObjectContext::bind(this);
    d = std::make_unique<PianoRollController>(this);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setFocusPolicy(Qt::StrongFocus);
    d->touchController = new EditorTouchController(this, this);
    d->penController = new EditorPenController(this, this);

    d->renderer.applyTheme();
    ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                           [this] { d->renderer.applyTheme(); });
    auto &engine = sharedEditorQmlEngine();
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this,
            [this] { setCanvasFont(QGuiApplication::font()); });
    connect(&engine, &EditorQmlEngine::languageChanged, this, [this] {
        emit accessibleContentChanged();
        requestSnapshot();
    });
    watchWindow(window());

    ObjectContext::connect(appStatus, &AppStatus::pianoRollQuantizeChanged, this,
                           [this] { d->scene.scheduleSnapshot(); });
    const auto updateSelection = [this](const QList<int> &selection) {
        d->notes.synchronizeSelection(selection);
    };
    updateSelection(appStatus->selectedNotes.get());
    ObjectContext::connect(appStatus, &AppStatus::noteSelectionChanged, this,
                           [this, updateSelection](const QList<int> &selection) {
                               updateSelection(selection);
                               emit accessibleContentChanged();
                               d->scene.scheduleSnapshot();
                           });
    ObjectContext::connect(appModel, &AppModel::timelineChanged, this, [this] {
        emit accessibleContentChanged();
        d->pitch.sourceChanged();
        d->updateAutoPageTurnAvailability();
        d->scene.scheduleSnapshot();
    });
    // Ctrl pressed or released mid-gesture has to reach the preview even when
    // the canvas does not hold the keyboard focus.
    m_modifierWatcher =
        new EditorModifierWatcher(this, [this](const Qt::KeyboardModifiers modifiers) {
            const SingletonRegistry::Scope scope(m_context);
            d->notes.onModifierChange(modifiers);
        });
    m_modifierWatcher->setEnabled(true);
    QAccessible::installActivationObserver(this);
    accessibilityActiveChanged(QAccessible::isActive());
    createScrollBars().bind(*this);
}

PianoRollCanvasItem::~PianoRollCanvasItem() {
    QAccessible::removeActivationObserver(this);
    const SingletonRegistry::Scope scope(m_context);
    watchWindow(nullptr);
    m_modifierWatcher->setEnabled(false);
    d->text.inlineEditor->cancel();
    d->notes.cancel();
    d->pitch.cancelPitchEdit(false);
    d->pitch.cancelPitchTransform(false);
    d->pitch.anchorController.cancel();
    d.reset();
}

void PianoRollCanvasItem::accessibilityActiveChanged(bool active) {
    if (!active)
        return;
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(
            this, [this] { accessibilityActiveChanged(true); }, Qt::QueuedConnection);
        return;
    }
    if (m_accessibility)
        return;
    auto *engine = qmlEngine(this);
    if (!engine)
        engine = &sharedEditorQmlEngine();
    QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/PianoRollAccessibility.qml")));
    m_accessibility = component.createWithInitialProperties({
        {"canvas", QVariant::fromValue<QQuickItem *>(this)}
    });
    if (m_accessibility)
        m_accessibility->setParent(this);
    else
        qWarning().noquote() << component.errorString();
}

QString PianoRollCanvasItem::accessibleLabel() const {
    return d && d->scene.clip && !d->scene.clip->name().isEmpty()
               ? tr("Piano roll, %1").arg(d->scene.clip->name())
               : tr("Piano roll");
}

QString PianoRollCanvasItem::accessibleDescription() const {
    if (!d || !d->scene.clip)
        return tr("No singing clip selected");
    const SingletonRegistry::Scope scope(m_context);
    const Note *selected = nullptr;
    int count = 0;
    for (const auto id : appStatus->selectedNotes.get()) {
        if (const auto *note = d->scene.clip->findNoteById(id)) {
            selected = note;
            ++count;
        }
    }
    if (!selected)
        return tr("%n note(s)", nullptr, d->scene.clip->notes().count());
    if (count > 1)
        return tr("%n selected note(s)", nullptr, count);
    const auto pitch = PianoPaintUtils::noteName(selected->keyIndex());
    const auto position =
        appModel->timeline().getBarBeatTickTime(d->scene.clip->start() + selected->localStart());
    const auto pronunciation = selected->pronunciation().result();
    if (!pronunciation.isEmpty() && pronunciation != selected->lyric())
        return tr("%1, %2, pronounced %3, at %4")
            .arg(pitch, selected->lyric(), pronunciation, position);
    return tr("%1, %2, at %3").arg(pitch, selected->lyric(), position);
}

void PianoRollCanvasItem::setDataContext(SingingClip *clip) {
    const SingletonRegistry::Scope scope(m_context);
    d->setDataContext(clip);
}

void PianoRollCanvasItem::setTrackColorIndex(const int index) {
    d->setTrackColorIndex(index);
}

double PianoRollCanvasItem::startTick() const {
    return d->scene.startTick();
}

double PianoRollCanvasItem::endTick() const {
    return d->scene.endTick();
}

double PianoRollCanvasItem::topKeyIndex() const {
    return d->scene.topKeyIndex();
}

double PianoRollCanvasItem::bottomKeyIndex() const {
    return d->scene.bottomKeyIndex();
}

double PianoRollCanvasItem::centerKeyIndex() const {
    return d->scene.centerKeyIndex();
}

double PianoRollCanvasItem::scaleX() const {
    return d->scene.horizontalScale();
}

double PianoRollCanvasItem::scaleY() const {
    return d->scene.verticalScale();
}

int PianoRollCanvasItem::horizontalBarValue() const {
    return d->horizontalBarValue();
}

PianoRollViewState PianoRollCanvasItem::viewState() const {
    const auto origin = d->scene.clip ? d->scene.clip->start() : 0;
    const auto center = d->pendingCenter.value_or(
        QPointF(origin + d->scene.viewport.state().centerTick, centerKeyIndex()));
    const auto scale = d->pendingScale.value_or(QPointF(scaleX(), scaleY()));
    return {center.x(), center.y(), scale.x(), scale.y(), d->scene.editMode};
}

bool PianoRollCanvasItem::centerAt(const double tick, const double keyIndex) {
    return d->centerAt(tick, keyIndex);
}

bool PianoRollCanvasItem::setViewScale(const double horizontalScale, const double verticalScale) {
    return d->setViewScale(horizontalScale, verticalScale);
}

HistoryFocusVisibility PianoRollCanvasItem::focusVisibility(const HistoryFocus &focus) const {
    return d->focusVisibility(focus);
}

bool PianoRollCanvasItem::revealFocus(const HistoryFocus &focus, const bool animated) {
    return d->revealFocus(focus, animated);
}

void PianoRollCanvasItem::stopTouchViewportAnimation() {
    d->wheel.stop();
    d->scene.viewport.stopAnimation();
}

Qt::Orientations PianoRollCanvasItem::panTouchViewportBy(QPointF deltaPixels,
                                                         Qt::ScrollPhase phase) {
    return d->scene.viewport.panBy(-deltaPixels, phase);
}

bool PianoRollCanvasItem::panTimeBy(double delta, Qt::ScrollPhase phase) {
    d->wheel.stop();
    const auto blocked = panTouchViewportBy({delta, 0}, phase);
    return !blocked.testFlag(Qt::Horizontal);
}

void PianoRollCanvasItem::zoomTouchViewportBy(const double horizontalFactor,
                                              const double verticalFactor, const QPointF &anchor) {
    const auto horizontal = d->scene.viewport.boundedScale(
        Qt::Horizontal, d->scene.viewport.horizontalScale() * horizontalFactor);
    const auto vertical = d->scene.viewport.boundedScale(
        Qt::Vertical, d->scene.viewport.verticalScale() * verticalFactor);
    d->scene.viewport.setScale(horizontal, vertical, anchor);
}

EditorTouchTarget::ContentHit
    PianoRollCanvasItem::touchContentAt(const QPointF &viewportPosition) const {
    if (!d->scene.clip)
        return ContentHit::None;
    // Under the affordance, the left/right bands of the note wearing the ring are
    // its exclusive grab targets: if the content test lands on a neighbour
    // covering the band (its body or pronunciation label) first, the one-finger
    // drag is judged Unselected and degrades into a pan. A band hit is always the
    // exactly-selected note, so report it as draggable straight away.
    // The incoming contact owns this hit even if a precise pointer cleared the
    // ring between contacts. The synthetic press latches its visible state.
    if (const auto *framed = d->notes.framedNote(true);
        framed &&
        NoteHandleGeometry::sideBandContains(d->scene.noteViewportRect(framed), viewportPosition))
        return ContentHit::Selected;
    const auto *note = d->notes.noteForSelectionAt(viewportPosition);
    if (!note)
        return ContentHit::None;
    // An explicitly picked tool owns every note it can reach, the same way it
    // owns the blank canvas. Only plain Select makes a finger select a note
    // before it may move or resize it, which is what keeps a scrolling finger
    // from dragging whatever note it happened to land on.
    if (d->scene.editMode != Select)
        return ContentHit::Selected;
    return d->notes.selected(note->id()) ? ContentHit::Selected : ContentHit::Unselected;
}

EditorTouchTarget::BlankDragAction PianoRollCanvasItem::touchBlankDragAction() const {
    // An explicitly picked tool always wins: draw, erase, split, interval
    // select and every pitch tool keep meaning exactly what they mean with a
    // mouse. Plain Select owns no blank canvas, so a finger scrolls there, and
    // creating a note needs the draw tool just like it does with a mouse.
    if (!d->scene.clip || d->scene.editMode == Select)
        return BlankDragAction::Pan;
    return BlankDragAction::SyntheticMouse;
}

bool PianoRollCanvasItem::touchFingerEdits() const {
    // The finger editing preference only affects pitch tools. Select already
    // scrolls on blank space, and note tools use drags to edit notes.
    // Read per gesture, so the setting takes effect on the next one.
    if (!d->scene.clip || !EditorViewGlobal::isPitchEditMode(d->scene.editMode))
        return true;
    return appOptions->general()->drawParamWithFinger;
}

void PianoRollCanvasItem::cancelTouchPointerInteraction() {
    d->abortPointerInteractions();
}

bool PianoRollCanvasItem::touchRelayTextBegin(const QPointF &viewportPosition) {
    if (!d->text.inlineEditor || !d->text.inlineEditor->isEditing())
        return false;
    if (!inlineEditorContains(viewportPosition))
        return false;
    return d->text.inlineEditor->relayTouchBegin(mapToGlobal(viewportPosition));
}

void PianoRollCanvasItem::touchRelayTextMove(const QPointF &viewportPosition) {
    if (d->text.inlineEditor)
        d->text.inlineEditor->relayTouchMove(mapToGlobal(viewportPosition));
}

void PianoRollCanvasItem::touchRelayTextEnd(const QPointF &viewportPosition) {
    if (d->text.inlineEditor)
        d->text.inlineEditor->relayTouchEnd(mapToGlobal(viewportPosition));
}

void PianoRollCanvasItem::touchRelayTextCancel() {
    if (d->text.inlineEditor)
        d->text.inlineEditor->relayTouchCancel();
}

EditorPenEraser PianoRollCanvasItem::penEraserAction() const {
    return d->scene.penEraserAction();
}

void PianoRollCanvasItem::setEditMode(const PianoRollEditMode mode) {
    d->text.hideHoverToolTips();
    if (d->scene.editMode != mode) {
        setCursor(Qt::ArrowCursor);
        d->disarmEdgeAutoScroll();
        d->notes.cancel();
        d->text.finishInlineEditing();
        d->pitch.cancelPitchEdit();
        d->pitch.cancelPitchTransform();
        if (d->scene.editMode == EditPitchAnchor)
            d->pitch.anchorController.setEditActive(false);
        if (d->scene.editMode == SplitNote)
            d->notes.clearSplitPreview();
        if (mode == EditPitchAnchor) {
            d->pitch.loadAnchorCurvesFromModel();
            d->pitch.anchorController.setEditActive(true);
        }
    }
    d->scene.editMode = mode;
    if (mode == ModulatePitch)
        d->pitch.reloadPitchTransformSource();
    d->scene.scheduleSnapshot();
}

void PianoRollCanvasItem::onWheelHorScale(QWheelEvent *event) {
    d->horizontalScale(event);
}

void PianoRollCanvasItem::onWheelVerScale(QWheelEvent *event) {
    d->verticalScale(event);
}

void PianoRollCanvasItem::onWheelHorScroll(QWheelEvent *event) {
    d->horizontalScroll(event);
}

void PianoRollCanvasItem::onWheelVerScroll(QWheelEvent *event) {
    d->verticalScroll(event);
}

void PianoRollCanvasItem::setHorizontalBarValue(const int value) {
    d->setHorizontalBarValue(value);
}

void PianoRollCanvasItem::setAutoPageTurn(const bool enabled) {
    d->setAutoPageTurn(enabled);
}

void PianoRollCanvasItem::setPlaybackPosition(const double tick) {
    d->setPlaybackPosition(tick);
}

void PianoRollCanvasItem::setLastPlaybackPosition(const double tick) {
    d->scene.lastPlaybackPosition = tick;
    d->scene.scheduleSnapshot();
}

bool PianoRollCanvasItem::presented() const {
    return m_presentationEnabled && quickItemWindowVisible(this);
}

bool PianoRollCanvasItem::inlineEditorContains(const QPointF &position) const {
    return d && d->text.inlineEditor && d->text.inlineEditor->contains(mapToGlobal(position));
}

QSizeF PianoRollCanvasItem::scrollContentSize() const {
    return d->scene.scrollContentSize();
}

QPointF PianoRollCanvasItem::scrollOffset() const {
    return d->scene.viewport.offset();
}

QSizeF PianoRollCanvasItem::scrollSteps() const {
    return {qreal(std::max(1, qFloor(width() / 10.0))),
            std::max(1.0, noteHeight * d->scene.verticalScale())};
}

void PianoRollCanvasItem::setScrollOffset(const QPointF &offset) {
    const SingletonRegistry::Scope scope(m_context);
    d->wheel.stop();
    d->scene.viewport.setOffset(offset);
}

bool PianoRollCanvasItem::isHorizontalTouchNavigationActive() const {
    return d && d->touchController && d->touchController->isHorizontalNavigationActive();
}

bool PianoRollCanvasItem::routePointerInput(QEvent *event) {
    if (!d || !d->penController)
        return false;
    const SingletonRegistry::Scope scope(m_context);
    if (d->penController->handleEvent(event) || d->touchController->handleEvent(event) ||
        d->wheel.handleTouchpadEvent(event))
        return true;
    if (d->scene.clip && event->type() == QEvent::NativeGesture &&
        d->wheel.handleNativeGesture(static_cast<QNativeGestureEvent *>(event))) {
        event->accept();
        return true;
    }
    return false;
}

bool PianoRollCanvasItem::event(QEvent *event) {
    if (!d || !d->penController)
        return EditorCanvasItem::event(event);
    const SingletonRegistry::Scope scope(m_context);
    const auto type = event->type();
    if (type == QEvent::HoverMove || type == QEvent::HoverEnter || type == QEvent::HoverLeave ||
        (type == QEvent::MouseMove &&
         static_cast<QMouseEvent *>(event)->buttons() == Qt::NoButton)) {
        // A scene update can report the stationary system cursor during a grabbed drag.
        if (d->primaryPointerDown || d->pitch.pitchEditing() ||
            d->touchController->isGestureActive() || d->penController->isStrokeActive()) {
            event->accept();
            return true;
        }
    }
    if (routePointerInput(event))
        return true;
    if (d->scene.clip && d->scene.editMode == EditPitchAnchor &&
        event->type() == QEvent::ShortcutOverride &&
        AnchorEditor::AnchorEditController::handlesKey(static_cast<QKeyEvent *>(event)->key())) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::WindowDeactivate)
        interruptNavigation();
    if (event->type() == QEvent::ContextMenu)
        return showContextMenu(static_cast<QContextMenuEvent *>(event));
    return EditorCanvasItem::event(event);
}

void PianoRollCanvasItem::interruptNavigation() {
    if (!d || !d->penController)
        return;
    const SingletonRegistry::Scope scope(m_context);
    d->touchController->cancel();
    d->penController->interrupt();
    d->wheel.cancelGesture();
    d->scene.viewport.stopAnimation();
    d->abortPointerInteractions();
}

void PianoRollCanvasItem::watchWindow(QQuickWindow *quick) {
    disconnect(m_visibility);
    disconnect(m_activation);
    if (m_watchedWindow)
        m_watchedWindow->removeEventFilter(this);
    m_watchedWindow = quick;
    if (!quick)
        return;
    quick->installEventFilter(this);
    if (auto *display = quickItemWindow(this)) {
        m_visibility =
            ObjectContext::connect(display, &QWindow::visibleChanged, this, [this](bool visible) {
                if (visible && presented())
                    d->show();
                else if (!visible) {
                    d->text.inlineEditor->cancel();
                    interruptNavigation();
                }
            });
        m_activation =
            ObjectContext::connect(display, &QWindow::activeChanged, this, [this, display] {
                if (!display->isActive())
                    interruptNavigation();
            });
    }
}

bool PianoRollCanvasItem::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_watchedWindow && d && d->penController) {
        if (m_presentationEnabled &&
            (handleScrollBarEvent(event) || d->penController->handleWindowTablet(*this, event)))
            return true;
    }
    return EditorCanvasItem::eventFilter(watched, event);
}

void PianoRollCanvasItem::setPresentationEnabled(bool enabled) {
    const SingletonRegistry::Scope scope(m_context);
    m_presentationEnabled = enabled;
    if (enabled) {
        watchWindow(window());
        if (presented())
            d->show();
        requestSnapshot();
    } else {
        d->text.inlineEditor->cancel();
        interruptNavigation();
    }
    d->updateAutoPageTurnAvailability();
}

void PianoRollCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    EditorCanvasItem::itemChange(change, data);
    if (!d || !d->text.inlineEditor)
        return;
    const SingletonRegistry::Scope scope(m_context);
    if (change == ItemSceneChange) {
        d->text.inlineEditor->cancel();
        interruptNavigation();
        watchWindow(data.window);
        if (presented())
            d->show();
    } else if (change == ItemVisibleHasChanged) {
        if (data.boolValue && presented())
            d->show();
        else if (!data.boolValue) {
            d->text.inlineEditor->cancel();
            interruptNavigation();
        }
    } else if (change == ItemDevicePixelRatioHasChanged) {
        d->renderer.clearGlyphs();
        requestSnapshot();
    } else if (change == ItemTransformHasChanged) {
        requestSnapshot();
    }
}

void PianoRollCanvasItem::geometryChange(const QRectF &next, const QRectF &previous) {
    EditorCanvasItem::geometryChange(next, previous);
    if (d && d->text.inlineEditor && next.size() != previous.size()) {
        const SingletonRegistry::Scope scope(m_context);
        d->resize();
    }
}

void PianoRollCanvasItem::updatePolish() {
    const SingletonRegistry::Scope scope(m_context);
    EditorCanvasItem::updatePolish();
}

void PianoRollCanvasItem::mouseUngrabEvent() {
    // Quick also releases the grab after an ordinary click. An anchor curve
    // can span several clicks, so a completed click leaves its preview open.
    if (d && (d->primaryPointerDown || d->notes.active() || d->pitch.pointerDown()))
        d->abortPointerInteractions();
    EditorCanvasItem::mouseUngrabEvent();
}

void PianoRollCanvasItem::wheelEvent(QWheelEvent *event) {
    d->text.hideHoverToolTips();
    if (!d->wheel.handleWheel(event))
        EditorCanvasItem::wheelEvent(event);
}

void PianoRollCanvasItem::mousePressEvent(QMouseEvent *event) {
    d->scene.lastPointerPosition = event->position();
    d->wheel.stop();
    d->scene.viewport.stopAnimation();
    forceActiveFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::LeftButton) {
        d->primaryPointerDown = true;
        d->prepareEdgeAutoScroll(event->position());
    }
    d->mousePress(event);
    event->accept();
}

void PianoRollCanvasItem::mouseMoveEvent(QMouseEvent *event) {
    d->scene.lastPointerPosition = event->position();
    d->mouseMove(event);
    d->updateEdgeAutoScrollState(event->position());
    event->accept();
}

void PianoRollCanvasItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton)
        d->primaryPointerDown = false;
    d->scene.lastPointerPosition = event->position();
    d->mouseRelease(event);
    d->disarmEdgeAutoScroll();
    event->accept();
}

void PianoRollCanvasItem::mouseDoubleClickEvent(QMouseEvent *event) {
    d->scene.lastPointerPosition = event->position();
    d->text.hideHoverToolTips();
    if (d->scene.clip && d->scene.editMode == EditPitchAnchor &&
        event->button() == Qt::LeftButton) {
        d->primaryPointerDown = true;
        forceActiveFocus(Qt::MouseFocusReason);
        d->prepareEdgeAutoScroll(event->position());
        d->pitch.anchorController.doubleClickAt(d->scene.scenePositionAt(event->position()),
                                                event->button());
        event->accept();
        return;
    }
    const auto supportsInlineEditing = d->scene.editMode == Select ||
                                       d->scene.editMode == IntervalSelect ||
                                       d->scene.editMode == DrawNote;
    if (d->scene.clip && supportsInlineEditing && event->button() == Qt::LeftButton) {
        d->primaryPointerDown = false;
        d->notes.cancel();
        if (auto *note = d->notes.pronunciationAt(event->position())) {
            d->text.startPronunciationEdit(note);
            event->accept();
            return;
        }
        if (auto *note = d->notes.noteAt(event->position())) {
            d->text.startLyricEdit(note);
            event->accept();
            return;
        }
        if (d->scene.editMode == Select) {
            d->primaryPointerDown = true;
            d->notes.beginDrawNote(event->position());
            d->prepareEdgeAutoScroll(event->position());
            event->accept();
            return;
        }
    }
    EditorCanvasItem::mouseDoubleClickEvent(event);
}

void PianoRollCanvasItem::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape)
        d->disarmEdgeAutoScroll();
    if (d->scene.editMode == EditPitchAnchor && d->pitch.keyPressAnchor(event)) {
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (d->pitch.pitchTransformActive()) {
            d->pitch.cancelPitchTransform();
            event->accept();
            return;
        }
        if (d->pitch.pitchEditing()) {
            d->pitch.cancelPitchEdit();
            event->accept();
            return;
        }
        d->notes.cancel();
        event->accept();
        return;
    }
    EditorCanvasItem::keyPressEvent(event);
}

void PianoRollCanvasItem::hoverEnterEvent(QHoverEvent *event) {
    hoverMoveEvent(event);
}

void PianoRollCanvasItem::hoverMoveEvent(QHoverEvent *event) {
    if (d->primaryPointerDown || d->pitch.pitchEditing() || d->touchController->isGestureActive()) {
        event->accept();
        return;
    }
    const auto point = event->position();
    QMouseEvent move(QEvent::MouseMove, point, mapToScene(point), mapToGlobal(point), Qt::NoButton,
                     Qt::NoButton, event->modifiers(), event->pointingDevice());
    move.setTimestamp(event->timestamp());
    d->scene.lastPointerPosition = point;
    d->mouseMove(&move);
    event->accept();
}

void PianoRollCanvasItem::clearPointerHover() {
    const SingletonRegistry::Scope scope(m_context);
    unsetCursor();
    d->pitch.setPitchTransformHover(-1);
    d->text.hideHoverToolTips();
    if (d->hoveredKey >= 0) {
        d->hoveredKey = -1;
        emit keyHoverCleared();
    }
    if (d->scene.editMode == EditPitchAnchor) {
        d->pitch.anchorController.hoverLeave();
    }
    if (d->scene.editMode == SplitNote)
        d->notes.clearSplitPreview();
}

void PianoRollCanvasItem::hoverLeaveEvent(QHoverEvent *event) {
    clearPointerHover();
    EditorCanvasItem::hoverLeaveEvent(event);
}

bool PianoRollCanvasItem::showContextMenu(QContextMenuEvent *event) {
    if (!d->scene.clip)
        return false;
    const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
    const auto position = keyboard ? QPointF(event->pos()) : mapFromScene(event->pos());
    if (!keyboard && !contains(position)) {
        event->ignore();
        return false;
    }

    if (EditorViewGlobal::isPitchEditMode(d->scene.editMode) &&
        d->scene.editMode != EditPitchAnchor) {
        if (d->pitch.pitchTransformEnabled())
            d->pitch.cancelPitchTransform();
        event->accept();
        return true;
    }

    PianoRollMenuContext context;
    context.globalPos = event->globalPos();
    context.globalTick = qRound(d->scene.localTickAt(position)) + d->scene.clip->start();
    context.keyIndex = d->scene.keyAt(position);

    if (d->scene.editMode == EditPitchAnchor) {
        AnchorEditor::MenuInfo info;
        if (!d->pitch.anchorController.prepareMenu(d->scene.scenePositionAt(position), info)) {
            event->accept();
            return true;
        }
        context.target = PianoRollMenuContext::Target::Anchor;
        context.anchorInterpolationEnabled = info.interpolationEnabled;
        if (info.mixedInterpolation)
            context.anchorMode = PianoRollAnchorMode::Mixed;
        else if (info.interpolation == AnchorNode::Linear)
            context.anchorMode = PianoRollAnchorMode::Linear;
        else if (info.interpolation == AnchorNode::Hermite)
            context.anchorMode = PianoRollAnchorMode::Hermite;
        else
            context.anchorMode = PianoRollAnchorMode::None;
        emit contextMenuRequested(context);
        event->accept();
        return true;
    }

    const auto target = d->notes.noteContextTargetAt(position);
    if (auto *note = target.note) {
        d->notes.updateContextNoteSelection(note);
        context.target = PianoRollMenuContext::Target::Note;
        context.noteId = note->id();
        context.selectedNoteIds = appStatus->selectedNotes.get();
        context.noteLanguage = note->language();
        context.phonemeEditorEnabled =
            context.selectedNoteIds.size() == 1 && note->canEditPhonemes();
        // Right-click on the pronunciation strip opens the quick-switch menu.
        context.pronunciationTarget = target.pronunciation;
    } else {
        context.target = PianoRollMenuContext::Target::Background;
    }
    emit contextMenuRequested(context);
    event->accept();
    return true;
}

void PianoRollCanvasItem::showPianoRollPastePreview(const PianoRollPastePreviewData &data,
                                                    const int globalTick) {
    d->notes.setPastePreview(data, globalTick);
}

void PianoRollCanvasItem::clearPianoRollPastePreview() {
    d->notes.clearPastePreview();
}

void PianoRollCanvasItem::showPianoRollSplitPreview(const int noteId, const int globalTick) {
    d->notes.showSplitPreview(noteId, globalTick);
}

void PianoRollCanvasItem::clearPianoRollSplitPreview() {
    d->notes.clearSplitPreview();
}

void PianoRollCanvasItem::setSelectedAnchorInterpolation(const PianoRollAnchorMode mode) {
    if (mode == PianoRollAnchorMode::Linear)
        d->pitch.anchorController.setSelectedInterpolation(AnchorNode::Linear);
    else if (mode == PianoRollAnchorMode::Hermite)
        d->pitch.anchorController.setSelectedInterpolation(AnchorNode::Hermite);
}

void PianoRollCanvasItem::deleteSelectedAnchors() {
    d->pitch.anchorController.deleteSelectedNodes();
}

void PianoRollCanvasItem::rebuildSnapshot(EditorCanvasFrame &frame) {
    d->renderer.rebuildSnapshot(frame);
}

void PianoRollCanvasItem::appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const {
    d->renderer.appendPlaybackOverlay(rects);
}

void PianoRollCanvasItem::notifyViewportChanged() {
    d->updateScrollBars();
    emit timeRangeChanged(startTick(), endTick());
    emit keyRangeChanged(topKeyIndex(), bottomKeyIndex());
    emit scaleChanged(scaleX(), scaleY());
    emit horizontalBarValueChanged(horizontalBarValue());
    d->updateAutoPageTurnAvailability();
}
