#include "PianoRollContextMenuController.h"

#include "PianoRollUtils.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/PlaybackController.h"
#include "Global/AppGlobal.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/ClipboardDataModel/DecodedClipboardPayload.h"
#include "UI/Dialogs/Note/NoteEditGuard.h"
#include "UI/Dialogs/Note/PhonemeEditorDialog.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include "UI/Views/Common/EditorMenuPreviewGuard.h"
#include "Utils/LanguageDisplayUtils.h"

#include "UI/Utils/QuickMenu.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Utils/NotePasteUtils.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/Support/ObjectContext.h>

#include <QActionGroup>
#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMimeData>
#include <QWindow>

#include <memory>
#include <algorithm>

namespace {

    std::shared_ptr<DecodedNotesPayload> decodeClipboardNotes() {
        const auto *mimeData = QGuiApplication::clipboard()->mimeData();
        const auto format = ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams);
        if (!mimeData || !mimeData->hasFormat(format))
            return {};

        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(mimeData->data(format), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject())
            return {};

        auto payload = std::make_shared<DecodedNotesPayload>(document.object());
        if (payload->isEmpty())
            return {};
        return payload;
    }

    PianoRollPastePreviewData makePreviewData(const NotesParamsInfo &info) {
        PianoRollPastePreviewData data;
        if (info.payload.notes.isEmpty())
            return data;

        const auto minimumStart = info.payload.sourceStart;

        data.notes.reserve(info.payload.notes.size());
        for (const auto &note : info.payload.notes) {
            data.notes.append({note.localStart - minimumStart, note.length, note.keyIndex,
                               note.lyric, note.pronunciation.result(),
                               note.pronunciation.isEdited(), false});
        }
        return data;
    }

} // namespace

PianoRollContextMenuController::PianoRollContextMenuController(QObject *parent)
    : QObject(parent) {}

