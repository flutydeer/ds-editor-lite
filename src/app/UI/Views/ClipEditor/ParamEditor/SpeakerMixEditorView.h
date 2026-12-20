#ifndef SPEAKERMIXEDITORVIEW_H
#define SPEAKERMIXEDITORVIEW_H

#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include <lite/ProjectModel/Voice/SpeakerInfo.h>
#include "UI/Quick/PixelAlignment.h"
#include "ParamEditorTarget.h"

#include <QColor>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QList>

struct SpeakerMixSpeaker {
    QString name;
    QColor color;
    QColor fillColor;
    QColor lineColor;
};

using SpeakerMixKeyframe = SpeakerMixModel::SpeakerMixKeyframe;

struct SpeakerMixHitResult {
    int keyframeIndex = -1;
    int splitIndex = -1;
};

class ToolTip;
class SingingClip;

class SpeakerMixEditorView : public PixelAlignedPaintedItem, public ParamEditorTarget {
    Q_OBJECT

public:
    explicit SpeakerMixEditorView(QQuickItem *parent = nullptr);
    ~SpeakerMixEditorView() override;

    [[nodiscard]] SpeakerMixModel::SpeakerMixData speakerMixData() const;
    [[nodiscard]] SpeakerMixModel::SpeakerMixData committedMixData() const;
    [[nodiscard]] SpeakerMixModel::SpeakerMixData workingMixData() const;
    [[nodiscard]] bool isEditable() const;

    void commit();
    void discard();
    void setDataContext(SingingClip *clip);
    void deleteSelection() override;
    void discardAction() override { discard(); }
    // Keyframe gestures commit on release, independently of curve transactions.
    void commitAction() override {}
    void interruptPointer() override;
    bool handleEditorKey(int key, bool activate) override;
    bool fingerEditingEnabled() const override { return true; }
    EditorPenEraser penEraserAction() const override { return EditorPenEraser::Unsupported; }
    bool setValueViewport(double, double) override { return false; }

    const QList<SpeakerMixSpeaker> &speakers() const;
    const QList<SpeakerMixKeyframe> &keyframes() const;
    int keyframeCount() const;
    int selectedKeyframeIndex() const;

    double previousKeyframeTick(double currentTick) const;
    double nextKeyframeTick(double currentTick) const;

    void refreshThemeColors();
    void setViewport(double left, double pixelsPerTick);
    void setPixelPhase(const QPointF &phase);
    void hoverAt(const QPointF &position, const QPointF &globalPosition) override;
    void clearHover() override;
    void showContextMenu(const QPointF &position, const QPoint &globalPosition) override;

signals:
    void speakerMixEdited(const SpeakerMixModel::SpeakerMixData &data);
    void speakerColorsChanged();

private:
    void paint(QPainter *painter) override;
    QMetaObject::Connection m_voiceConnection;

    [[nodiscard]] double tickAt(double itemX) const {
        return (itemX + m_left) / m_pixelsPerTick;
    }

    [[nodiscard]] double tickToItemX(double tick) const {
        return tick * m_pixelsPerTick - m_left;
    }

    [[nodiscard]] QPointF contentPoint(const QPointF &point) const {
        return point + QPointF(m_left, 0);
    }

    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mouseUngrabEvent() override;
    double m_left = 0.0;
    double m_pixelsPerTick = 1.0;
    QPointF m_pixelPhase;

    QList<double> interpolateWeights(double tick) const;
    void drawStackedArea(QPainter *painter) const;
    void drawKeyframeDots(QPainter *painter) const;
    void drawSelectionRect(QPainter *painter) const;

    SpeakerMixHitResult hitTest(const QPointF &itemPos) const;

    double cumWeightAtSplit(const SpeakerMixKeyframe &kf, int splitIndex) const;
    double cumWeightFromItemY(double itemY) const;
    double cumWeightToItemY(double cumWeight) const;

    void updateHover(const QPointF &itemPos);
    void showSplitHoverToolTip();
    void hideSplitHoverToolTip();
    void startIntervalSelection(const QPointF &itemPos);
    void updateIntervalSelection(const QPointF &itemPos);
    void endIntervalSelection();

    void startDrag(const QPointF &scenePos);
    void updateDrag(const QPointF &scenePos, Qt::KeyboardModifiers modifiers);
    void endDrag();
    void showSplitDragToolTip();
    void updateSplitDragToolTip();
    void hideSplitDragToolTip();
    ToolTip *ensureToolTip();
    void updateSplitToolTipContent(int keyframeIndex);

    void addKeyframeAt(int tick);
    void deleteSelectedKeyframe();
    void syncWorkingFromCommitted();
    void clearInteractionState();

    QList<SpeakerMixSpeaker> m_speakers;
    QList<SpeakerMixKeyframe> m_keyframes;
    QList<SpeakerInfo> m_referenceSpeakers;
    SpeakerMixModel::SpeakerMixData m_committedData;
    bool m_editable = false;
    bool m_dynamicBypassed = false;
    QPointer<ToolTip> m_tooltip;
    // The tooltip needs screen coordinates from the event because QCursor::pos()
    // does not follow a finger or a pen.
    QPoint m_lastPointerScreenPos;

    // Theme tokens (speakerMix.plot.*); initialized in the constructor and refreshed on
    // theme change. Alphas are baked into the token values.
    QColor m_textColor;
    QColor m_keyframeLineColor;
    QColor m_keyframeLineHoverColor;
    QColor m_selectedDotColor;
    QColor m_selectionBorderColor;
    QColor m_selectionFillColor;

    struct InteractionState {
        int hoveredKeyframeIndex = -1;
        int hoveredSplitIndex = -1;
        int selectedKeyframeIndex = -1;
        int selectedSplitIndex = -1;

        bool dragging = false;
        QPointF dragStartScenePos;
        SpeakerMixKeyframe dragStartWeights{.id = 0};
        int dragStartTick = 0;
        int dragSplitIndex = -1;
        bool dragSplitResolved = false;
        bool altDrag = false;

        bool selecting = false;
        QPointF selectionStartPos;
        QRectF selectionRect;
        QList<int> selectedKeyframeIndices;
    } m_state;

    static constexpr double kDotRadius = 6.0;
    static constexpr double kInnerDotRadius = 4.0;
    static constexpr double kHitRadius = 6.0;
    static constexpr double kDragThreshold = 3.0;
    static constexpr double kPadding = 1.0;
};

#endif // SPEAKERMIXEDITORVIEW_H
