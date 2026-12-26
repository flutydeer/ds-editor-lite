#pragma once

#include "Model/AppStatus/EditorPreview.h"
#include "Modules/Audio/utils/MidiNotePreview.h"
#include "UI/Views/Common/EditorSelectionUtils.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include <QSet>
#include <QPointF>
#include <QString>
#include <QRectF>
#include <optional>

class Note;
class QMouseEvent;
struct PianoRollScene;
struct PianoRollPastePreviewData;
enum class EditSessionEndReason;

class PianoRollNoteEditor {
public:
    explicit PianoRollNoteEditor(PianoRollScene &scene);
    enum class Interaction { None, Move, ResizeLeft, ResizeRight, Draw, RectSelect };

    struct PastePreviewNote {
        int localStart = 0;
        int length = 0;
        int keyIndex = 60;
        QString lyric;
        QString pronunciation;
        bool pronunciationEdited = false;
        bool overlapped = false;
    };

    struct NoteContextTarget {
        Note *note = nullptr;
        bool pronunciation = false;
    };

    Note *noteAt(const QPointF &viewportPosition) const;
    bool noteHandleFrameVisible(bool touch = EditorPointer::touchAffordanceActive()) const;
    Note *framedNote(bool touch = EditorPointer::touchAffordanceActive()) const;
    bool noteEditingEnabled() const;
    Interaction noteInteractionAt(const Note *note, const QPointF &viewportPosition) const;
    static EditorResizeUtils::HorizontalEdge horizontalEdgeOf(const Interaction interaction);
    void clearSplitPreview();
    void updateSplitPreview(const QPointF &viewportPosition);
    void showSplitPreview(const int noteId, const int globalTick);
    void setPastePreview(const PianoRollPastePreviewData &data, const int globalTick);
    void clearPastePreview();
    Note *pronunciationAt(const QPointF &viewportPosition) const;
    Note *noteForSelectionAt(const QPointF &viewportPosition) const;
    NoteContextTarget noteContextTargetAt(const QPointF &viewportPosition) const;
    void beginDrawNote(const QPointF &viewportPosition);
    void updateContextNoteSelection(const Note *note);
    void onModifierChange(const Qt::KeyboardModifiers modifiers);
    void press(QMouseEvent *event);
    bool release();

    void synchronizeSelection(const QList<int> &selection);
    void cancel();
    void resetForClip();
    void beginErase(const QPointF &position);
    void dragTo(const QPointF &position, Qt::KeyboardModifiers modifiers);
    [[nodiscard]] Qt::Orientations autoScrollAxes() const;
    [[nodiscard]] bool extendsScene() const;

    [[nodiscard]] bool active() const {
        return interaction != Interaction::None || noteErasing;
    }

    [[nodiscard]] bool erasing() const {
        return noteErasing;
    }

    [[nodiscard]] Qt::KeyboardModifiers lastModifiers() const {
        return dragModifiers;
    }

    // The arrangement preview and the visible note share the same moving boundary.
    [[nodiscard]] EditorPreview::Note projectedNote(const Note &note) const;
    [[nodiscard]] EditorPreview::Note displayedNote(const Note &note) const;
    [[nodiscard]] std::optional<EditorPreview::Note> draft() const;

    [[nodiscard]] bool showingCopies() const {
        return copyDrag && interactionMoved;
    }

    [[nodiscard]] bool selected(int id) const {
        return selectedNoteIds.contains(id);
    }

    [[nodiscard]] bool erased(int id) const {
        return erasedNoteIds.contains(id);
    }

    [[nodiscard]] int tickDelta() const {
        return interactionDeltaTick;
    }

    [[nodiscard]] const QList<PastePreviewNote> &pastePreview() const {
        return pastePreviewNotes;
    }

    [[nodiscard]] std::optional<QRectF> selectionRect() const;

    struct SplitPreview {
        int tick;
        int keyIndex;
    };

    [[nodiscard]] std::optional<SplitPreview> splitPreview() const;

private:
    void discardNoteInteraction();
    void finishNoteErase(const EditSessionEndReason reason);
    void eraseNoteAt(const QPointF &viewportPosition);
    void updateInteractionDelta(const QPointF &position, const Qt::KeyboardModifiers modifiers);
    void updateRubberBandSelection(const QPointF &viewportPosition);
    void updateDrawNote(const QPointF &viewportPosition);
    QList<int> orderedNoteIds() const;
    void syncNoteSelection(const QList<int> &selection);
    int framedNoteId(bool touch = EditorPointer::touchAffordanceActive()) const;
    void beginNoteEditSession(const QList<int> &noteIds, const bool wholeClipScope = false);
    void finishNoteEditSession(const EditSessionEndReason reason);
    void publishNoteEditPreview() const;
    void updateAudition();
    void resetNoteInteraction();
    EditorSelectionUtils::PressResult updateNoteSelection(const Note *note,
                                                          const Qt::KeyboardModifiers modifiers);

    PianoRollScene &m_scene;
    MidiNotePreview audition;
    EditorSelectionUtils::OrderedSelectionModel noteSelection;
    QSet<int> selectedNoteIds;
    Interaction interaction = Interaction::None;
    int interactionNoteId = -1;
    int interactionStart = 0;
    int interactionLength = 0;
    int interactionKey = 60;
    int interactionDeltaTick = 0;
    int interactionDeltaKey = 0;
    int interactionMinimumLength = 1;
    bool interactionMoved = false;
    bool copyDrag = false;
    Qt::KeyboardModifiers dragModifiers;
    bool jointResizeActive = false;
    int jointNeighborId = -1;
    int drawStart = 0;
    int drawEnd = 0;
    int drawKey = 60;
    int splitPreviewNoteId = -1;
    int splitPreviewTick = 0;
    QPointF rubberBandStart;
    QPointF rubberBandEnd;
    QList<PastePreviewNote> pastePreviewNotes;
    bool noteErasing = false;
    QList<int> erasedNoteIds;
    quint64 noteEditSessionId = 0;
    double mouseDownTick = 0.0;
    int mouseDownKey = 60;
    QList<int> rubberBandBaseSelection;
    quint64 noteEraseSessionId = 0;
};
