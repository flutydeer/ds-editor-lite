#ifndef PARAMEDITORITEM_H
#define PARAMEDITORITEM_H

#include "ParamCurveLayer.h"
#include "ParamEditorEditMode.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorOverlayPainter.h"
#include "UI/Views/Common/EdgeAutoScroller.h"
#include "UI/Views/Common/EditorPenTarget.h"
#include <lite/Core/SingletonRegistry.h>

#include <QPicture>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>

class SingingClip;
class SpeakerMixEditorView;
class ParamPlaybackLine;
class QWidget;
class QMenu;

class ParamCurveModel final : public QObject, public ParamCurveLayer {
    Q_OBJECT
public:
    ParamCurveModel(const ParamProperties &properties, bool background, QObject *parent);
    void setTrackColorIndex(int index);

signals:
    void changed();
    void cursorChanged(QCursor cursor);
    void editStarted();
    void editCommitted();
    void editDiscarded();
    void editCompleted(const QList<DrawCurve *> &curves);

private:
    void notifyEdit(EditNotification stage) override;

    void publishEdit(const QList<DrawCurve *> &curves) override {
        emit editCompleted(curves);
    }

    void invalidateCurves() override {
        emit changed();
    }

    void applyCurveCursor(std::optional<Qt::CursorShape> shape) override;

    bool backgroundLayer() const override {
        return m_background;
    }

    int curveTrackColorIndex() const override {
        return m_trackColorIndex;
    }

    const bool m_background;
    int m_trackColorIndex = 0;
};

