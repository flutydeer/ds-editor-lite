#include "ClipEditorToolBarLayout.h"

#include <lite/GUI/Controls/AdaptiveToolBarLayout.h>
#include <QCoreApplication>
#include <algorithm>

using namespace ClipEditorGlobal;

namespace ClipToolBar {
    namespace {
        constexpr int itemSpacing = 1;

        constexpr Entry controls[] = {
            {Control::Name, "leClipName", QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Clip Name"),
             "", 0, 2},
            {Control::Singer, "cbClipSinger",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Clip Singer"), "", 0, 1},
            {Control::Tool, "btnArrow", QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Select"),
             "cursor_24_filled", 1, 12, Select, Qt::Key_V},
            {Control::Tool, "btnBeam",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Interval Select"), "beam_24_filled", 1, 11,
             IntervalSelect, Qt::Key_B},
            {Control::Tool, "btnNotePencil",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Draw Note"), "edit_24_filled", 1, 10,
             DrawNote, Qt::Key_N,
             QT_TRANSLATE_NOOP(
                 "ClipEditorToolBarView", "Drag in the blank: Draw a new note\nDrag on a note: Edit the note")},
            {Control::Tool, "btnNoteEraser",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Erase Note"), "eraser_24_filled", 1, 9,
             EraseNote, Qt::Key_M},
            {Control::Tool, "btnNoteSplit",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Split Note"), "cut_20_filled", 1, 8,
             SplitNote, Qt::Key_unknown,
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Split note at quantize line")},
            {Control::Tool, "btnPitchAnchor",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Pitch Anchor"), "pitch_anchor_24_filled",
             1, 7, EditPitchAnchor, Qt::Key_F},
            {Control::Tool, "btnPitchPencil",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Draw Pitch"), "pitch_edit_24_filled", 1, 6,
             DrawPitch, Qt::Key_G,
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Left drag: Draw\nRight drag: Erase")},
            {Control::Tool, "btnPitchEraser",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Erase Pitch"), "pitch_erase_24_filled", 1,
             5, ErasePitch, Qt::Key_H},
            {Control::Tool, "btnPitchTrace",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Trace Pitch"), "pitch_brush", 1, 4,
             TracePitch, Qt::Key_J,
             QT_TRANSLATE_NOOP(
                 "ClipEditorToolBarView", "Trace automatic pitch inference results onto the edited pitch curve")},
            {Control::Tool, "btnPitchModulation",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Modulate Pitch"),
             "pitch_modulation_24_filled", 1, 3, ModulatePitch, Qt::Key_K,
             QT_TRANSLATE_NOOP("ClipEditorToolBarView",
             "Modulate pitch deviations from the smoothed note pitch curve")},
            {Control::Quantize, "cbPianoRollQuantize",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Piano Roll Quantize"), "", 2, 14},
            {Control::PageTurn, "btnAutoPageTurn",
             QT_TRANSLATE_NOOP("ClipEditorToolBarView", "Auto Page Turn"), "arrow_right_16_regular",
             3, 13},
        };

        QSize controlSize(Control control, int singerWidth, int quantizeWidth) {
            switch (control) {
                case Control::Name:
                    return {128, 28};
                case Control::Singer:
                    return {singerWidth, 28};
                case Control::Quantize:
                    return {quantizeWidth, 28};
                default:
                    return {36, 28};
            }
        }

        QRect visualRect(QRect rect, int width, bool mirrored) {
            if (mirrored && !rect.isEmpty())
                rect.moveLeft(width - rect.x() - rect.width());
            return rect;
        }

        QVariantMap cell(QRect box, bool shown, bool overflow, bool first, bool last,
                         bool mirrored) {
            return {
                {"box",        box                    },
                {"applicable", shown                  },
                {"overflow",   overflow               },
                {"roundLeft",  mirrored ? last : first},
                {"roundRight", mirrored ? first : last}
            };
        }
    }

    std::span<const Entry> entries() {
        return controls;
    }

    QVariantMap arrange(int width, int popupWidth, bool mirrored, bool hasClip, bool singing,
                        int singerWidth, int quantizeWidth) {
        QList<AdaptiveToolBarLayout::Entry> sizes;
        for (const auto &entry : controls)
            sizes.append({controlSize(entry.control, singerWidth, quantizeWidth), entry.group,
                          int(sizes.size()), entry.priority,
                          entry.control == Control::Name ? hasClip : singing});
        const auto plan = AdaptiveToolBarLayout::calculate(sizes, width, QSize(28, 28), itemSpacing,
                                                           18);
        QVariantList cells(sizes.size()), groups;
        constexpr int groupCount = 4;
        for (int group = 0; group < groupCount; ++group) {
            QList<int> inlineItems, overflow;
            for (const int index : plan.inlineItems)
                if (sizes[index].group == group)
                    inlineItems.append(index);
            for (const int index : plan.overflowItems)
                if (sizes[index].group == group)
                    overflow.append(index);
            const bool hasMore = !overflow.isEmpty();
            for (const int index : inlineItems)
                cells[index] = cell(visualRect(plan.itemRects[index], width, mirrored), true, false,
                                    index == inlineItems.first(),
                                    !hasMore && index == inlineItems.last(), mirrored);
            QList<QRect> boxes;
            int right = 0, rowY = 0, widest = 0;
            for (const int index : overflow) {
                const int itemWidth = sizes[index].size.width();
                if (right && right + itemSpacing + itemWidth > popupWidth) {
                    right = 0;
                    rowY += 32;
                }
                if (right)
                    right += itemSpacing;
                boxes.append(QRect(right, rowY, itemWidth, 28));
                right += itemWidth;
                widest = qMax(widest, right);
            }
            for (int n = 0; n < boxes.size(); ++n) {
                const bool firstInRow = n == 0 || boxes[n - 1].y() != boxes[n].y();
                const bool lastInRow = n + 1 == boxes.size() || boxes[n + 1].y() != boxes[n].y();
                cells[overflow[n]] = cell(visualRect(boxes[n], widest, mirrored), true, true,
                                          firstInRow, lastInRow, mirrored);
            }
            groups.append(QVariantMap{
                {"box", visualRect(plan.moreRects.value(group), width, mirrored)},
                {"hasInline", !inlineItems.isEmpty()},
                {"hasMore", hasMore},
                {"popupSize", QSize(widest, hasMore ? rowY + 28 : 0)}
            });
        }
        for (auto &item : cells)
            if (!item.isValid())
                item = cell({}, false, false, false, false, mirrored);
        const int count = int(plan.groupRects.size());
        return {
            {"cells", cells},
            {"groups", groups},
            {"itemSpacing", itemSpacing},
            {"fullWidth", plan.fullSize.width()},
            {"minWidth", 28 * count + 18 * qMax(0, count - 1)}
        };
    }
}
