#pragma once

#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <memory>

class Note;
class NoteLyricToolTipController;
class NoteErrorToolTipController;
struct NoteInferenceErrorInfo;
class PianoRollNoteEditor;
struct PianoRollScene;

class PianoRollTextEditor {
public:
    PianoRollTextEditor(PianoRollScene &scene, const PianoRollNoteEditor &notes);
    ~PianoRollTextEditor();

    const Note *errorBadgeAt(const QPointF &viewportPosition) const;
    void updateHoverToolTips(const QPointF &viewportPosition);
    void showErrorToolTip(const int noteId, const NoteInferenceErrorInfo &error,
                          const QRectF &noteRect, const bool delayed = false);
    void hideHoverToolTips();
    void startLyricEdit(Note *note);
    void startPronunciationEdit(Note *note);
    void finishInlineEditing();

    [[nodiscard]] bool overErrorBadge(const QPoint &globalPosition) const;
    QuickInlineTextEdit *const inlineEditor;

private:
    void initializeInlineEditor();
    void initializeLyricToolTip();
    QRect inlineAnchorRect(const QRectF &bounds) const;
    QuickInlineTextEdit::Style inlineStyle(const QString &label) const;
    void cancelInlineEdit();
    void submitInlineText(const QString &text);
    void navigateInlineText(const QString &text, const bool backwards);

    PianoRollScene &m_scene;
    const PianoRollNoteEditor &m_notes;
    std::unique_ptr<NoteLyricToolTipController> lyricToolTip;
    std::unique_ptr<NoteErrorToolTipController> errorToolTip;
};
