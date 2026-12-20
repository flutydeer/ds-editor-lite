#include "PianoRollTextEditor.h"
#include "PianoRollScene.h"
#include "PianoRollNoteEditor.h"
#include "PianoRollCanvasItem.h"
#include "NoteErrorToolTipController.h"
#include "NoteLyricPresentation.h"
#include "NoteLyricToolTipController.h"
#include "PianoRollUtils.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include <lite/Support/ObjectContext.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <algorithm>
#include <cmath>

using namespace ClipEditorGlobal;
using InlineEditField = PianoRollScene::InlineEditField;

PianoRollTextEditor::PianoRollTextEditor(PianoRollScene &scene, const PianoRollNoteEditor &notes)
    : inlineEditor(new QuickInlineTextEdit(scene.canvas)), m_scene(scene), m_notes(notes) {
    initializeInlineEditor();
    initializeLyricToolTip();
}

PianoRollTextEditor::~PianoRollTextEditor() = default;

void PianoRollTextEditor::initializeInlineEditor() {
    ObjectContext::connect(inlineEditor, &QuickInlineTextEdit::textSubmitted, m_scene.canvas,
                           [this](const QString &text) { submitInlineText(text); });
    ObjectContext::connect(
        inlineEditor, &QuickInlineTextEdit::navigationRequested, m_scene.canvas,
        [this](const QString &text, const bool backwards) { navigateInlineText(text, backwards); });
    ObjectContext::connect(inlineEditor, &QuickInlineTextEdit::editCancelled, m_scene.canvas,
                           [this] { cancelInlineEdit(); });
}

bool PianoRollTextEditor::overErrorBadge(const QPoint &globalPosition) const {
    return errorToolTip->isOverVisibleBadge(globalPosition);
}

void PianoRollTextEditor::initializeLyricToolTip() {
    lyricToolTip = std::make_unique<NoteLyricToolTipController>(m_scene.canvas);
    errorToolTip = std::make_unique<NoteErrorToolTipController>(m_scene.canvas);
}

// An error badge has its own hit area outside the note body.
const Note *PianoRollTextEditor::errorBadgeAt(const QPointF &viewportPosition) const {
    if (!m_scene.clip)
        return nullptr;
    const auto &errors = m_scene.clip->noteInferenceErrors();
    if (errors.isEmpty())
        return nullptr;
    for (auto iterator = m_scene.clip->notes().rbegin(); iterator != m_scene.clip->notes().rend();
         ++iterator) {
        const auto *note = *iterator;
        if (m_notes.erased(note->id()) || !errors.contains(note->id()))
            continue;
        if (PianoRollUtils::noteErrorBadgeRect(m_scene.noteViewportRect(note))
                .contains(viewportPosition))
            return note;
    }
    return nullptr;
}

void PianoRollTextEditor::updateHoverToolTips(const QPointF &viewportPosition) {
    if (!m_scene.clip) {
        hideHoverToolTips();
        return;
    }

    // The error badge outranks the elided-lyric tooltip: a pointer resting
    // on the badge asks why the note is silent
    if (const auto *badgeNote = errorBadgeAt(viewportPosition)) {
        lyricToolTip->hide();
        showErrorToolTip(badgeNote->id(),
                         m_scene.clip->noteInferenceErrors().value(badgeNote->id()),
                         m_scene.noteViewportRect(badgeNote), true);
        return;
    }
    if (errorToolTip)
        errorToolTip->hide();

    auto *note = m_notes.noteAt(viewportPosition);
    const bool editing = inlineEditor && inlineEditor->isEditing();
    if (!note || editing) {
        hideHoverToolTips();
        return;
    }

    const auto noteRect = m_scene.noteViewportRect(note);
    const QRectF visibleRect(QPointF(), QSizeF(m_scene.canvas->size()));
    const auto font = m_scene.lyricFont();
    const auto layout =
        NoteLyricPresentation::layout(EditorItemGeometry::noteItemBounds(noteRect), note->lyric(),
                                      font, m_scene.horizontalScale());
    if (!NoteLyricPresentation::isElidedInRect(layout, note->lyric(), font, visibleRect)) {
        hideHoverToolTips();
        return;
    }

    const auto visibleNoteRect = noteRect.intersected(visibleRect).toAlignedRect();
    lyricToolTip->showFor(
        note->id(), note->lyric(),
        {m_scene.canvas->mapToGlobal(visibleNoteRect.topLeft()).toPoint(), visibleNoteRect.size()});
}

void PianoRollTextEditor::showErrorToolTip(const int noteId, const NoteInferenceErrorInfo &error,
                                           const QRectF &noteRect, const bool delayed) {
    // Anchor the card on the badge the pointer rests on, not on the note:
    // the note's visible rect drifts with zoom and viewport clipping, and
    // the card gap would land right on the badge, which hangs above the
    // note's top edge
    const QRectF visibleRect(QPointF(), QSizeF(m_scene.canvas->size()));
    const auto badgeRect =
        PianoRollUtils::noteErrorBadgeRect(noteRect).intersected(visibleRect).toAlignedRect();
    // The task detail replaces the generic body when present: repeating the
    // generic explanation next to its specific cause is just noise
    auto message =
        error.detail.isEmpty() ? PianoRollUtils::noteInferenceErrorText(error) : error.detail;
    const QRect screenAnchor = {m_scene.canvas->mapToGlobal(badgeRect.topLeft()).toPoint(),
                                badgeRect.size()};
    if (delayed)
        errorToolTip->hoverFor(noteId, PianoRollUtils::noteInferenceErrorTitle(error.reason),
                               message, screenAnchor);
    else
        errorToolTip->showFor(noteId, PianoRollUtils::noteInferenceErrorTitle(error.reason),
                              message, screenAnchor);
}