void PianoRollContextMenuController::showMenu(const PianoRollMenuContext &context,
                                              SingingClip *clip,
                                              QQuickItem *menuAnchor,
                                              IPianoRollPreviewHost *previewHost,
                                              IAnchorCommandHost *anchorHost) {
    if (!clip || !menuAnchor)
        return;
    const QPointer<QWindow> owner(quickItemWindow(menuAnchor));
    if (!owner)
        return;

    // Right-click on the pronunciation glyph opens a dedicated quick-switch
    // menu with only the candidate pronunciations for that note.
    if (context.pronunciationTarget) {
        showPronunciationOnlyMenu(context, clip, menuAnchor);
        return;
    }

    auto actions = std::make_unique<QuickMenu>();
    auto &menu = *actions;
    const QPointer<QQuickItem> anchor(menuAnchor);
    QAction *previewAction = nullptr;
    if (context.target == PianoRollMenuContext::Target::Anchor) {
        if (!anchorHost)
            return;
        auto *linear = menu.addAction(tr("Linear"));
        linear->setCheckable(true);
        linear->setChecked(context.anchorMode == PianoRollAnchorMode::Linear);
        linear->setEnabled(context.anchorInterpolationEnabled);
        connect(linear, &QAction::triggered, this, [anchorHost] {
            anchorHost->setSelectedAnchorInterpolation(PianoRollAnchorMode::Linear);
        });

        auto *hermite = menu.addAction(tr("Hermite"));
        hermite->setCheckable(true);
        hermite->setChecked(context.anchorMode == PianoRollAnchorMode::Hermite);
        hermite->setEnabled(context.anchorInterpolationEnabled);
        connect(hermite, &QAction::triggered, this, [anchorHost] {
            anchorHost->setSelectedAnchorInterpolation(PianoRollAnchorMode::Hermite);
        });

        auto *group = new QActionGroup(&menu);
        group->setExclusive(true);
        group->addAction(linear);
        group->addAction(hermite);
        if (context.anchorMode == PianoRollAnchorMode::Mixed) {
            linear->setChecked(false);
            hermite->setChecked(false);
        }

        menu.addSeparator();
        auto *remove = menu.addAction(tr("&Delete"));
        remove->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
        connect(remove, &QAction::triggered, this,
                [anchorHost] { anchorHost->deleteSelectedAnchors(); });
    } else if (context.target == PianoRollMenuContext::Target::Note) {
        // For polyphonic characters, g2p returns multiple candidate
        // pronunciations; surface them at the top of the note context menu
        // so the user can switch pronunciation with a single click.
        appendPronunciationCandidateActions(menu, clip, context.noteId);

        const auto singerInfo = clip->singerInfo();
        const auto support = LanguageCompatibility::conversionSupport(singerInfo);
        auto *languageMenu = new QuickMenu(tr("Language"), &menu);
        auto *languageGroup = new QActionGroup(languageMenu);
        languageGroup->setExclusive(true);

        // Unspecified: the note follows whatever the singer resolves to.
        auto *followAction = languageMenu->addAction(tr("Follow singer"));
        followAction->setCheckable(true);
        followAction->setChecked(context.noteLanguage.isEmpty());
        languageGroup->addAction(followAction);
        connect(followAction, &QAction::triggered, this, [context] {
            clipController->onNoteLanguagesEdited(context.selectedNoteIds, QString());
        });

        if (support.isKnown()) {
            for (const auto &id : support.languageIds) {
                auto text = LanguageDisplayUtils::displayName(id);
                if (id == singerInfo.defaultLanguage())
                    text += tr(" (default)");
                auto *action = languageMenu->addAction(text);
                action->setCheckable(true);
                action->setChecked(context.noteLanguage == id);
                languageGroup->addAction(action);
                connect(action, &QAction::triggered, this, [context, id] {
                    clipController->onNoteLanguagesEdited(context.selectedNoteIds, id);
                });
            }
            languageMenu->addSeparator();
        }

        // A declaration the singer cannot route stays selectable so the
        // mismatch remains visible and reversible instead of being dropped. An
        // unresolved route says nothing about support, so it is not reported as
        // unsupported here either.
        const bool declaredUnsupported =
            support.isKnown() && !context.noteLanguage.isEmpty() &&
            !support.supports(context.noteLanguage);
        if (declaredUnsupported) {
            auto *unsupportedAction =
                languageMenu->addAction(tr("%1 (not supported by the singer)")
                                            .arg(LanguageDisplayUtils::displayName(
                                                context.noteLanguage)));
            unsupportedAction->setCheckable(true);
            unsupportedAction->setChecked(true);
            languageGroup->addAction(unsupportedAction);
            connect(unsupportedAction, &QAction::triggered, this, [context] {
                clipController->onNoteLanguagesEdited(context.selectedNoteIds,
                                                      context.noteLanguage);
            });
        }
        menu.addMenu(languageMenu);

        auto *fillLyrics = menu.addAction(tr("Fill lyrics..."));
        connect(fillLyrics, &QAction::triggered, clipController,
                [owner] { clipController->onFillLyric(owner.data()); });

        auto *shiftLyricsBackward = menu.addAction(tr("Move Lyrics Backward"));
        shiftLyricsBackward->setEnabled(
            clipController->canShiftWordProperties(context.selectedNoteIds));
        connect(shiftLyricsBackward, &QAction::triggered, clipController,
                [ids = context.selectedNoteIds] {
                    clipController->onShiftWordPropertiesBackward(ids);
                });

        auto *editPhonemes = menu.addAction(tr("Edit Phonemes..."));
        editPhonemes->setEnabled(context.phonemeEditorEnabled);
        connect(editPhonemes, &QAction::triggered, this,
                [this, owner, clipId = clip->id(), noteId = context.noteId] {
                    openPhonemeEditor(qobject_cast<SingingClip *>(appModel->findClipById(clipId)),
                                      noteId, owner.data());
                });

        // Reset phoneme durations: clear manual edited offsets back to the model
        // baseline, cascading to adjacent edited words that would overlap.
        auto *resetPhonemes = menu.addAction(tr("Reset Phoneme Durations"));
        resetPhonemes->setEnabled(canResetPhonemeDurations(clip, context.selectedNoteIds));
        resetPhonemes->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/history_16_regular.svg")));
        connect(resetPhonemes, &QAction::triggered, this,
                [owner] { clipController->onResetPhonemeOffsets(owner.data()); });

        menu.addSeparator();

        auto *cut = menu.addAction(tr("Cu&t"));
        cut->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/cut_16_regular.svg")));
        connect(cut, &QAction::triggered, this, &PianoRollContextMenuController::cutSelection);

        auto *copy = menu.addAction(tr("&Copy"));
        copy->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/copy_16_regular.svg")));
        connect(copy, &QAction::triggered, this, &PianoRollContextMenuController::copySelection);

        auto *remove = menu.addAction(tr("&Delete"));
        remove->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
        connect(remove, &QAction::triggered, this,
                [this, context] { deleteSelection(context.selectedNoteIds); });

        auto *split = menu.addAction(tr("Split Note"));
        split->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/arrow_split_16_filled.svg")));
        const auto splitPos = PianoRollUtils::splitPreviewPosition(
            clip, clip->findNoteById(context.noteId), context.globalTick);
        split->setEnabled(splitPos.valid);
        previewAction = split;
        connect(split, &QAction::hovered, this,
                [anchor, previewHost, noteId = context.noteId, tick = context.globalTick] {
                    if (anchor && previewHost)
                        previewHost->showPianoRollSplitPreview(noteId, tick);
                });
        connect(split, &QAction::triggered, this, [context] {
            (void) PianoRollUtils::splitNote(context.noteId, context.globalTick);
        });
        menu.addSeparator();

        auto *searchLyrics = menu.addAction(tr("Search lyrics..."));
        searchLyrics->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/search_16_regular.svg")));
        connect(searchLyrics, &QAction::triggered, clipController,
                [owner] { clipController->onSearchLyric(owner.data()); });
    } else {
        const auto payload = decodeClipboardNotes();
        auto *paste = menu.addAction(tr("&Paste"));
        previewAction = paste;
        paste->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/clipboard_paste_16_regular.svg")));
        paste->setEnabled(payload != nullptr);
        if (payload) {
            const auto previewData = makePreviewData(payload->info());
            const auto quantize = TimelineSnapUtils::quantizeStep(
                appStatus->pianoRollQuantize, !appStatus->pianoRollQuantizeEnabled);
            const auto snappedTick =
                TimelineSnapUtils::snapNearest(context.globalTick, quantize, appModel->timeline());
            const auto previewTick = clip->start() + NotePasteUtils::resolveLocalAnchor(
                                                         Clip::ClipCommonProperties(*clip),
                                                         context.globalTick, snappedTick);
            connect(paste, &QAction::hovered, this, [anchor, previewHost, previewData, previewTick] {
                if (anchor && previewHost)
                    previewHost->showPianoRollPastePreview(previewData, previewTick);
            });
            connect(paste, &QAction::triggered, this, [payload, previewTick] {
                clipController->pasteNotesWithParams(payload->info(), previewTick);
            });
        }
    }

    new EditorMenuPreviewGuard(&menu, previewAction, [anchor, previewHost] {
        if (anchor && previewHost) {
            previewHost->clearPianoRollPastePreview();
            previewHost->clearPianoRollSplitPreview();
        }
    });
    EditorContextMenuPresenter::popup(std::move(actions), menuAnchor, context.globalPos);
}

