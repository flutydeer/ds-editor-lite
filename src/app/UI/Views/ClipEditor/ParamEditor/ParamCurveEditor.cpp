#include "ParamCurveEditor.h"
#include "ParamEditorItem.h"
#include "ParamEditorRaster.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditUtils.h"
#include "UI/Views/Common/EditorPenController.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Support/MathUtils.h>
#include "UI/Utils/QuickMenu.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

#include <QActionGroup>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QStyleHints>
#include <cmath>
#include <utility>

ParamCurveEditor::ParamCurveEditor(QQuickItem &host, const ParamProperties &foreground,
                                   const ParamProperties &background)
    : QObject(&host),
      AnchorOverlayPainter([this](double value) { return m_foreground->sceneYForValue(value); },
                           [this](double y) { return m_foreground->valueAtSceneY(y); }),
      m_host(host), m_foreground(new ParamCurveModel(foreground, false, this)),
      m_background(new ParamCurveModel(background, true, this)) {
    ObjectContext::bind(this);
    setDisplayMode(PitchDisplayMode::Anchor);
    setOverlayState(&m_anchorController.state());
    m_anchorController.setCoordinateMapper({
        [this](double x) { return qRound(x / m_tickWidth); },
        [this](int tick) { return tick * m_tickWidth; },
        [this](double y) { return qRound(m_foreground->valueAtSceneY(y)); },
        [this](int value) { return m_foreground->sceneYForValue(value); },
    });
    m_anchorController.setHostCallbacks({
        [this] { return anchorActive() && m_anchorSession.begin(m_clip, m_foregroundParam); },
        [this](const auto &curves) { m_anchorSession.publish(curves); },
        [this](auto reason) { m_anchorSession.finish(reason); },
        [this] { onAnchorStateChanged(); },
    });
    connect(m_background, &ParamCurveModel::changed, this, &ParamCurveEditor::drawingChanged);
    connect(m_foreground, &ParamCurveModel::changed, this, &ParamCurveEditor::drawingChanged);
    connect(m_foreground, &ParamCurveModel::cursorChanged, &m_host, &QQuickItem::setCursor);
    connect(m_foreground, &ParamCurveModel::editStarted, this, &ParamCurveEditor::onEditStarted);
    connect(m_foreground, &ParamCurveModel::editCommitted, this,
            [this] { finishEdit(EditSessionEndReason::Commit); });
    connect(m_foreground, &ParamCurveModel::editDiscarded, this,
            [this] { finishEdit(EditSessionEndReason::Discard); });
    connect(m_foreground, &ParamCurveModel::editCompleted, this,
            &ParamCurveEditor::onEditCompleted);
    ObjectContext::connect(&m_edgeAutoScroller, &EdgeAutoScroller::frame, this, [this](double dt) {
        const auto delta =
            m_edgeAutoScroller.computeDragStep(m_lastPointer, m_host.boundingRect(), dt);
        if (delta.x() != 0) {
            emit horizontalPanRequested(-delta.x());
            m_anchorController.continueDragAtScene(canvasPosition(
                EdgeAutoScroller::clampToRect(m_lastPointer, m_host.boundingRect())));
        }
    });
}

void ParamCurveEditor::refreshTheme(const ThemeManager &theme) {
    for (auto *layer : {m_foreground, m_background}) {
        layer->setGraduateColor(theme.semanticColor(ThemeToken::CurveGuide));
        layer->setOriginalCurveColor(theme.semanticColor(ThemeToken::CurveOriginal));
        layer->setEditedCurveColor(theme.semanticColor(ThemeToken::CurveEdited));
        layer->setUseTrackColorForEditedCurve(theme.colorType() ==
                                              ThemeManager::ThemeColorType::Light);
        layer->setBackgroundLayerColor(theme.semanticColor(ThemeToken::EditorCanvasAlternate));
    }
    setAnchorColor(theme.semanticColor(ThemeToken::CurveAnchor));
    setAnchorSelectedColor(theme.semanticColor(ThemeToken::CurveAnchorSelected));
    setAnchorCurveColor(theme.semanticColor(ThemeToken::CurveAnchor));
    setAnchorPreviewColor(theme.semanticColor(ThemeToken::CurveAnchorSelected));
}

void ParamCurveEditor::setTrackColorIndex(int index) {
    m_foreground->setTrackColorIndex(index);
    m_background->setTrackColorIndex(index);
}

