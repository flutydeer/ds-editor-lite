#pragma once

#include "Interface/EditorViewState.h"

namespace ClipEditorGlobal {
    constexpr int pixelsPerQuarterNote = 96;
    constexpr double noteHeight = 24;
    constexpr int timelineViewHeight = 32;
    constexpr int infoLaneHeight = 28;     // Height of the tempo/time signature lanes below the ruler
    constexpr int pianoKeyboardWidth = 64;
    // Left column of the audio view: the level axis and the channel tags. Same
    // width as the keyboard column so switching clip types does not shift the
    // canvas horizontally.
    constexpr int audioChannelAxisWidth = pianoKeyboardWidth;
    // Minimum vertical distance between two dB axis labels
    constexpr int audioDbAxisMinLabelSpacing = 12;
    constexpr int paramEditorToolControlHeight = 24;
    constexpr int paramEditorToolBarVerticalMargin = 4;
    constexpr int paramEditorToolBarHeight =
        paramEditorToolControlHeight + paramEditorToolBarVerticalMargin * 2;

    using PianoRollEditMode = EditorViewGlobal::PianoRollEditMode;
    using enum EditorViewGlobal::PianoRollEditMode;
}
