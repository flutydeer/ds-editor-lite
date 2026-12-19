#pragma once

#include "GhostNoteLayer.h"
#include "GhostNoteSource.h"
#include "PitchDisplayStrategy.h"
#include "UI/Views/Common/TimelineLineEmitter.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditSession.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorStrokeRasterizer.h"
#include "UI/Views/Common/EditorCanvasFrame.h"
#include <array>

struct PianoRollScene;
class PianoRollPitchEditor;
class PianoRollNoteEditor;
struct PianoRollNoteRenderer;
struct NoteColors;
class Note;
class SingingClip;

class PianoRollRenderer {
public:
    PianoRollRenderer(const PianoRollScene &scene, const PianoRollNoteEditor &notes,
                      const PianoRollPitchEditor &pitch);
    void applyTheme();

    void clearGlyphs() {
        glyphAtlas.clear();
    }

    void appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const;
    void rebuildSnapshot(EditorCanvasFrame &frame);

    void setHostClip(SingingClip *clip) {
        ghostNotes.setHostClip(clip);
    }

    [[nodiscard]] bool showsNoteHandles() const {
        return noteHandleFrameShown;
    }

private:
    void appendLogicalRect(const QRectF &rect, const QColor &color);
    void appendPixelAlignedVerticalLine(const double x, const double top, const double bottom,
                                        const QColor &color, const double logicalWidth = 1.0);
    void appendPixelAlignedHorizontalLine(const double y, const double left, const double right,
                                          const QColor &color);
    void appendBackground(const double localStart, const double localEnd, const double sceneTop,
                          const double sceneBottom);
    void appendTimeline(const double localStart, const double localEnd, const double sceneTop,
                        const double sceneBottom);
    void appendNotes(const PianoRollNoteRenderer &renderer, double localStart, double localEnd,
                     QList<QPointF> &errorBadges) const;
    void appendPastePreview(const PianoRollNoteRenderer &renderer, double localStart,
                            double localEnd, const NoteColors &normal, const NoteColors &overlap,
                            const QColor &pronunciationNormal,
                            const QColor &pronunciationEdited) const;
    void appendCopyGhosts(const PianoRollNoteRenderer &renderer, double localStart, double localEnd,
                          const NoteColors &colors, const QColor &pronunciation) const;
    const AnchorEditor::AnchorOverlayState &anchorOverlayState() const;
    void appendPitch(const double localStart, const double localEnd);
    void appendPitchTransformOverlay();
    QVector<QPointF> pitchCurvePoints(const DrawCurve &curve, const double localStart,
                                      const double localEnd) const;
    void appendCurveMask(const QVector<QPointF> &points, const QColor &color, const QPen &pen,
                         const QVector<quint8> &coverage = {});
    QVector<quint8> pitchColumnCoverage(const QList<PitchDisplayInterval> &intervals) const;
    void appendPitchLayer(const QList<DrawCurve *> &curves, const double localStart,
                          const double localEnd, const QColor &color,
                          const QList<PitchDisplayInterval> &hiddenCoverage,
                          const QList<PitchDisplayInterval> &dashedCoverage);
    QPointF anchorNodeScenePosition(const AnchorNode *node) const;
    void appendAnchorStroke(const QList<AnchorNode *> &nodes, const double localStart,
                            const double localEnd, const QColor &color, const bool dashed = false);
    void appendAnchorNode(const AnchorNode *node, const QColor &color, const bool emphasized);
    void appendAnchorCurve(AnchorCurve *curve, const double localStart, const double localEnd,
                           const QColor &curveColor, const QColor &nodeColor, const bool active,
                           const AnchorEditor::AnchorOverlayState &state);
    void appendAnchorPreview(const double localStart, const double localEnd,
                             const AnchorEditor::AnchorOverlayState &state);
    void appendAnchorDragPreview(const double localStart, const double localEnd,
                                 const AnchorEditor::AnchorOverlayState &state);
    void appendAnchorSelectionRect(const AnchorEditor::AnchorOverlayState &state);
    void appendAnchors(const double localStart, const double localEnd);
    void appendClipMask(const double localStart, const double localEnd, const double sceneTop,
                        const double sceneBottom);
    void appendSelectionBox(const QRectF &sceneRect, const QColor &fill, const QColor &border);
    void appendRubberBand();
    void appendSplitPreview();

    const PianoRollScene &m_scene;
    // Whether the last snapshot drew the handle frame, used to schedule one more
    // repaint when the precise pointer clears the touch affordance
    bool noteHandleFrameShown = false;
    GhostNoteSource ghostNotes;
    GhostNoteLayer ghostLayer;
    const PianoRollNoteEditor &m_notes;
    const PianoRollPitchEditor &m_pitch;
    double dpr = 1.0;
    QPointF rasterCamera, windowPixelOrigin;
    QVector<EditorSolidVertex> vertices;
    TimelineLineEmitter timelineEmitter;
    EditorGlyphAtlas glyphAtlas;
    EditorStrokeRasterizer strokes;
    std::array<QImage, 2> anchorMasks;
    qreal anchorMaskDpr = 0;
    QVector<EditorRoundedRectVertex> roundedRects;
    EditorDrawList drawList;
    QColor whiteKeyColor{38, 40, 44};
    QColor blackKeyColor{31, 33, 37};
    QColor octaveDividerColor{56, 59, 65};
    QColor noteSelectedBorderColor{255, 255, 255};
    QColor noteHandleFillColor{255, 255, 255};
    QColor noteHandleBorderColor{31, 0, 0, 0};
    QColor noteHandleGripColor{64, 0, 0, 0};
    QColor pronunciationTextColor{200, 200, 200};
    QColor clipRangeOverlayColor{0, 0, 0, 90};
    QColor paramOriginalCurveColor{120, 170, 210, 180};
    QColor paramEditedCurveColor{90, 205, 180, 210};
    QColor anchorColor{220, 220, 220};
    QColor anchorSelectedColor{255, 205, 80};
    QColor anchorCurveColor{220, 220, 220};
    QColor anchorPreviewColor{120, 180, 255};
    QColor barLineColor{86, 90, 98};
    QColor beatLineColor{62, 66, 73};
    QColor commonLineColor{47, 50, 56};
    QColor playPosIndicatorColor{200, 200, 200};
    QColor lastPlayPosIndicatorColor{160, 160, 160};
    QColor rubberBandBorderColor{155, 186, 255, 200};
    QColor rubberBandFillColor{155, 186, 255, 64};
    QImage noteErrorMarkIcon;
};
