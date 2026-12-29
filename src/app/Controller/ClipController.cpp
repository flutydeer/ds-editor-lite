#include "ClipController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "ClipController_p.h"
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"
#include "PianoRollNoteCommit.h"

#include "EditorViewController.h"
#include "TrackController.h"
#include "Global/ControllerGlobal.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/Utils/NotePasteUtils.h>
#include <lite/ProjectModel/Utils/NoteResizeUtils.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include "Model/AppStatus/AppStatus.h"
#include "Model/AppOptions/AppOptions.h"
#include <lite/History/HistoryFocus.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/Support/ObjectContext.h>
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"
#include "Modules/FillLyric/Utils/TextTagger.h"
#include "UI/Dialogs/Note/NoteEditGuard.h"
#include "UI/Dialogs/Search/SearchDialog.h"
#include <lite/MusicBase/TimelineSnapUtils.h>

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMimeData>
#include <QPair>
#include <QSet>

#include <algorithm>
#include <limits>

namespace {
    Automation::CoreRuntime *automationRuntime() {
        return AppContext::instance<Automation::CoreRuntime>();
    }

    Automation::CommandContext commandContext(const Automation::CoreRuntime &runtime) {
        return {.expected = runtime.documentVersion(),
                .source = Automation::InvocationSource::TrustedGui};
    }

    // Returns the canonical (time-ordered) indices of the selected notes when
    // the selection forms a single contiguous run, otherwise empty. An empty
    // result also covers a selection with gaps, duplicates, or notes that no
    // longer exist in the clip.
    QList<int> contiguousSelectionIndices(const SingingClip *clip,
                                          const QList<int> &selectedNoteIds) {
        if (!clip || selectedNoteIds.isEmpty())
            return {};

        const auto ordered = clip->notes().toList();
        QList<int> indices;
        indices.reserve(selectedNoteIds.size());
        for (const auto id : selectedNoteIds) {
            const auto it = std::find_if(ordered.cbegin(), ordered.cend(),
                                         [id](const Note *note) { return note->id() == id; });
            if (it == ordered.cend())
                return {};
            indices.append(static_cast<int>(std::distance(ordered.cbegin(), it)));
        }

        std::sort(indices.begin(), indices.end());
        for (int i = 1; i < indices.size(); ++i) {
            if (indices.at(i) != indices.at(i - 1) + 1)
                return {};
        }
        return indices;
    }

    Automation::GuiDocumentCommandContext
        guiDocumentContext(const Automation::CoreRuntime &runtime) {
        Q_ASSERT(runtime.windowId());
        const auto version = runtime.documentVersion();
        return {.documentId = version.documentId,
                .expectedRevision = version.revision,
                .windowId = *runtime.windowId(),
                .source = Automation::InvocationSource::TrustedGui};
    }

    Automation::NoteWordEditDto wordEditDto(const Note &note) {
        const auto properties = Note::WordProperties::fromNote(note);
        return {
            .noteId = Automation::NoteId(note.id()),
            .lyric = properties.lyric,
            .language = properties.language,
            .pronunciation = properties.pronunciation,
            .pronunciationCandidates = properties.pronCandidates,
            .phonemes = properties.phonemes,
        };
    }

    QList<Automation::NoteWordEditDto> filledWordEdits(const QList<Note *> &notes,
                                                      const LyricResult &result) {
        QList<Automation::NoteWordEditDto> edits;
        qsizetype index = 0;
        for (const auto *note : notes) {
            auto edit = wordEditDto(*note);
            if (!result.skipSlur || !note->isSlur()) {
                if (index == result.langNotes.size())
                    break;
                const auto &word = result.langNotes.at(index++);
                edit.lyric = word.lyric;
                if (Note::isSlurLyric(word.lyric) || Note::isSyllabificationLyric(word.lyric))
                    edit.phonemes = {};
                // An unroutable token keeps the note's language unspecified.
                edit.language = word.language == QLatin1String("unknown") ? QString() : word.language;
                edit.pronunciation = Pronunciation(word.syllable, word.syllableRevised);
                edit.pronunciationCandidates = word.candidates;
                edit.replacePronunciation = word.revised;
                edit.replacePronunciationCandidates = true;
            }
            edits.append(std::move(edit));
        }
        return edits;
    }