void PianoRollTextEditor::hideHoverToolTips() {
    if (lyricToolTip)
        lyricToolTip->hide();
    if (errorToolTip)
        errorToolTip->hide();
}

QRect PianoRollTextEditor::inlineAnchorRect(const QRectF &bounds) const {
    const auto viewportRect = m_scene.canvas->boundingRect().toAlignedRect();
    // The field includes both rounded endpoints of the note or pronunciation outline.
    QRect anchorRect(bounds.topLeft().toPoint(), bounds.bottomRight().toPoint());
    const int width = std::min(viewportRect.width(), std::max(40, anchorRect.width()));
    const int height = std::min(viewportRect.height(), std::max(20, anchorRect.height()));
    anchorRect.setSize({width, height});
    anchorRect.moveLeft(std::clamp(anchorRect.left(), 0, viewportRect.width() - width));
    anchorRect.moveTop(std::clamp(anchorRect.top(), 0, viewportRect.height() - height));
    return anchorRect;
}

QuickInlineTextEdit::Style PianoRollTextEditor::inlineStyle(const QString &label) const {
    QuickInlineTextEdit::Style style;
    style.horizontalPadding = 2;
    style.fullBorder = true;
    style.sunken = true;
    style.accessibleName = label;
    return style;
}

void PianoRollTextEditor::startLyricEdit(Note *note) {
    if (!note || !inlineEditor)
        return;
    if (m_scene.inlineEditField == InlineEditField::Lyric &&
        m_scene.inlineEditingNoteId == note->id() && inlineEditor->isEditing()) {
        return;
    }
    hideHoverToolTips();
    finishInlineEditing();
    m_scene.inlineEditField = InlineEditField::Lyric;
    m_scene.inlineEditingNoteId = note->id();
    QFont font = m_scene.canvas->canvasFont();
    font.setPixelSize(m_scene.noteFontPixelSize);
    const auto bounds = EditorItemGeometry::noteItemBounds(m_scene.noteViewportRect(note));
    if (!inlineEditor->showAt(inlineAnchorRect(bounds), note->lyric(), font,
                              inlineStyle(PianoRollCanvasItem::tr("Lyric")), true))
        cancelInlineEdit();

    m_scene.scheduleSnapshot();
}

void PianoRollTextEditor::startPronunciationEdit(Note *note) {
    if (!note || !inlineEditor)
        return;
    if (m_scene.inlineEditField == InlineEditField::Pronunciation &&
        m_scene.inlineEditingNoteId == note->id() && inlineEditor->isEditing()) {
        return;
    }
    hideHoverToolTips();
    finishInlineEditing();
    m_scene.inlineEditField = InlineEditField::Pronunciation;
    m_scene.inlineEditingNoteId = note->id();
    const auto pronunciationRect =
        NoteLyricPresentation::pronunciationBounds(m_scene.noteViewportRect(note));
    QFont font = m_scene.canvas->canvasFont();
    font.setPixelSize(m_scene.noteFontPixelSize);
    const auto pronunciation = note->pronunciation();
    const auto text = pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
    if (!inlineEditor->showAt(inlineAnchorRect(pronunciationRect), text, font,
                              inlineStyle(PianoRollCanvasItem::tr("Pronunciation"))))
        cancelInlineEdit();

    m_scene.scheduleSnapshot();
}

void PianoRollTextEditor::finishInlineEditing() {
    if (inlineEditor && inlineEditor->isEditing())
        inlineEditor->submit();
}

void PianoRollTextEditor::cancelInlineEdit() {
    m_scene.inlineEditField = InlineEditField::None;
    m_scene.inlineEditingNoteId = -1;
    m_scene.scheduleSnapshot();
}

void PianoRollTextEditor::submitInlineText(const QString &text) {
    const auto field = m_scene.inlineEditField;
    const auto noteId = m_scene.inlineEditingNoteId;
    cancelInlineEdit();
    if (!m_scene.clip)
        return;
    const auto *note = m_scene.clip->findNoteById(noteId);
    if (!note)
        return;
    if (field == InlineEditField::Lyric) {
        auto lyric = text.trimmed();
        if (lyric.isEmpty())
            lyric = appOptions->general()->defaultLyricForLanguage(note->language());
        if (lyric != note->lyric())
            clipController->onNoteLyricEdited(noteId, lyric);
    } else if (field == InlineEditField::Pronunciation) {
        const auto pronunciation = note->pronunciation();
        const auto displayText =
            pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
        const auto editedText = text.trimmed();
        if (editedText != displayText && editedText != pronunciation.edited)
            clipController->onNotePronunciationEdited(noteId, editedText);
    }
}

void PianoRollTextEditor::navigateInlineText(const QString &text, const bool backwards) {
    const auto currentId = m_scene.inlineEditingNoteId;
    submitInlineText(text);
    if (!m_scene.clip)
        return;
    const auto ordered = m_scene.clip->notes().toList();
    const auto current =
        std::find_if(ordered.begin(), ordered.end(),
                     [currentId](const Note *note) { return note->id() == currentId; });
    if (current == ordered.end())
        return;
    const auto index = static_cast<qsizetype>(std::distance(ordered.begin(), current));
    const auto target = backwards ? index - 1 : index + 1;
    if (target < 0 || target >= ordered.size())
        return;
    clipController->selectNotes({ordered.at(target)->id()}, true);
    startLyricEdit(ordered.at(target));
}