void PianoRollContextMenuController::cutSelection() const {
    clipController->cutSelectedNotesWithParams();
}

void PianoRollContextMenuController::copySelection() const {
    clipController->copySelectedNotesWithParams();
}

void PianoRollContextMenuController::pasteSelection() const {
    const auto payload = decodeClipboardNotes();
    if (payload)
        clipController->pasteNotesWithParams(payload->info(),
                                             qRound(playbackController->position()));
}

void PianoRollContextMenuController::deleteSelection(const QList<int> &noteIds) const {
    const auto ids = noteIds.isEmpty() ? appStatus->selectedNotes.get() : noteIds;
    if (!ids.isEmpty())
        clipController->onRemoveNotes(ids);
}

void PianoRollContextMenuController::selectAll() const {
    clipController->onSelectAllNotes();
}

bool PianoRollContextMenuController::appendPronunciationCandidateActions(QuickMenu &menu,
                                                                         SingingClip *clip,
                                                                         const int noteId) const {
    if (!clip || noteId < 0)
        return false;
    auto *note = clip->findNoteById(noteId);
    if (!note)
        return false;

    auto candidates = note->pronCandidates();
    for (int i = candidates.size() - 1; i >= 0; i--) {
        if (candidates[i].trimmed().isEmpty())
            candidates.removeAt(i);
    }
    candidates.removeDuplicates();
    if (candidates.size() < 2)
        return false;

    const auto pronunciation = note->pronunciation();
    const QString current =
        pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
    auto *pronGroup = new QActionGroup(&menu);
    pronGroup->setExclusive(true);
    for (const auto &candidate : candidates) {
        auto *action = menu.addAction(candidate);
        connect(action, &QAction::triggered, this, [this, noteId, candidate] {
            clipController->onNotePronunciationEdited(noteId, candidate);
        });
        action->setCheckable(true);
        action->setChecked(candidate == current);
        pronGroup->addAction(action);
    }
    menu.addSeparator();
    return true;
}