    void revealInsertedNotes(SingingClip *clip, const Automation::MutationResult &mutation) {
        if (!clip)
            return;
        HistoryFocus focus;
        focus.kind = HistoryFocusKind::PianoRollNotes;
        focus.revealMode = FocusRevealMode::FitAll;
        focus.containerId = clip->id();
        focus.ticksAreLocal = true;
        focus.tickStart = std::numeric_limits<double>::max();
        focus.tickEnd = std::numeric_limits<double>::lowest();
        focus.valueStart = std::numeric_limits<double>::max();
        focus.valueEnd = std::numeric_limits<double>::lowest();
        for (const auto &object : mutation.affectedObjects) {
            if (object.kind != Automation::ObjectKind::Note)
                continue;
            const auto *note = clip->findNoteById(object.value);
            if (!note)
                continue;
            focus.objectIds.append(note->id());
            focus.tickStart = qMin(focus.tickStart, static_cast<double>(note->localStart()));
            focus.tickEnd =
                qMax(focus.tickEnd, static_cast<double>(note->localStart() + note->length()));
            focus.valueStart = qMin(focus.valueStart, static_cast<double>(note->keyIndex()));
            focus.valueEnd = qMax(focus.valueEnd, static_cast<double>(note->keyIndex()));
        }
        if (!focus.objectIds.isEmpty())
            editorViewController->revealFocus(focus);
    }
}

ClipController::ClipController(QObject *parent)
    : QObject(parent), d_ptr(new ClipControllerPrivate(this)) {
    ObjectContext::connect(appStatus, &AppStatus::noteSelectionChanged, this,
                           [this] { emit hasSelectedNotesChanged(hasSelectedNotes()); });
}

ClipController::~ClipController() {
    delete d_ptr;
}

LITE_SINGLETON_IMPLEMENT_INSTANCE(ClipController)

Clip *ClipController::clip() {
    Q_D(ClipController);
    return d->m_clip;
}

void ClipController::setClip(Clip *clip) {
    Q_D(ClipController);
    d->m_clip = clip;
    emit canSelectAllChanged(canSelectAll());
    emit hasSelectedNotesChanged(hasSelectedNotes());
}

bool ClipController::copySelectedNotesWithParams() const {
    Q_D(const ClipController);
    const auto info = d->buildNoteParamsInfo();
    if (!info) {
        qWarning() << "Failed to copy notes with parameters:" << info.getError().message;
        return false;
    }
    if (info.get().payload.isEmpty())
        return false;

    const auto jObj = NotesParamsInfo::serializeToJson(info.get());
    QJsonDocument jDoc(jObj);
    const auto array = jDoc.toJson(QJsonDocument::Compact);

    const auto data = new QMimeData;
    data->setData(ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams), array);
    QGuiApplication::clipboard()->setMimeData(data);
    qDebug() << QString("Copied %1 notes").arg(info.get().payload.notes.count());
    return true;
}

void ClipController::cutSelectedNotesWithParams() {
    if (copySelectedNotesWithParams())
        onDeleteSelectedNotes();
}

void ClipController::pasteNotesWithParams(const NotesParamsInfo &info, int tick) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    Track *targetTrack = nullptr;
    auto *targetClip = appModel->findClipById(appStatus->activeClipId.get(), targetTrack);
    if (!targetClip || targetClip->clipType() != Clip::Singing || !targetTrack)
        return;

    const auto &payload = info.payload;
    if (payload.isEmpty())
        return;

    auto *singingClip = static_cast<SingingClip *>(targetClip);

    const auto quantize = TimelineSnapUtils::quantizeToTicks(appStatus->pianoRollQuantize);
    const auto snappedTick = TimelineSnapUtils::snapNearest(tick, quantize, appModel->timeline());

    auto clipProperties = Clip::ClipCommonProperties(*singingClip);
    const auto pastePlan =
        NotePasteUtils::plan(clipProperties, tick, snappedTick,
                             {.start = payload.sourceStart, .end = payload.sourceEnd});

    const auto result =
        runtime->notes().pasteNotes(commandContext(*runtime), Automation::ClipId(singingClip->id()),
                                    pastePlan.localAnchor, payload);
    if (result && result.get().changed)
        revealInsertedNotes(singingClip, result.get());
}

