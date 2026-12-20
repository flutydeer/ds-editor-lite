#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "Model/AppStatus/EditorPreview.h"
#include "UI/Views/Common/EditorViewportController.h"
#include "UI/Views/Common/EditorPenTarget.h"
#include <lite/History/HistoryFocus.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <QFont>
#include <QPointer>

class PianoRollCanvasItem;

struct PianoRollScene {
    explicit PianoRollScene(PianoRollCanvasItem *item);
    EditorPenEraser penEraserAction() const;
    enum class InlineEditField { None, Lyric, Pronunciation };
    PianoRollCanvasItem *const canvas;
    QPointer<SingingClip> clip;
    int trackColorIndex = 0;
    int sceneLengthExtension = 0;
    ClipEditorGlobal::PianoRollEditMode editMode = ClipEditorGlobal::Select;
    EditorViewportController viewport;
    // Last known pointer position in canvas coordinates. Timer-driven auto
    // scroll must read this instead of QCursor::pos(), which does not follow a
    // finger across the glass.
    QPointF lastPointerPosition;
    double playbackPosition = 0.0;
    double lastPlaybackPosition = 0.0;
    static constexpr int noteFontPixelSize = 13;
    InlineEditField inlineEditField = InlineEditField::None;
    int inlineEditingNoteId = -1;

    [[nodiscard]] double horizontalScale() const;
    [[nodiscard]] double verticalScale() const;
    [[nodiscard]] double horizontalOffset() const;
    [[nodiscard]] double verticalOffset() const;
    QSizeF scrollContentSize() const;
    int effectiveSceneLength() const;
    void setSceneLengthExtension(const int ticks);
    double startTick() const;
    double endTick() const;
    double topKeyIndex() const;
    double bottomKeyIndex() const;
    double centerKeyIndex() const;
    QPointF scenePositionAt(const QPointF &viewportPosition) const;
    int keyAt(const QPointF &viewportPosition) const;
    double localTickAt(const QPointF &viewportPosition) const;
    [[nodiscard]] EditorPenEraser penEraseIntent() const;
    QFont lyricFont() const;
    QRectF noteViewportRect(const Note *note) const;
    void scheduleSnapshot() const;
    QRectF noteSceneRect(const Note *note) const;
    QRectF noteSceneRect(const EditorPreview::Note &note) const;
    QRectF focusSceneRect(const HistoryFocus &focus, QList<int> *resolvedIds = nullptr) const;
    bool ensureSceneRectVisible(const QRectF &rect, const double xMargin, const double yMargin,
                                const bool animated);
    double pixelsPerTick() const;
    double sceneWidth() const;
    double sceneHeight() const;
};