void PianoRollContextMenuController::showPronunciationOnlyMenu(const PianoRollMenuContext &context,
                                                               SingingClip *clip,
                                                               QQuickItem *menuAnchor) const {
    if (!clip)
        return;

    auto menu = std::make_unique<QuickMenu>();
    // If the note has no switchable candidates, do not show an empty menu.
    if (!appendPronunciationCandidateActions(*menu, clip, context.noteId))
        return;
    EditorContextMenuPresenter::popup(std::move(menu), menuAnchor, context.globalPos);
}

void PianoRollContextMenuController::openPhonemeEditor(SingingClip *clip, const int noteId,
                                                      QWindow *owner) const {
    if (!clip)
        return;
    auto *note = clip->findNoteById(noteId);
    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    if (!note || !note->canEditPhonemes() || !runtime)
        return;
    const auto documentId = runtime->documentVersion().documentId;
    auto *dialog = new PhonemeEditorDialog(note, owner);
    connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
    connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    connect(note, &QObject::destroyed, dialog, &PhonemeEditorDialog::reject);
    rejectOnNoteEdit(dialog, clip, {noteId});
    ObjectContext::connect(dialog, &PhonemeEditorDialog::accepted, this,
                           [dialog, runtime, documentId, target = QPointer(clip),
                            note = QPointer(note)] {
        if (!runtime || runtime->documentVersion().documentId != documentId || !target ||
            clipController->clip() != target || !note || target->findNoteById(note->id()) != note)
            return;
        clipController->onNotePhonemesEdited(note->id(), dialog->phonemeNames());
    });
    dialog->show();
    dialog->requestActivate();
}

bool PianoRollContextMenuController::canResetPhonemeDurations(const SingingClip *clip,
                                                              const QList<int> &selectedNoteIds) {
    if (!clip)
        return false;
    for (const auto id : selectedNoteIds) {
        const auto *note = clip->findNoteById(id);
        if (!note || !note->canEditPhonemes())
            continue;
        const auto &offsets = note->phonemeOffsetSeq();
        // Only word roots with manual edits and a baseline to restore are eligible.
        if (offsets.isEdited() && !offsets.original.isEmpty())
            return true;
    }
    return false;
}