bool ClipController::canSelectAll() const {
    Q_D(const ClipController);
    if (!d->m_clip)
        return false;
    if (d->m_clip->clipType() != Clip::Singing)
        return false;
    const auto singingClip = static_cast<SingingClip *>(d->m_clip.data());
    if (singingClip->notes().count() == 0)
        return false;
    // TODO: 仅在选择和绘制模式下可全选
    return true;
}

bool ClipController::hasSelectedNotes() const {
    Q_D(const ClipController);
    if (!d->m_clip)
        return false;
    if (d->m_clip->clipType() != Clip::Singing)
        return false;
    const auto singingClip = static_cast<SingingClip *>(d->m_clip.data());
    if (singingClip->notes().count() == 0)
        return false;
    const auto selectedNotes = appStatus->selectedNotes;
    return !selectedNotes.get().isEmpty();
}

void ClipController::onClipPropertyChanged(const Clip::ClipCommonProperties &args) {
    trackController->onClipPropertyChanged(args);
}

void ClipController::onRemoveNotes(const QList<int> &notesId) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    QList<Automation::NoteId> ids;
    ids.reserve(notesId.size());
    for (const auto id : notesId)
        ids.append(Automation::NoteId(id));
    runtime->notes().removeNotes(commandContext(*runtime), Automation::ClipId(d->m_clip->id()),
                                 ids);
}

std::optional<Automation::NoteId> ClipController::onInsertNote(Automation::NoteDraftDto note) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return std::nullopt;
    return PianoRollNoteCommit::insert(*runtime, Automation::ClipId(d->m_clip->id()),
                                       std::move(note));
}

std::optional<Automation::NoteId> ClipController::onSplitNote(const Automation::NoteId noteId,
                                                              Automation::NoteDraftDto newNote,
                                                              const int newLength) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return std::nullopt;
    return PianoRollNoteCommit::split(*runtime, Automation::ClipId(d->m_clip->id()), noteId,
                                      std::move(newNote), newLength);
}

void ClipController::onMoveNotes(const QList<int> &notesId, const int deltaTick,
                                 const int deltaKey) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    QList<Automation::NoteId> ids;
    for (const auto id : notesId)
        ids.append(Automation::NoteId(id));
    runtime->notes().moveNotes(commandContext(*runtime), Automation::ClipId(d->m_clip->id()), ids,
                               deltaTick, deltaKey);
}

QList<int> ClipController::onDuplicateNotes(const QList<int> &noteIds, const int deltaTick,
                                            const int deltaKey) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing || noteIds.isEmpty())
        return {};
    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    auto minimumStart = std::numeric_limits<int>::max();
    for (const auto id : noteIds) {
        if (const auto *note = singingClip->findNoteById(id))
            minimumStart = std::min(minimumStart, note->localStart());
    }
    if (minimumStart == std::numeric_limits<int>::max())
        return {};
    const auto targetStart = minimumStart + deltaTick;
    if (targetStart < 0)
        return {};
    QList<Automation::NoteId> ids;
    ids.reserve(noteIds.size());
    for (const auto id : noteIds)
        ids.append(Automation::NoteId(id));
    const auto result = runtime->notes().duplicateNotes(
        commandContext(*runtime), Automation::ClipId(singingClip->id()), ids,
        Automation::ClipId(singingClip->id()), targetStart, deltaKey);
    if (!result || !result.get().changed)
        return {};
    QList<int> createdIds;
    for (const auto &object : result.get().affectedObjects) {
        if (object.kind == Automation::ObjectKind::Note)
            createdIds.append(object.value);
    }
    revealInsertedNotes(singingClip, result.get());
    return createdIds;
}

