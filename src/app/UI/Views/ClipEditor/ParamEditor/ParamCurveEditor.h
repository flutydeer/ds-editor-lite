#pragma once

#include "ParamCurveModel.h"
#include "ParamEditorTarget.h"
#include "ParamEditorEditMode.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorOverlayPainter.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditSession.h"
#include "UI/Views/Common/EdgeAutoScroller.h"
#include <QPointer>

class ParamEditorRaster;
class QQuickItem;
class ThemeManager;
class QuickMenu;
class SingingClip;
enum class EditSessionEndReason;

// The background curve can remain visible when another target owns the foreground.
class ParamCurveEditor final : public QObject,
                               public ParamEditorTarget,
                               private AnchorOverlayPainter {
    Q_OBJECT
public:
    ParamCurveEditor(QQuickItem &host, const ParamProperties &foreground,
                     const ParamProperties &background);

    [[nodiscard]] ParamCurveModel *foregroundLayer() const {
        return m_foreground;
    }

    [[nodiscard]] bool editing() const {
        return m_drawSessionId || m_anchorSession.active();
    }

    void setDataContext(SingingClip *clip);
    void setForeground(ParamInfo::Name name, const ParamProperties &properties);
    void clearForeground();
    void setBackground(ParamInfo::Name name, const ParamProperties &properties);
    void setBackgroundBaseCurveVisible(bool visible);
    void setTrackColorIndex(int index);
    void setEditMode(ParamEditorEditMode mode);
    ParamEditorEditMode editMode() const;
    void setViewport(const QRectF &visible, double ticksToPixels);
    void render(ParamEditorRaster &raster, QSize pixels, qreal dpr, QPointF phase,
                const QColor &canvasColor, const QFont &font) const;
    void refreshTheme(const ThemeManager &theme);
    void beginPenEraserStroke();
    void endPenEraserStroke();

    void discardAction() override;
    void commitAction() override;
    void deleteSelection() override;
    void interruptPointer() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverAt(const QPointF &position, const QPointF &globalPosition) override;
    void clearHover() override;
    bool handleEditorKey(int key, bool activate) override;
    void showContextMenu(const QPointF &position, const QPoint &globalPosition) override;
    bool fingerEditingEnabled() const override;
    EditorPenEraser penEraserAction() const override;
    bool setValueViewport(double centerRatio, double verticalScale) override;

signals:
    void drawingChanged();
    void horizontalPanRequested(double deltaPixels);

private:
    void invalidateAnchors() override {
        emit drawingChanged();
    }

    void showAnchorContextMenu(QPointF scenePos, QPoint screenPos);
    void onParamChanged(ParamInfo::Name name, Param::Type type);
    void onEditStarted();
    void finishEdit(EditSessionEndReason reason);
    void onEditCompleted(const QList<DrawCurve *> &curves);
    void updateForeground(Param::Type type, const Param &param);
    void updateBackground(Param::Type type, const Param &param) const;
    void reloadForeground();
    void reloadBackground();
    static QList<DrawCurve *> getDrawCurves(const QList<Curve *> &curves);
    static QList<AnchorCurve *> getAnchorCurves(const QList<Curve *> &curves);
    void onAnchorStateChanged();
    void refreshCurveTransformMode();

    bool anchorActive() const {
        return m_foregroundParam != ParamInfo::Unknown && m_editMode == ParamEditorEditMode::Anchor;
    }

    QPointF canvasPosition(QPointF position) const {
        return position + m_origin;
    }

    QQuickItem &m_host;
    QPointF m_origin;
    double m_tickWidth = 1;
    ParamCurveModel *m_foreground;
    ParamCurveModel *m_background;
    QPointer<SingingClip> m_clip;
    AnchorEditor::AnchorEditController m_anchorController;
    EdgeAutoScroller m_edgeAutoScroller;
    QPointF m_lastPointer;
    QPointer<QuickMenu> m_anchorContextMenu;
    quint64 m_drawSessionId = 0;
    AnchorEditor::EditSession m_anchorSession;
    quint64 m_renderedAnchorRevision = 0;
    ParamEditorEditMode m_editMode = ParamEditorEditMode::Draw;
    ParamInfo::Name m_foregroundParam = ParamInfo::Breathiness;
    ParamInfo::Name m_backgroundParam = ParamInfo::Tension;
};
