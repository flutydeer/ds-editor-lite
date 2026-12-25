#pragma once

#include "PianoRollScene.h"
#include "PianoRollNoteEditor.h"
#include "PianoRollPitchEditor.h"
#include "PianoRollTextEditor.h"
#include "PianoRollRenderer.h"
#include "UI/Views/Common/AutoPageTurnAnimator.h"
#include "UI/Views/Common/EdgeAutoScroller.h"
#include "UI/Views/Common/EditorWheelController.h"
#include <optional>

class EditorTouchController;
class EditorPenController;

class PianoRollController {
public:
    explicit PianoRollController(PianoRollCanvasItem *item);
    PianoRollScene scene;
    PianoRollPitchEditor pitch;
    PianoRollNoteEditor notes;
    PianoRollTextEditor text;
    PianoRollRenderer renderer;
    AutoPageTurnAnimator pageTurnAnimator;

    void updateScrollBars() const;
    void setDataContext(SingingClip *newClip);
    int centeredKeyboardOffset() const;
    void initializeCamera();
    void resize();
    void show();
    void setTrackColorIndex(const int index);
    bool centerAt(const double tick, const double keyIndex);
    bool setViewScale(const double horizontal, const double vertical);
    int horizontalBarValue() const;
    void setHorizontalBarValue(const int value);
    void setPlaybackPosition(const double tick);
    void setAutoPageTurn(const bool enabled);
    void handleAutoPageTurn(const bool justEnabled = false);
    void updateAutoPageTurnAvailability();
    HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus, const bool animated);
    void horizontalScale(QWheelEvent *event);
    void verticalScale(QWheelEvent *event);
    void horizontalScroll(QWheelEvent *event);
    void verticalScroll(QWheelEvent *event);
    Qt::Orientations edgeAutoScrollAxes() const;
    void prepareEdgeAutoScroll(const QPointF &pressPosition);
    void disarmEdgeAutoScroll();
    void updateEdgeAutoScrollState(const QPointF &pointerPosition);
    void continueEdgeDragAt(const QPointF &viewportPosition, const Qt::KeyboardModifiers modifiers);
    void onEdgeAutoScrollFrame(const double dtMs);
    void syncNoteHandleFrame();
    void updateNoteCursor(const QPointF &viewportPosition, const Qt::KeyboardModifiers modifiers);
    void abortPointerInteractions();
    void mousePress(QMouseEvent *event);
    void mouseMove(QMouseEvent *event);
    void mouseRelease(QMouseEvent *event);

    bool cameraInitialized = false;
    bool viewportPositionPending = false;
    std::optional<QPointF> pendingCenter;
    std::optional<QPointF> pendingScale;
    int hoveredKey = -1;
    EditorWheelController wheel;
    EditorTouchController *touchController = nullptr;
    EditorPenController *penController = nullptr;
    bool primaryPointerDown = false;
    bool autoPageTurn = true;
    bool autoPageTurnAvailable = false;
    EdgeAutoScroller edgeAutoScroller;
};