void ClipController::onResizeNotesLeft(const QList<int> &notesId, const int deltaTick,
                                       const int minimumLength) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    QList<Automation::NoteId> ids;
    for (const auto id : notesId)
        ids.append(Automation::NoteId(id));
    runtime->notes().resizeNotesLeft(commandContext(*runtime), Automation::ClipId(d->m_clip->id()),
                                     ids, deltaTick, minimumLength);
}

void ClipController::onResizeNotesRight(const QList<int> &notesId, const int deltaTick,
                                        const int minimumLength) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    QList<Automation::NoteId> ids;
    for (const auto id : notesId)
        ids.append(Automation::NoteId(id));
    runtime->notes().resizeNotesRight(commandContext(*runtime), Automation::ClipId(d->m_clip->id()),
                                      ids, deltaTick, minimumLength);
}

void ClipController::onResizeNotesSharedBoundary(const int leftNoteId, const int rightNoteId,
                                                 const int deltaTick,
                                                 const int minimumLength) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    runtime->notes().resizeNotesSharedBoundary(commandContext(*runtime),
                                               Automation::ClipId(d->m_clip->id()),
                                               Automation::NoteId(leftNoteId),
                                               Automation::NoteId(rightNoteId), deltaTick,
                                               minimumLength);
}

void ClipController::onAdjustPhonemeOffset(const int noteId, const QList<int> &offsets) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    runtime->notes().setPhonemeOffsets(commandContext(*runtime),
                                       Automation::ClipId(d->m_clip->id()),
                                       Automation::NoteId(noteId), offsets);
}

void ClipController::onResetPhonemeOffsets(WindowDialogs::Owner parent) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    const auto selectedNotes =
        ClipControllerPrivate::selectedNotesFromId(appStatus->selectedNotes, singingClip);
    if (selectedNotes.isEmpty())
        return;

    // Compute the full cascade reset closure up front (pure function of current
    // edited offsets + baseline, so the order of reset does not matter).
    const auto closure =
        SingingClipPhonemeNormalizer::collectCascadeResetRoots(*singingClip, selectedNotes);

    // Spillover: words reset beyond the user's selection, so ask before executing.
    QSet<const Note *> selectedSet;
    for (const auto note : selectedNotes) {
        if (note)
            selectedSet.insert(note);
    }
    int spilloverCount = 0;
    QStringList spilloverNames;
    for (const auto root : closure) {
        if (!root || selectedSet.contains(root))
            continue;
        spilloverCount++;
        spilloverNames.append(tr("%1 (%2)").arg(
            root->lyric().trimmed().isEmpty() ? QStringLiteral("?") : root->lyric().trimmed(),
            appModel->getBarBeatTickTime(root->globalStart())));
    }
    if (spilloverCount > 0) {
        constexpr int cancelButtonId = 0;
        constexpr int resetButtonId = 1;
        MessageDialog dialog(tr("Reset phoneme durations"),
                             tr("To avoid phoneme overlap, %1 adjacent word(s) will also be "
                                "reset:\n%2\n\nReset them?")
                                 .arg(QString::number(spilloverCount), spilloverNames.join('\n')),
                             parent);
        dialog.setProjectModal();
        dialog.addAccentButton(tr("Reset"), resetButtonId, DialogCommand::AcceptRole);
        dialog.addButton(tr("Cancel"), cancelButtonId, DialogCommand::RejectRole);
        if (dialog.exec() != resetButtonId)
            return;
    }

    QList<Automation::NoteId> ids;
    for (const auto root : closure)
        ids.append(Automation::NoteId(root->id()));
    runtime->notes().resetPhonemeOffsets(commandContext(*runtime),
                                         Automation::ClipId(singingClip->id()), ids);
}

//