class ParamEditorItem final : public QQuickPaintedItem,
                              public IAtomicAction,
                              public AnchorOverlayPainter {
    Q_OBJECT
public:
    ParamEditorItem(const ParamProperties &foreground, const ParamProperties &background,
                    QQuickItem *parent = nullptr);
    ~ParamEditorItem() override;

    ParamCurveModel *foregroundLayer() const {
        return m_foreground;
    }

    SpeakerMixEditorView *speakerMixView() const {
        return m_speakerMixView;
    }

    void setPopupParent(QWidget *widget);
    void setTrackColorIndex(int index);
    void setDataContext(SingingClip *clip);
    void setWindowOrigin(const QPointF &position);
    void setHostBackground(std::function<QImage()> source);
    void discardAction() override;
    void commitAction() override;
    void setEditMode(ParamEditorEditMode mode);
    ParamEditorEditMode editMode() const;
    std::pair<double, double> normalizedValueViewport() const;
    bool setValueViewport(double centerRatio, double verticalScale);
    void setForegroundBaseCurveVisible(bool visible);
    void setBackgroundBaseCurveVisible(bool visible);
    void setForeground(ParamInfo::Name name, const ParamProperties &properties);
    void setBackground(ParamInfo::Name name, const ParamProperties &properties);
    void deleteSelection();

    double scaleX() const {
        return m_scaleX;
    }

    double startTick() const {
        return sceneXToTick(visibleRect().left()) + m_offset;
    }

    double endTick() const {
        return sceneXToTick(visibleRect().right()) + m_offset;
    }

    int horizontalBarValue() const {
        return m_scroll;
    }

    QRectF visibleRect() const;
    void setScaleX(double scale);
    bool setViewportScale(double horizontal, double vertical);
    void setHorizontalBarValue(int pixels);
    void setViewportStartTick(double tick);
    void setViewportCenterAtTick(double tick);
    void setPlaybackPosition(double tick);
    void setLastPlaybackPosition(double tick);
    bool fingerEditingEnabled() const;
    EditorPenEraser penEraserAction() const;
    void beginPenEraserStroke();
    void endPenEraserStroke();
    void interruptPointer();
    void routeWheel(QWheelEvent *event);
    void contextMenuAt(const QPointF &position, const QPoint &globalPosition);
    bool handleEditorKey(int key, bool activate);
    void hoverAt(const QPointF &position);
    void leaveCanvas();
    void setCanvasFont(const QFont &font);
    QColor paramGraduateColor() const;
    void setParamGraduateColor(const QColor &color);
    QColor paramOriginalCurveColor() const;
    void setParamOriginalCurveColor(const QColor &color);
    QColor paramEditedCurveColor() const;
    void setParamEditedCurveColor(const QColor &color);
    bool paramUseTrackColorForEditedCurve() const;
    void setParamUseTrackColorForEditedCurve(bool on);
    QColor paramBackgroundLayerColor() const;
    void setParamBackgroundLayerColor(const QColor &color);
    void refreshTheme();

signals:
    void wheelHorScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void horizontalPanRequested(double deltaPixels);

private:
    void paint(QPainter *painter) override;
    void updatePolish() override;
    void invalidateAnchors() override;
    void requestDrawing();
    void updateViewport();
    void updatePlayheads();
    void observeWindow(QQuickWindow *window);
    void geometryChange(const QRectF &current, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;
    void showAnchorContextMenu(QPointF scenePos, QPoint screenPos);
    void onClipPropertyChanged();
    void onParamChanged(ParamInfo::Name name, Param::Type type);
    void onSpeakerMixChanged() const;
    void onEditStarted();
    void onEditCommitted();
    void onEditDiscarded();
    void onEditCompleted(const QList<DrawCurve *> &curves);
    void updateForeground(Param::Type type, const Param &param);
    void updateBackground(Param::Type type, const Param &param) const;
    void moveToNullClipState();
    void moveToSingingClipState(SingingClip *clip);
    void updateSpeakerMixViewData() const;
    static QList<DrawCurve *> getDrawCurves(const QList<Curve *> &curves);
    static QList<AnchorCurve *> getAnchorCurves(const QList<Curve *> &curves);
    bool beginAnchorEditSession();
    void publishAnchors(const QList<AnchorCurve *> &curves);
    void finishAnchorEditSession(AnchorEditor::EditFinishReason reason);
    void onAnchorStateChanged();
    void refreshCurveTransformMode();

    bool anchorActive() const {
        return !m_speakerMixMode && m_editMode == ParamEditorEditMode::Anchor;
    }

    double pixelsPerTick() const;

    double sceneXToTick(double x) const {
        return x / pixelsPerTick();
    }

    double tickToSceneX(double tick) const {
        return tick * pixelsPerTick();
    }

    QPointF canvasPosition(const QPointF &position) const {
        return position + visibleRect().topLeft();
    }

    const SingletonRegistry::Context m_context;
    ParamCurveModel *m_foreground;
    ParamCurveModel *m_background;
    SpeakerMixEditorView *m_speakerMixView = nullptr;
    ParamPlaybackLine *m_playbackLine = nullptr;
    ParamPlaybackLine *m_lastPlaybackLine = nullptr;
    QPointer<QWidget> m_popupParent;
    QMetaObject::Connection m_windowActivation;
    QPointer<SingingClip> m_clip;
    AnchorEditor::AnchorEditController m_anchorController;
    EdgeAutoScroller m_edgeAutoScroller;
    QPointF m_lastPointer;
    double m_scaleX = 1.0;
    int m_offset = 0;
    int m_scroll = 0;
    double m_playbackTick = 0.0;
    double m_lastPlaybackTick = 0.0;
    QFont m_font;
    QPicture m_drawing;
    std::function<QImage()> m_hostBackgroundSource;
    QImage m_hostBackground;
    QPicture m_anchors;
    ParamCurveLayer::TransformLabel m_transformLabel;
    QColor m_canvasColor;
    QColor m_playheadColor;
    QColor m_lastPlayheadColor;
    QPointF m_pixelPhase;
    bool m_drawingDirty = true;
    bool m_speakerMixMode = false;
    QPointer<QMenu> m_anchorContextMenu;
    quint64 m_drawSessionId = 0;
    quint64 m_anchorSessionId = 0;
    quint64 m_renderedAnchorRevision = 0;
    ParamEditorEditMode m_editMode = ParamEditorEditMode::Draw;
    ParamInfo::Name m_foregroundParam = ParamInfo::Breathiness;
    ParamInfo::Name m_backgroundParam = ParamInfo::Tension;
};

#endif // PARAMEDITORITEM_H