void ParamCurveEditor::render(ParamEditorRaster &raster, QSize pixels, qreal dpr, QPointF phase,
                              const QColor &canvasColor, const QFont &font) const {
    raster.render(pixels, dpr, phase, canvasColor, font,
                  m_backgroundParam == ParamInfo::Unknown ? nullptr : m_background,
                  m_foregroundParam == ParamInfo::Unknown ? nullptr : m_foreground, *this);
}

void ParamCurveEditor::setViewport(const QRectF &visible, double ticksToPixels) {
    m_origin = visible.topLeft();
    m_tickWidth = ticksToPixels;
    m_foreground->setGeometry(visible, ticksToPixels, visible.height());
    m_background->setGeometry(visible, ticksToPixels, visible.height());
    setAnchorViewport(visible, ticksToPixels);
}

void ParamCurveEditor::mousePressEvent(QMouseEvent *event) {
    if (!m_clip || m_foregroundParam == ParamInfo::Unknown) {
        event->ignore();
        return;
    }
    m_host.forceActiveFocus(Qt::MouseFocusReason);
    m_lastPointer = event->position();
    m_edgeAutoScroller.prepareDrag(m_lastPointer);
    if (anchorActive())
        m_anchorController.pressAt(canvasPosition(m_lastPointer), event->button());
    else
        m_foreground->pressAt(m_lastPointer, event->button());
    event->accept();
}

void ParamCurveEditor::mouseMoveEvent(QMouseEvent *event) {
    m_lastPointer = event->position();
    if (anchorActive()) {
        m_anchorController.moveAt(canvasPosition(m_lastPointer), event->buttons());
        m_edgeAutoScroller.setDragAxes(m_anchorController.edgeAutoScrollAxes());
        m_edgeAutoScroller.updateDragState(m_lastPointer, m_host.boundingRect(),
                                           QGuiApplication::styleHints()->startDragDistance());
    } else {
        m_foreground->moveAt(m_lastPointer);
    }
    event->accept();
}

void ParamCurveEditor::mouseReleaseEvent(QMouseEvent *event) {
    if (anchorActive())
        m_anchorController.releaseAt(canvasPosition(event->position()), event->button());
    else
        m_foreground->releaseAt(event->position(), event->button());
    m_edgeAutoScroller.stopDrag();
    event->accept();
}

void ParamCurveEditor::mouseDoubleClickEvent(QMouseEvent *event) {
    if (anchorActive()) {
        m_anchorController.doubleClickAt(canvasPosition(event->position()), event->button());
        event->accept();
    } else {
        mousePressEvent(event);
    }
}

void ParamCurveEditor::mouseUngrabEvent() {
    m_foreground->ungrab();
    if (m_anchorController.state().dragging)
        m_anchorController.cancel();
    m_edgeAutoScroller.stopDrag();
}

void ParamCurveEditor::hoverAt(const QPointF &position, const QPointF &) {
    if (anchorActive()) {
        if (EditorPenController::eraseHintActive())
            m_anchorController.suspendHoverFeedback();
        else {
            m_anchorController.hoverEnter();
            m_anchorController.hoverMoveAt(canvasPosition(position));
        }
    } else
        m_foreground->hoverAt(position);
}

void ParamCurveEditor::clearHover() {
    m_anchorController.hoverLeave();
    m_foreground->leave();
}

void ParamCurveEditor::showContextMenu(const QPointF &position, const QPoint &globalPosition) {
    if (anchorActive())
        showAnchorContextMenu(canvasPosition(position), globalPosition);
}

void ParamCurveEditor::interruptPointer() {
    if (!m_anchorContextMenu)
        discardAction();
    m_edgeAutoScroller.stopDrag();
}

bool ParamCurveEditor::handleEditorKey(int key, bool activate) {
    if (anchorActive() && AnchorEditor::AnchorEditController::handlesKey(key)) {
        if (activate) {
            m_anchorController.handleKeyPress(key);
            if (key == Qt::Key_Escape)
                m_edgeAutoScroller.stopDrag();
        }
        return true;
    }
    if (key != Qt::Key_Escape)
        return false;
    if (activate)
        discardAction();
    return true;
}

bool ParamCurveEditor::fingerEditingEnabled() const {
    return appOptions->general()->drawParamWithFinger;
}

EditorPenEraser ParamCurveEditor::penEraserAction() const {
    if (!m_clip)
        return EditorPenEraser::Unsupported;
    return EditorPenPolicy::parameterEditor(m_editMode);
}