void ClipController::selectNotes(const QList<int> &notesId, const bool unselectOther) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    auto selectedNotes = appStatus->selectedNotes.get();
    if (unselectOther)
        selectedNotes.clear();

    selectedNotes.append(notesId);
    QList<Automation::NoteId> ids;
    ids.reserve(selectedNotes.size());
    for (const auto id : selectedNotes)
        ids.append(Automation::NoteId(id));
    runtime->facade().setSelectedNotes(
        guiDocumentContext(*runtime), Automation::ClipId(d->m_clip->id()), ids);
}

void ClipController::unselectNotes(const QList<int> &notesId) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    auto selectedNotes = appStatus->selectedNotes.get();
    for (const auto id : notesId)
        selectedNotes.removeIf([=](const int note) { return note == id; });
    QList<Automation::NoteId> ids;
    ids.reserve(selectedNotes.size());
    for (const auto id : selectedNotes)
        ids.append(Automation::NoteId(id));
    runtime->facade().setSelectedNotes(
        guiDocumentContext(*runtime), Automation::ClipId(d->m_clip->id()), ids);
}

void ClipController::onParamEdited(const ParamInfo::Name name, const QList<Curve *> &curves) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    QList<Automation::CurveDraftDto> drafts;
    drafts.reserve(curves.size());
    for (const auto *curve : curves) {
        if (curve && (curve->type() == Curve::Draw || curve->type() == Curve::Anchor))
            drafts.append(Automation::curveDraftDto(*curve));
    }
    runtime->parameters().replaceParameter(
        commandContext(*runtime), Automation::ClipId(d->m_clip->id()), name, Param::Edited, drafts);
}

void ClipController::onQuantizeNotes(const int quantize, const bool quantizeStart,
                                     const bool quantizeLength) const {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    const auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    QList<Automation::NoteId> noteIds;
    const auto selectedIds = appStatus->selectedNotes.get();
    if (!selectedIds.isEmpty()) {
        noteIds.reserve(selectedIds.size());
        for (const auto id : selectedIds)
            noteIds.append(Automation::NoteId(id));
    } else {
        const auto &allNotes = singingClip->notes();
        noteIds.reserve(allNotes.count());
        for (const auto &note : allNotes)
            noteIds.append(Automation::NoteId(note->id()));
    }
    runtime->notes().quantizeNotes(commandContext(*runtime), Automation::ClipId(singingClip->id()),
                                   noteIds, quantize, quantizeStart, quantizeLength);
}

void ClipController::onNoteLanguagesEdited(const QList<int> &noteIds, const QString &language) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;

    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    QList<Automation::NoteWordEditDto> edits;
    for (const auto noteId : noteIds) {
        auto *note = singingClip->findNoteById(noteId);
        if (!note)
            continue;
        auto edit = wordEditDto(*note);
        edit.language = language;
        edits.append(std::move(edit));
    }
    runtime->notes().setWordProperties(commandContext(*runtime),
                                       Automation::ClipId(singingClip->id()), edits);
}

void ClipController::onNoteLyricEdited(const int noteId, const QString &lyric) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;

    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    auto *note = singingClip->findNoteById(noteId);
    if (!note)
        return;

    auto edit = wordEditDto(*note);
    edit.lyric = lyric;
    if (Note::isSlurLyric(lyric) || Note::isSyllabificationLyric(lyric))
        edit.phonemes = {};
    runtime->notes().setWordProperties(commandContext(*runtime),
                                       Automation::ClipId(singingClip->id()), {edit});
}

