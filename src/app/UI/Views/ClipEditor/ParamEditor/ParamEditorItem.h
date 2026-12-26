#pragma once

#include "ParamEditorRaster.h"
#include "ParamCurveModel.h"
#include "ParamEditorEditMode.h"
#include "ParamEditorTarget.h"
#include <lite/Core/SingletonRegistry.h>
#include <lite/ProjectModel/AppModel/Params.h>

#include <QPointer>

class EditorPlayheadItem;
class SingingClip;
class SpeakerMixEditorView;
class ParamCurveEditor;

// The canvas owns the shared time axis, playheads and input routing.
class ParamEditorItem : public PixelAlignedItem, public IAtomicAction {
    Q_OBJECT
public:
    ParamEditorItem(const ParamProperties &foreground, const ParamProperties &background,
                    QQuickItem *parent = nullptr);
    ~ParamEditorItem() override;

    ParamCurveModel *foregroundLayer() const;

    SpeakerMixEditorView *speakerMixView() const {
        return m_speakerMixView;
    }

    void setTrackColorIndex(int index);
    void setDataContext(SingingClip *clip);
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
        return qRound(m_scroll);
    }

    QRectF visibleRect() const;
    void syncTimeViewport(double scale, double offset);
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
    void leaveCanvas();
    void setCanvasFont(const QFont &font);

signals:
    void wheelHorScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void edgeScrollRequested(double deltaPixels);

protected:
    bool event(QEvent *event) override;

private:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void updatePolish() override;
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

    void refreshTheme();
    void onClipPropertyChanged();

    double pixelsPerTick() const;

    double sceneXToTick(double x) const {
        return x / pixelsPerTick();
    }

    double tickToSceneX(double tick) const {
        return tick * pixelsPerTick();
    }

    const SingletonRegistry::Context m_context;
    ParamCurveEditor *m_curves;
    SpeakerMixEditorView *m_speakerMixView;
    ParamEditorTarget *m_targetEditor;
    EditorPlayheadItem *m_playbackLine = nullptr;
    PreviousPlaybackLine *m_lastPlaybackLine = nullptr;
    QMetaObject::Connection m_windowActivation;
    QPointer<SingingClip> m_clip;
    double m_scaleX = 1.0;
    int m_offset = 0;
    double m_scroll = 0.0;
    bool m_followsTimeViewport = false;
    double m_playbackTick = 0.0;
    double m_lastPlaybackTick = 0.0;
    QFont m_font;
    ParamEditorRaster m_raster;
    QRectF m_target;
    QColor m_canvasColor;
    QColor m_playheadColor;
    QColor m_lastPlayheadColor;
    QPointF m_pixelPhase;
    bool m_drawingDirty = true;
};