void ParamCurveEditor::beginPenEraserStroke() {
    // Borrow the erase variant of the armed tool for this stroke: the toolbar
    // is left alone, so the highlight never jumps.
    if (m_foreground)
        m_foreground->setEraseMode(true);
}

void ParamCurveEditor::endPenEraserStroke() {
    if (!m_foreground)
        return;
    m_foreground->setEraseMode(m_editMode == ParamEditorEditMode::Erase);
    m_foreground->setTraceMode(m_editMode == ParamEditorEditMode::Trace);
}

void ParamCurveEditor::discardAction() {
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

void ParamCurveEditor::commitAction() {
    if (appStatus->currentEditObject != AppStatus::EditObjectType::Param)
        return;
    if (m_editMode == ParamEditorEditMode::Anchor)
        return;
    if (m_foreground)
        m_foreground->commitAction();
}

void ParamCurveEditor::setEditMode(const ParamEditorEditMode mode) {
    if (m_editMode == mode)
        return;
    if (m_editMode == ParamEditorEditMode::Anchor)
        m_anchorController.setEditActive(false);
    else
        m_foreground->discardAction();
    m_edgeAutoScroller.stopDrag();

    m_editMode = mode;

    m_foreground->setEraseMode(mode == ParamEditorEditMode::Erase);
    m_foreground->setTraceMode(mode == ParamEditorEditMode::Trace);
    refreshCurveTransformMode();
    m_anchorController.setEditActive(anchorActive());
}

ParamEditorEditMode ParamCurveEditor::editMode() const {
    return m_editMode;
}

bool ParamCurveEditor::setValueViewport(const double centerRatio, const double verticalScale) {
    if (!std::isfinite(centerRatio) || centerRatio < 0.0 || centerRatio > 1.0 ||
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
    emit drawingChanged();
    return true;
}

void ParamCurveEditor::setBackgroundBaseCurveVisible(const bool visible) {
    m_background->setBaseCurveVisible(visible);
}

void ParamCurveEditor::setDataContext(SingingClip *clip) {
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    m_anchorController.cancel();
    m_foreground->discardAction();
    m_edgeAutoScroller.stopDrag();
    m_clip = clip;
    reloadForeground();
    reloadBackground();
    if (clip)
        connect(clip, &SingingClip::paramChanged, this, &ParamCurveEditor::onParamChanged);
}

void ParamCurveEditor::setForeground(ParamInfo::Name name, const ParamProperties &properties) {
    m_foregroundParam = name;
    m_foreground->setParamProperties(properties);
    refreshCurveTransformMode();
    reloadForeground();
}

void ParamCurveEditor::clearForeground() {
    m_foregroundParam = ParamInfo::Unknown;
    reloadForeground();
}

void ParamCurveEditor::reloadForeground() {
    m_anchorController.setEditActive(false);
    const auto *param = m_clip && m_foregroundParam != ParamInfo::Unknown
                            ? m_clip->params.getParamByName(m_foregroundParam)
                            : nullptr;
    m_anchorController.setAlwaysVisible(param != nullptr);
    if (!param) {
        m_foreground->clearParams();
        m_anchorController.loadFromModel({});
        return;
    }
    updateForeground(Param::Original, *param);
    updateForeground(Param::Edited, *param);
    m_anchorController.setEditActive(anchorActive());
}

void ParamCurveEditor::setBackground(ParamInfo::Name name, const ParamProperties &properties) {
    m_backgroundParam = name;
    m_background->setParamProperties(properties);
    reloadBackground();
    emit drawingChanged();
}

void ParamCurveEditor::reloadBackground() {
    const auto *param = m_clip && m_backgroundParam != ParamInfo::Unknown
                            ? m_clip->params.getParamByName(m_backgroundParam)
                            : nullptr;
    if (!param) {
        m_background->clearParams();
        return;
    }
    updateBackground(Param::Original, *param);
    updateBackground(Param::Edited, *param);
}

void ParamCurveEditor::updateForeground(const Param::Type type, const Param &param) {
    if (type == Param::Original) {
        m_foreground->loadOriginal(getDrawCurves(param.curves(Param::Original)));
    } else if (type == Param::Edited) {
        m_foreground->loadEdited(getDrawCurves(param.curves(Param::Edited)));
        m_anchorController.loadFromModel(getAnchorCurves(param.curves(Param::Edited)));
    } else if (type == Param::Envelope) {
        // TODO: handle envelope param
    }
}

void ParamCurveEditor::updateBackground(const Param::Type type, const Param &param) const {
    if (type == Param::Original) {
        m_background->loadOriginal(getDrawCurves(param.curves(Param::Original)));
    } else if (type == Param::Edited) {
        m_background->loadEdited(getDrawCurves(param.curves(Param::Edited)));
        m_background->loadAnchorEdited(getAnchorCurves(param.curves(Param::Edited)));
    } else if (type == Param::Envelope) {
        // TODO: handle envelope param
    }
}

void ParamCurveEditor::onParamChanged(const ParamInfo::Name name, const Param::Type type) {
    const auto *param = m_clip->params.getParamByName(name);
    if (!param)
        return;
    if (m_foregroundParam == name)
        updateForeground(type, *param);
    if (m_backgroundParam == name)
        updateBackground(type, *param);
}

void ParamCurveEditor::onEditCompleted(const QList<DrawCurve *> &curves) {
    if (!m_clip || m_foregroundParam == ParamInfo::Unknown)
        return;
    const auto *param = m_clip->params.getParamByName(m_foregroundParam);
    auto list = AnchorEditor::replaceDrawCurves(param->curves(Param::Edited), curves);
    clipController->onParamEdited(m_foregroundParam, list);
    qDeleteAll(list);
}

void ParamCurveEditor::onEditStarted() {
    if (!m_clip || m_foregroundParam == ParamInfo::Unknown)
        return;
    if (m_drawSessionId != 0 || editSessionManager->hasActiveTransaction())
        return;
    m_drawSessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Param, m_clip->id(), {}, {}, {}, {m_foregroundParam});
    if (m_drawSessionId != 0)
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
}

void ParamCurveEditor::finishEdit(EditSessionEndReason reason) {
    const auto sessionId = std::exchange(m_drawSessionId, 0);
    if (sessionId && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == sessionId)
        editSessionManager->endTransaction(sessionId, reason);
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

void ParamCurveEditor::deleteSelection() {
    if (anchorActive())
        m_anchorController.deleteSelectedNodes();
}

QList<DrawCurve *> ParamCurveEditor::getDrawCurves(const QList<Curve *> &curves) {
    QList<DrawCurve *> result;
    for (const auto curve : curves)
        if (curve->type() == Curve::Draw)
            MathUtils::binaryInsert(result, static_cast<DrawCurve *>(curve));
    return result;
}

QList<AnchorCurve *> ParamCurveEditor::getAnchorCurves(const QList<Curve *> &curves) {
    QList<AnchorCurve *> result;
    for (auto *curve : curves) {
        if (curve->type() == Curve::Anchor)
            MathUtils::binaryInsert(result, static_cast<AnchorCurve *>(curve));
    }
    return result;
}

void ParamCurveEditor::onAnchorStateChanged() {
    if (m_renderedAnchorRevision != m_anchorController.curveRevision()) {
        m_renderedAnchorRevision = m_anchorController.curveRevision();
        m_foreground->loadAnchorEdited(m_anchorController.curves());
    }
    emit drawingChanged();
}

void ParamCurveEditor::refreshCurveTransformMode() {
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

void ParamCurveEditor::showAnchorContextMenu(const QPointF scenePos, const QPoint screenPos) {
    AnchorEditor::MenuInfo info;
    if (!m_anchorController.prepareMenu(scenePos, info))
        return;

    auto actions = std::make_unique<QuickMenu>();
    auto &menu = *actions;
    auto *linear = menu.addAction(ParamEditorItem::tr("Linear"));
    linear->setCheckable(true);
    linear->setChecked(!info.mixedInterpolation && info.interpolation == AnchorNode::Linear);
    linear->setEnabled(info.interpolationEnabled);
    connect(linear, &QAction::triggered, this,
            [this] { m_anchorController.setSelectedInterpolation(AnchorNode::Linear); });

    auto *hermite = menu.addAction(ParamEditorItem::tr("Hermite"));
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
    auto *remove = menu.addAction(ParamEditorItem::tr("&Delete"));
    remove->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
    connect(remove, &QAction::triggered, this,
            [this] { m_anchorController.deleteSelectedNodes(); });
    // Popup activation must preserve the selection used by the menu actions.
    m_anchorContextMenu = actions.get();
    EditorContextMenuPresenter::popup(std::move(actions), &m_host, screenPos);
}