bool ClipController::canShiftWordProperties(const QList<int> &selectedNoteIds) const {
    Q_D(const ClipController);
    if (!d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return false;
    return !contiguousSelectionIndices(static_cast<const SingingClip *>(d->m_clip.data()), selectedNoteIds)
                .isEmpty();
}

// "Move Lyrics Backward": carry the whole word bundle (lyric, language,
// pronunciation, pronunciation candidates) from each source note to the note
// `count` positions later, and collapse the selection into "-" slurs. Because
// every affected note's word input changes, the facade resets its manual
// phoneme edits (name sequence and duration offsets) back to the model
// baseline; lyrics that fall past the last note are dropped.
void ClipController::onShiftWordPropertiesBackward(const QList<int> &selectedNoteIds) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;

    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    const auto indices = contiguousSelectionIndices(singingClip, selectedNoteIds);
    if (indices.isEmpty())
        return;

    const auto ordered = singingClip->notes().toList();
    const int start = indices.first();
    const int count = indices.size();

    QList<Automation::NoteWordEditDto> edits;
    edits.reserve(ordered.size() - start);
    for (int p = start; p < ordered.size(); ++p) {
        auto *note = ordered.at(p);
        Automation::NoteWordEditDto edit;
        if (p < start + count) {
            // Selection notes collapse into "-" (slur) lyrics.
            edit = wordEditDto(*note);
            edit.lyric = QStringLiteral("-");
        } else {
            // Carry the whole word bundle from `count` positions back.
            const auto *source = ordered.at(p - count);
            edit = wordEditDto(*source);
            edit.noteId = Automation::NoteId(note->id());
            edit.replacePronunciation = true;
            edit.replacePronunciationCandidates = true;
        }
        edits.append(std::move(edit));
    }
    runtime->notes().setWordProperties(commandContext(*runtime),
                                       Automation::ClipId(singingClip->id()), edits);
}

void ClipController::onNotePronunciationEdited(const int noteId, const QString &pronunciation) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;

    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    auto *note = singingClip->findNoteById(noteId);
    if (!note)
        return;

    auto edit = wordEditDto(*note);
    edit.pronunciation.edited = pronunciation;
    edit.replacePronunciation = true;
    runtime->notes().setWordProperties(commandContext(*runtime),
                                       Automation::ClipId(singingClip->id()), {edit});
}

