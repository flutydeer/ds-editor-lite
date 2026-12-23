#ifndef EDITORINTERACTION_H
#define EDITORINTERACTION_H

#include "Global/AppGlobal.h"
#include "Interface/EditorViewState.h"

#include <QKeySequence>
#include <QList>
#include <QString>

namespace EditorInteraction {

    enum class Target { None, Tracks, PianoRoll, Parameters };

    enum class Command { Cut, Copy, Paste, SelectAll, DeleteSelection, FillLyrics, SearchLyrics };

    [[nodiscard]] const QList<Command> &commands();
    [[nodiscard]] QString commandText(Command command);
    [[nodiscard]] QString commandIconResource(Command command);
    [[nodiscard]] QList<QKeySequence> commandShortcuts(Command command);

    inline void executeSelectionCommand(Command command, const auto &controller) {
        switch (command) {
            case Command::Cut:
                controller.cutSelection();
                break;
            case Command::Copy:
                controller.copySelection();
                break;
            case Command::Paste:
                controller.pasteSelection();
                break;
            case Command::SelectAll:
                controller.selectAll();
                break;
            case Command::DeleteSelection:
                controller.deleteSelection();
                break;
        }
    }

    [[nodiscard]] constexpr bool supportsCommand(const Target target,
                                                 const Command command) noexcept {
        if (command == Command::FillLyrics)
            return target == Target::PianoRoll;
        if (command == Command::SearchLyrics)
            return target == Target::Tracks || target == Target::PianoRoll ||
                   target == Target::Parameters;
        if (target == Target::Parameters)
            return command == Command::DeleteSelection;
        return target == Target::Tracks || target == Target::PianoRoll;
    }

    [[nodiscard]] constexpr bool
        supportsCommand(const Target target, const Command command,
                        const EditorViewGlobal::PianoRollEditMode pianoRollEditMode) noexcept {
        if (!supportsCommand(target, command))
            return false;
        if (command == Command::SearchLyrics)
            return true;
        if (target != Target::PianoRoll || !EditorViewGlobal::isPitchEditMode(pianoRollEditMode))
            return true;
        return pianoRollEditMode == EditorViewGlobal::EditPitchAnchor &&
               command == Command::DeleteSelection;
    }

    [[nodiscard]] constexpr Target
        defaultTargetForPanel(const AppGlobal::PanelType panel) noexcept {
        switch (panel) {
            case AppGlobal::TracksEditor:
                return Target::Tracks;
            case AppGlobal::ClipEditor:
                return Target::PianoRoll;
            case AppGlobal::Generic:
                return Target::None;
        }
        return Target::None;
    }

} // namespace EditorInteraction

#endif // EDITORINTERACTION_H