void ClipController::onNotePhonemesEdited(const int noteId,
                                          const QList<PhonemeName> &phonemeNames) {
    Q_D(ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;

    auto *singingClip = static_cast<SingingClip *>(d->m_clip.data());
    auto *note = singingClip->findNoteById(noteId);
    if (!note || !note->canEditPhonemes())
        return;

    auto edit = wordEditDto(*note);
    edit.phonemes.nameSeq.edited = phonemeNames;
    edit.phonemes.offsetSeq.clear();
    runtime->notes().setWordProperties(commandContext(*runtime),
                                       Automation::ClipId(singingClip->id()), {edit});
}

void ClipController::onDeleteSelectedNotes() {
    Q_D(const ClipController);
    if (!d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    const auto ids = appStatus->selectedNotes.get();
    onRemoveNotes(ids);
    if (!ids.isEmpty())
        selectNotes({}, true);
}

void ClipController::onSelectAllNotes() {
    Q_D(const ClipController);
    auto *runtime = automationRuntime();
    if (!runtime || !d->m_clip || d->m_clip->clipType() != Clip::Singing)
        return;
    const auto singingClip = static_cast<SingingClip *>(d->m_clip.data());
    QList<Automation::NoteId> noteIds;
    for (const auto note : singingClip->notes())
        noteIds.append(Automation::NoteId(note->id()));
    runtime->facade().setSelectedNotes(
        guiDocumentContext(*runtime), Automation::ClipId(singingClip->id()), noteIds);
}

void ClipController::onFillLyric(WindowDialogs::Owner parent) {
    Q_D(const ClipController);
    const auto ownerContext = ObjectContext::of(parent);
    const SingletonRegistry::Scope ownerScope(ownerContext ? ownerContext : SingletonRegistry::current());
    auto *singingClip = qobject_cast<SingingClip *>(d->m_clip.data());
    auto *runtime = automationRuntime();
    if (!singingClip || !runtime)
        return;
    const auto ids = appStatus->selectedNotes.get();
    const auto selectedNotes = ClipControllerPrivate::selectedNotesFromId(ids, singingClip);

    const auto singerInfo = singingClip->singerInfo();
    const auto supportedLanguages = LanguageCompatibility::supportedLanguages(singerInfo);
    // The selector offers the routes the singer can address and preselects the
    // language the notes being filled already agree on. Nothing is stored: a
    // mixed or silent selection starts from automatic detection.
    QStringList lyrics;
    QStringList declaredLanguages;
    for (const auto &note : selectedNotes) {
        lyrics.append(note->lyric());
        declaredLanguages.append(note->language());
    }
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        supportedLanguages, LanguageCompatibility::fallbackLanguage(singerInfo),
        LanguageCompatibility::dominantLanguage(lyrics, declaredLanguages,
                                                appOptions->fillLyric()->skipSlur,
                                                supportedLanguages),
        [lyrics, declaredLanguages, supportedLanguages](const bool skipSlur) {
            return LanguageCompatibility::dominantLanguage(lyrics, declaredLanguages, skipSlur,
                                                           supportedLanguages);
        });

    const auto singer = singerInfo.resolutionState() == ResolutionState::Resolved
                            ? singerInfo.identifier()
                            : SingerIdentifier{};
    QString error;
    if (!FillLyric::TextSplitter::ensureInitialized(&error) ||
        !FillLyric::TextTagger::ensureInitialized(&error)) {
        MessageDialog::showNotice(tr("Fill Lyrics"), tr("Lyric rules are unavailable"), error,
                                  tr("Close"), parent);
        return;
    }
    auto *dialog = new LyricDialog(singingClip, selectedNotes, singer, std::move(languageContext), parent);
    if (!dialog->isReady()) {
        delete dialog;
        Toast::show(tr("Could not open the lyric editor. Check the installation and try again."));
        return;
    }
    const auto documentId = runtime->documentVersion().documentId;
    rejectOnNoteEdit(dialog, singingClip, ids);
    connect(dialog, &QuickFormDialog::accepted, this,
            [this, dialog, ids, clip = QPointer(singingClip), documentId, context = SingletonRegistry::current()] {
        const SingletonRegistry::Scope scope(context);
        auto *runtime = automationRuntime();
        if (!runtime || !clip || d_ptr->m_clip != clip || runtime->documentVersion().documentId != documentId)
            return;
        const auto notes = ClipControllerPrivate::selectedNotesFromId(ids, clip);
        runtime->notes().setWordProperties(commandContext(*runtime), Automation::ClipId(clip->id()),
                                           filledWordEdits(notes, dialog->noteResult()));
    });
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    dialog->setLangNotes();
    dialog->show();
    dialog->requestActivate();
}

void ClipController::onSearchLyric(WindowDialogs::Owner parent) {
    Q_D(const ClipController);
    auto *singingClip = qobject_cast<SingingClip *>(d->m_clip.data());
    if (!singingClip)
        return;
    auto *dialog = new SearchDialog(singingClip, parent);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(singingClip, &QObject::destroyed, dialog, &QuickFormDialog::reject);
    dialog->show();
    dialog->requestActivate();
}

Automation::AutomationResult<NotesParamsInfo> ClipControllerPrivate::buildNoteParamsInfo() const {
    const auto *singingClip = qobject_cast<SingingClip *>(m_clip.data());
    if (!singingClip)
        return Automation::AutomationError::invalidArgument(QStringLiteral("clip"),
                                                             QStringLiteral("No active singing clip"));
    auto notes = selectedNotesFromId(appStatus->selectedNotes, singingClip);
    NotesParamsInfo info;
    const auto payload = Automation::captureNoteTransfer(*singingClip, notes);
    if (!payload)
        return payload.getError();
    info.payload = payload.get();
    return info;
}

QList<Note *> ClipControllerPrivate::selectedNotesFromId(const QList<int> &notesId,
                                                         const SingingClip *clip) {
    QSet<int> selectedIds;
    selectedIds.reserve(notesId.size());
    for (const auto id : notesId)
        selectedIds.insert(id);

    QList<Note *> notes;
    notes.reserve(selectedIds.size());
    for (auto *note : clip->notes()) {
        if (selectedIds.contains(note->id()))
            notes.append(note);
    }
    return notes;
}
