#include "tst_editor_interaction.h"

#include <QtTest/QTest>
#include "UI/Views/TrackEditor/AudioClipDragState.h"
#include "UI/Views/TrackEditor/ClipSelectionDrag.h"
#include <lite/ProjectModel/Utils/ClipResizeUtils.h>
#include <lite/ProjectModel/Utils/NotePasteUtils.h>
#include <lite/ProjectModel/Utils/SingingClipRangeUtils.h>
#include "UI/Views/TrackEditor/SingingClipPreviewLayout.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "UI/Views/Common/EditorSelectionUtils.h"
#include "Global/AppGlobal.h"

#include <lite/MusicBase/Timeline.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QCoreApplication>
#include <QTextStream>

#include <array>
#include <cmath>

namespace {

    bool closeTo(const double left, const double right) {
        return std::abs(left - right) < 0.0001;
    }

    struct AudioDragFixture {
        static constexpr double trimStartMs = 500.0;
        static constexpr double playLengthMs = 2500.0;
        static constexpr double materialLengthMs = 5000.0;
        static constexpr int visibleStartTick = 4700;
        static constexpr int grabTick = 5100;

        Timeline timeline{
            {{0, 120.0}, {4800, 60.0}, {9600, 150.0}}
        };
        AudioClip::TickCaches caches = AudioClip::deriveTickCaches(
            trimStartMs, playLengthMs, materialLengthMs, visibleStartTick, timeline);

        Clip::ClipCommonProperties properties() const {
            Clip::ClipCommonProperties result;
            result.start = caches.start;
            result.clipStart = caches.clipStart;
            result.clipLen = caches.clipLen;
            result.length = caches.length;
            return result;
        }

        AudioClipDragState begin() const {
            return AudioClipDragState::begin(trimStartMs, playLengthMs, materialLengthMs,
                                             visibleStartTick, grabTick, timeline);
        }

        int rightTick() const {
            return visibleStartTick + caches.clipLen;
        }
    };

}

void EditorInteractionTests::resizeHitTesting() {
    using EditorResizeUtils::HorizontalEdge;
    QVERIFY2((EditorResizeUtils::horizontalEdgeAt(4.0, 100.0, 6.0) == HorizontalEdge::Left &&
              EditorResizeUtils::horizontalEdgeAt(96.0, 100.0, 6.0) == HorizontalEdge::Right &&
              EditorResizeUtils::horizontalEdgeAt(50.0, 100.0, 6.0) == HorizontalEdge::None),
             "note and clip resize handles must share the same horizontal edge hit test");
    QVERIFY2((EditorResizeUtils::horizontalEdgeAt(5.0, 8.0, 6.0) == HorizontalEdge::Left),
             "overlapping resize handles must retain left-edge precedence");
}

void EditorInteractionTests::clipSelection() {
    QVERIFY2((EditorSelectionUtils::selectionForPress({1}, 2, false) == QList<int>{2}),
             "pressing an unselected clip must replace the previous selection");
    QVERIFY2((EditorSelectionUtils::selectionForPress({1, 2}, 2, false) == (QList<int>{1, 2})),
             "pressing a selected clip must preserve its multi-selection");
    QVERIFY2((EditorSelectionUtils::selectionForPress({1}, 2, true) == (QList<int>{1, 2}) &&
              EditorSelectionUtils::selectionForPress({1, 2}, 1, true) == (QList<int>{1, 2})),
             "a toggle press must add an unselected clip and keep a selected one");
}

void EditorInteractionTests::singingClipRightResize() {
    Clip::ClipCommonProperties singing;
    singing.length = 1920;
    singing.clipStart = 120;
    singing.clipLen = 960;
    QVERIFY2((ClipResizeUtils::updateRightEdge(singing, 3000, 120, true, 1800)),
             "a positive singing clip resize must be accepted");
    QVERIFY2((singing.clipLen == 3000 && singing.length == 3120),
             "expanding a singing clip must extend its editable content length");
    QVERIFY2((ClipResizeUtils::updateRightEdge(singing, 600, 120, true, 1800)),
             "shrinking a singing clip must be accepted");
    QVERIFY2((singing.clipLen == 600 && singing.length == 1800),
             "shrinking must retain enough content length for existing notes");
}

void EditorInteractionTests::pasteExtendsVisibleRange() {
    Clip::ClipCommonProperties pasteTarget;
    pasteTarget.start = 960;
    pasteTarget.clipStart = 240;
    pasteTarget.length = 1200;
    pasteTarget.clipLen = 960;
    const NotePasteUtils::SourceBounds copiedBounds{120, 600};
    const auto beforeVisibleRange = NotePasteUtils::plan(pasteTarget, 1100, 1080, copiedBounds);
    QVERIFY2((beforeVisibleRange.localAnchor == 240 && beforeVisibleRange.offset == 120 &&
              beforeVisibleRange.pastedEnd == 720),
             "pasting in trimmed content must anchor the first note at the visible left edge");
    const auto insideVisibleRange = NotePasteUtils::plan(pasteTarget, 1490, 1440, copiedBounds);
    QVERIFY2((insideVisibleRange.localAnchor == 480 && insideVisibleRange.offset == 360),
             "pasting inside the visible range must use the snapped playback position");
    const auto overrunsVisibleRange = NotePasteUtils::plan(pasteTarget, 2020, 2040, copiedBounds);
    const auto paddedPasteEnd =
        SingingClipRangeUtils::paddedContentEnd(overrunsVisibleRange.pastedEnd);
    QVERIFY2(
        (overrunsVisibleRange.pastedEnd == 1560 &&
         SingingClipRangeUtils::extendRightToFit(pasteTarget, overrunsVisibleRange.pastedEnd) &&
         pasteTarget.clipStart + pasteTarget.clipLen == paddedPasteEnd &&
         pasteTarget.length == paddedPasteEnd),
        "inserting beyond the visible right edge must extend both clip ranges with tail room");
    const auto extendedPasteTarget = pasteTarget;
    QVERIFY2(
        (!SingingClipRangeUtils::extendRightToFit(pasteTarget, overrunsVisibleRange.pastedEnd) &&
         pasteTarget.clipLen == extendedPasteTarget.clipLen &&
         pasteTarget.length == extendedPasteTarget.length),
        "an existing tail margin must not grow again for unchanged note geometry");
}

void EditorInteractionTests::trimmedClipRetainsTailRoom() {
    Clip::ClipCommonProperties manuallyTrimmed;
    manuallyTrimmed.start = 4000;
    manuallyTrimmed.clipStart = 200;
    manuallyTrimmed.clipLen = 600;
    manuallyTrimmed.length = 1200;
    constexpr int touchingContentEnd = 800;
    const auto paddedTouchingEnd = SingingClipRangeUtils::paddedContentEnd(touchingContentEnd);
    QVERIFY2((SingingClipRangeUtils::extendRightToFit(manuallyTrimmed, touchingContentEnd) &&
              manuallyTrimmed.clipStart + manuallyTrimmed.clipLen == paddedTouchingEnd &&
              manuallyTrimmed.length == 1200),
             "editing a note touching a manually trimmed edge must restore the tail margin");
    QVERIFY2((paddedTouchingEnd - touchingContentEnd == SingingClipRangeUtils::tailPaddingTicks),
             "adaptive clip room must use the fixed tick padding");
}

void EditorInteractionTests::clipResizeBounds() {
    Clip::ClipCommonProperties leftResize;
    leftResize.start = 100;
    leftResize.clipStart = 200;
    leftResize.clipLen = 600;
    QVERIFY2((ClipResizeUtils::updateLeftEdge(leftResize, 500) && leftResize.clipStart == 400 &&
              leftResize.clipLen == 400),
             "left resize must preserve the visible right edge");
    QVERIFY2((ClipResizeUtils::updateLeftEdge(leftResize, 50) && leftResize.clipStart == 0 &&
              leftResize.clipLen == 800),
             "left resize must stop at the content origin");

    constexpr std::array gridSteps{60, 120, 240};
    for (const auto gridStep : gridSteps) {
        Clip::ClipCommonProperties crossedLeft;
        crossedLeft.start = 100;
        crossedLeft.clipStart = 200;
        crossedLeft.clipLen = 600;
        QVERIFY2((ClipResizeUtils::updateLeftEdge(crossedLeft, 1200, gridStep) &&
                  crossedLeft.clipLen == gridStep),
                 "left resize crossing the right edge must use the supplied grid step");
    }

    Clip::ClipCommonProperties audio;
    audio.length = 2000;
    audio.clipStart = 500;
    audio.clipLen = 500;
    QVERIFY2((ClipResizeUtils::updateRightEdge(audio, 3000, 120, false, 2000)),
             "a positive audio clip resize must be accepted");
    QVERIFY2((audio.clipLen == 1500 && audio.length == 2000),
             "audio resize must stop at the material boundary");
    for (const auto gridStep : gridSteps) {
        Clip::ClipCommonProperties crossedRight;
        crossedRight.length = 2000;
        crossedRight.clipStart = 500;
        crossedRight.clipLen = 500;
        QVERIFY2((ClipResizeUtils::updateRightEdge(crossedRight, -500, gridStep, false, 2000) &&
                  crossedRight.clipLen == gridStep),
                 "right resize crossing the left edge must use the supplied grid step");
    }
}

void EditorInteractionTests::minimumLengthAndContentBounds() {
    Clip::ClipCommonProperties unsnapped;
    unsnapped.length = 1000;
    unsnapped.clipLen = 500;
    QVERIFY2(
        (ClipResizeUtils::updateRightEdge(unsnapped, -100, 1, true, 0) && unsnapped.clipLen == 1),
        "unsnapped right resize must retain a positive one-tick length");

    struct ContentSpan {
        int start;
        int length;
    };

    const std::array overlappingContent = {
        ContentSpan{0,   1200},
        ContentSpan{800, 100 }
    };
    const auto contentEnd = ClipResizeUtils::furthestContentEnd(
        overlappingContent.cbegin(), overlappingContent.cend(), AppGlobal::ticksPerWholeNote,
        [](const ContentSpan &span) { return span.start + span.length; });
    QVERIFY2((contentEnd == 1200),
             "overlapping singing notes must retain the furthest endpoint, not the latest start");
    const std::array<ContentSpan, 0> emptyContent;
    QVERIFY2((ClipResizeUtils::furthestContentEnd(emptyContent.cbegin(), emptyContent.cend(),
                                                  AppGlobal::ticksPerWholeNote,
                                                  [](const ContentSpan &span) {
                                                      return span.start + span.length;
                                                  }) == AppGlobal::ticksPerWholeNote),
             "an empty singing clip must retain the default editable content length");
}

void EditorInteractionTests::clipPreviewLayout() {
    const QRectF preview(10.0, 20.0, 200.0, 80.0);
    const auto layout = SingingClipPreview::computeLayout(preview, {60, 64, 67});
    QVERIFY2((layout.valid()), "a note range must produce a valid preview layout");
    QVERIFY2((layout.lowestKeyIndex == 60 && layout.highestKeyIndex == 67),
             "preview layout must preserve the note range");
    QVERIFY2((closeTo(layout.noteHeight, 8.0)), "preview notes must be capped at eight pixels");
    QVERIFY2((closeTo(layout.contentTop, 28.0)),
             "a compact note range must be vertically centered in the preview");
    QVERIFY2((closeTo(layout.keyIndexAt(layout.contentTop), 67.0)),
             "the preview inverse mapping must return the highest key at the content top");
    QVERIFY2((closeTo(layout.keyIndexAt(layout.contentTop + 7.0 * layout.noteHeight), 60.0)),
             "the preview inverse mapping must return the lowest key at the last row");

    const auto physicalLayout =
        SingingClipPreview::computeLayout(QRectF(20.0, 40.0, 400.0, 160.0), {60, 67}, 16.0);
    QVERIFY2((closeTo(physicalLayout.noteHeight, 16.0) && closeTo(physicalLayout.contentTop, 56.0)),
             "device-pixel scaling must preserve the logical preview layout");
    QVERIFY2((!SingingClipPreview::computeLayout(preview, {}).valid()),
             "an empty note range must not produce a preview layout");
}

void EditorInteractionTests::projectedNotePreview() {
    const QVector<EditorPreview::Note> modelNotes{
        {1, 0,   240, 60},
        {2, 480, 240, 64},
        {3, 960, 240, 67},
    };
    const QVector<EditorPreview::Note> editedNotes{
        {2,  1200, 480, 72},
        {-1, 360,  240, 55},
    };
    const QVector<EditorPreview::Note> expectedNotes{
        {1,  0,    240, 60},
        {-1, 360,  240, 55},
        {2,  1200, 480, 72},
    };
    const auto projectedNotes = SingingClipPreview::projectNotes(modelNotes, editedNotes, {3});
    QVERIFY2((projectedNotes == expectedNotes),
             "track previews must share replacement, insertion, erasure, and temporal ordering");
    QVERIFY2((SingingClipPreview::keyIndices(projectedNotes) == (QList<int>{60, 55, 72})),
             "preview layout keys must come from the projected note geometry");
    QVERIFY2((SingingClipPreview::projectNotes(modelNotes, false, editedNotes, {3}) == modelNotes),
             "piano-roll edits must not leak into inactive clip previews");
}

void EditorInteractionTests::audioMovePreservesRealTimeWindow() {
    const AudioDragFixture fixture;
    auto properties = fixture.properties();
    auto state = fixture.begin();
    const auto visibleStart = state.visibleStartForCursor(10500, fixture.timeline);
    state.moveTo(visibleStart, properties, fixture.timeline);
    QCOMPARE(properties.start + properties.clipStart, visibleStart);
    state.writeTruth(properties);
    QVERIFY(closeTo(properties.trimStartMs, fixture.trimStartMs));
    QVERIFY(closeTo(properties.playLengthMs, fixture.playLengthMs));
    QVERIFY(closeTo(properties.materialLengthMs, fixture.materialLengthMs));
}

void EditorInteractionTests::audioLeftTrimPreservesMaterialOriginAndRightEdge() {
    const AudioDragFixture fixture;
    auto properties = fixture.properties();
    auto state = fixture.begin();
    constexpr int newLeftTick = 5200;
    QVERIFY(state.resizeLeftTo(newLeftTick, fixture.rightTick(), 1, properties, fixture.timeline));
    state.writeTruth(properties);
    const auto materialStart =
        fixture.timeline.tickToMs(fixture.visibleStartTick) - fixture.trimStartMs;
    const auto originalEnd =
        fixture.timeline.tickToMs(fixture.visibleStartTick) + fixture.playLengthMs;
    QVERIFY(
        closeTo(properties.trimStartMs, fixture.timeline.tickToMs(newLeftTick) - materialStart));
    QVERIFY(closeTo(properties.playLengthMs, originalEnd - fixture.timeline.tickToMs(newLeftTick)));
}

void EditorInteractionTests::audioRightTrimStopsAtMaterialBoundary() {
    const AudioDragFixture fixture;
    auto properties = fixture.properties();
    auto state = fixture.begin();
    const auto materialStart =
        fixture.timeline.tickToMs(fixture.visibleStartTick) - fixture.trimStartMs;
    const auto beyondMaterial =
        qRound(fixture.timeline.msToTick(materialStart + fixture.materialLengthMs + 1000.0));
    QVERIFY(state.resizeRightTo(beyondMaterial, fixture.visibleStartTick, 1, properties,
                                fixture.timeline));
    state.writeTruth(properties);
    QVERIFY(closeTo(properties.playLengthMs, fixture.materialLengthMs - fixture.trimStartMs));
}

void EditorInteractionTests::audioResizeAcrossOppositeEdge_data() {
    QTest::addColumn<bool>("leftEdge");
    QTest::addColumn<int>("gridStep");
    for (const auto gridStep : {60, 120, 240}) {
        const auto leftName = QByteArrayLiteral("left-") + QByteArray::number(gridStep);
        const auto rightName = QByteArrayLiteral("right-") + QByteArray::number(gridStep);
        QTest::newRow(leftName.constData()) << true << gridStep;
        QTest::newRow(rightName.constData()) << false << gridStep;
    }
}

void EditorInteractionTests::audioResizeAcrossOppositeEdge() {
    QFETCH(bool, leftEdge);
    QFETCH(int, gridStep);
    const AudioDragFixture fixture;
    auto properties = fixture.properties();
    auto state = fixture.begin();
    const bool accepted =
        leftEdge ? state.resizeLeftTo(fixture.rightTick() + 1000, fixture.rightTick(), gridStep,
                                      properties, fixture.timeline)
                 : state.resizeRightTo(fixture.visibleStartTick - 1000, fixture.visibleStartTick,
                                       gridStep, properties, fixture.timeline);
    QVERIFY(accepted);
    QCOMPARE(properties.clipLen, gridStep);
}

namespace {

    ClipSelectionDrag::ClipState groupClipState(int clipId, int trackIndex, int start,
                                                int clipStart, int clipLen) {
        ClipSelectionDrag::ClipState state;
        state.clipId = clipId;
        state.trackIndex = trackIndex;
        state.properties.id = clipId;
        state.properties.start = start;
        state.properties.clipStart = clipStart;
        state.properties.clipLen = clipLen;
        state.properties.length = start + clipStart + clipLen;
        return state;
    }

    ClipSelectionDrag::Session::Environment groupEnvironment(const Timeline &timeline,
                                                             int rowCount) {
        ClipSelectionDrag::Session::Environment environment;
        environment.rowCount = rowCount;
        environment.timeline = &timeline;
        environment.gridStepAt = [](int) { return 120; };
        return environment;
    }

    const ClipSelectionDrag::Placement *
        groupPlacement(const QList<ClipSelectionDrag::Placement> &placements, int clipId) {
        for (const auto &placement : placements) {
            if (placement.clipId == clipId)
                return &placement;
        }
        return nullptr;
    }

    int groupVisibleStart(const ClipSelectionDrag::Placement &placement) {
        return placement.properties.start + placement.properties.clipStart;
    }

}

void EditorInteractionTests::clipSelectionGroupMove() {
    const Timeline timeline;
    const auto environment = groupEnvironment(timeline, 4);
    const QList<ClipSelectionDrag::ClipState> clips{
        groupClipState(1, 0, 480, 0, 960),
        groupClipState(2, 1, 480, 480, 960),
        groupClipState(3, 2, 2400, 0, 480),
    };
    ClipSelectionDrag::Session session;
    session.begin(ClipSelectionDrag::Gesture::Move, 1, clips, environment, 960.0, 0);
    QVERIFY(session.active());
    QVERIFY(!session.moved());
    QVERIFY(session.update(1200.0, 1, false));
    QVERIFY(session.moved());

    const auto &placements = session.placements();
    QCOMPARE(placements.size(), 3);
    const auto *first = groupPlacement(placements, 1);
    const auto *second = groupPlacement(placements, 2);
    const auto *third = groupPlacement(placements, 3);
    QVERIFY(first && second && third);
    QVERIFY2((groupVisibleStart(*first) == 720 && first->trackIndex == 1),
             "the pressed clip must follow the snapped pointer delta and the track delta");
    QVERIFY2((groupVisibleStart(*second) == 1200 && second->properties.start == 720 &&
              second->trackIndex == 2),
             "a trimmed clip must keep its clip start while the block moves");
    QVERIFY2((groupVisibleStart(*third) == 2640 && third->trackIndex == 3),
             "clips far from the pointer must take the same block delta");

    // A pointer that is not on the grid keeps the snapped target instead of drifting with it.
    QVERIFY(session.update(1230.0, 1, false));
    QVERIFY2((groupVisibleStart(*groupPlacement(session.placements(), 1)) == 720),
             "a sub-step pointer move must not move the block off the grid");
}

void EditorInteractionTests::clipSelectionGroupMoveClamps() {
    const Timeline timeline;

    {
        const auto environment = groupEnvironment(timeline, 2);
        const QList<ClipSelectionDrag::ClipState> clips{
            groupClipState(1, 0, 120, 0, 480),
            groupClipState(2, 0, 960, 0, 480),
        };
        ClipSelectionDrag::Session session;
        session.begin(ClipSelectionDrag::Gesture::Move, 1, clips, environment, 120.0, 0);
        QVERIFY(session.update(-480.0, 0, false));
        QVERIFY2((groupVisibleStart(*groupPlacement(session.placements(), 1)) == 0 &&
                  groupVisibleStart(*groupPlacement(session.placements(), 2)) == 840),
                 "the block must stop at tick 0 without changing its internal spacing");
        QVERIFY(session.update(-9600.0, 0, false));
        QVERIFY2((groupVisibleStart(*groupPlacement(session.placements(), 1)) == 0 &&
                  groupVisibleStart(*groupPlacement(session.placements(), 2)) == 840),
                 "dragging further past the start must keep the clamped block");
    }

    {
        const auto environment = groupEnvironment(timeline, 2);
        const QList<ClipSelectionDrag::ClipState> clips{
            groupClipState(1, 0, 0, 0, 480),
            groupClipState(2, 1, 960, 0, 480),
        };
        ClipSelectionDrag::Session session;
        session.begin(ClipSelectionDrag::Gesture::Move, 1, clips, environment, 0.0, 0);
        QVERIFY(session.update(0.0, 9, false));
        QVERIFY2((groupPlacement(session.placements(), 1)->trackIndex == 0 &&
                  groupPlacement(session.placements(), 2)->trackIndex == 1),
                 "a block that already touches the last track must not move down");
        QVERIFY(session.update(0.0, -9, false));
        QVERIFY2((groupPlacement(session.placements(), 1)->trackIndex == 0 &&
                  groupPlacement(session.placements(), 2)->trackIndex == 1),
                 "a block that already touches the first track must not move up");
    }
}

void EditorInteractionTests::clipSelectionGroupMoveReachesAppendRow() {
    const Timeline timeline;

    {
        // Two real tracks plus the virtual append row: a clip on the last track
        // can be dragged onto row 2, which is the row the commit creates.
        const auto environment = groupEnvironment(timeline, 3);
        const QList<ClipSelectionDrag::ClipState> clips{groupClipState(1, 1, 480, 0, 960)};
        ClipSelectionDrag::Session session;
        session.begin(ClipSelectionDrag::Gesture::Move, 1, clips, environment, 480.0, 1);
        QVERIFY(session.update(480.0, 2, false));
        const auto *placement = groupPlacement(session.placements(), 1);
        QVERIFY(placement);
        QCOMPARE(placement->trackIndex, 2);
        QVERIFY2(groupVisibleStart(*placement) == 480,
                 "the append row must not move the clip in time");
        QVERIFY(session.moved());
    }

    {
        // The block stays rigid, so it enters the append row only as far as its
        // bottom clip allows: one extra row is the whole budget.
        const auto environment = groupEnvironment(timeline, 3);
        const QList<ClipSelectionDrag::ClipState> clips{
            groupClipState(1, 0, 480, 0, 960),
            groupClipState(2, 1, 480, 0, 960),
        };
        ClipSelectionDrag::Session session;
        session.begin(ClipSelectionDrag::Gesture::Move, 1, clips, environment, 480.0, 0);
        QVERIFY(session.update(480.0, 2, false));
        QCOMPARE(groupPlacement(session.placements(), 1)->trackIndex, 1);
        QCOMPARE(groupPlacement(session.placements(), 2)->trackIndex, 2);
    }
}

void EditorInteractionTests::clipSelectionGroupMoveHonorsRowLimit() {
    const Timeline timeline;
    const auto environment = groupEnvironment(timeline, 4);
    const QList<ClipSelectionDrag::ClipState> clips{
        groupClipState(1, 1, 480, 0, 960),
        groupClipState(2, 2, 480, 0, 960),
    };
    ClipSelectionDrag::Session session;
    session.begin(ClipSelectionDrag::Gesture::Move, 1, clips, environment, 480.0, 1);

    // A move may take the bottom clip into the virtual append row.
    QVERIFY(session.update(480.0, 2, false));
    QCOMPARE(groupPlacement(session.placements(), 1)->trackIndex, 2);
    QCOMPARE(groupPlacement(session.placements(), 2)->trackIndex, 3);
    QVERIFY(session.moved());

    // A copy has no row to create, so a lower limit keeps the whole block on the
    // real tracks instead of letting the bottom clip out of range.
    QVERIFY(session.update(480.0, 2, false, 3));
    QCOMPARE(groupPlacement(session.placements(), 1)->trackIndex, 1);
    QCOMPARE(groupPlacement(session.placements(), 2)->trackIndex, 2);
    QVERIFY(!session.moved());
}

void EditorInteractionTests::clipSelectionGroupTrim() {
    const Timeline timeline;
    const auto environment = groupEnvironment(timeline, 3);
    auto first = groupClipState(1, 0, 0, 480, 960);
    first.lengthResizable = true;
    first.contentLength = 4800;
    auto second = groupClipState(2, 1, 1440, 480, 960);
    second.lengthResizable = true;
    second.contentLength = 4800;
    const QList<ClipSelectionDrag::ClipState> clips{first, second};

    {
        ClipSelectionDrag::Session session;
        session.begin(ClipSelectionDrag::Gesture::ResizeRight, 1, clips, environment, 1440.0, 0);
        QVERIFY(session.update(1680.0, 0, false));
        const auto *left = groupPlacement(session.placements(), 1);
        const auto *right = groupPlacement(session.placements(), 2);
        QVERIFY(left && right);
        QVERIFY2((left->properties.clipLen == 1200 && groupVisibleStart(*left) == 480),
                 "the dragged edge must follow the pointer while the left edge stays put");
        QVERIFY2((right->properties.clipLen == 1200 && groupVisibleStart(*right) == 1920),
                 "the rest of the selection must take the same right-edge delta");
    }

    {
        ClipSelectionDrag::Session session;
        session.begin(ClipSelectionDrag::Gesture::ResizeLeft, 1, clips, environment, 480.0, 0);
        QVERIFY(session.update(240.0, 0, false));
        const auto *left = groupPlacement(session.placements(), 1);
        const auto *right = groupPlacement(session.placements(), 2);
        QVERIFY(left && right);
        QVERIFY2((left->properties.clipStart == 240 && left->properties.clipLen == 1200),
                 "the dragged left edge must extend into the trimmed material");
        QVERIFY2((right->properties.clipStart == 240 && right->properties.clipLen == 1200),
                 "the rest of the selection must take the same left-edge delta");
    }
}

void EditorInteractionTests::clipSelectionGroupTrimClampsPerClip() {
    const Timeline timeline;
    const auto environment = groupEnvironment(timeline, 3);
    auto nearStart = groupClipState(1, 0, 0, 480, 960);
    nearStart.lengthResizable = true;
    nearStart.contentLength = 4800;
    // Already at the timeline start: extending left is impossible for this one only.
    auto atStart = groupClipState(2, 1, 0, 0, 480);
    atStart.lengthResizable = true;
    atStart.contentLength = 480;
    const QList<ClipSelectionDrag::ClipState> clips{nearStart, atStart};

    ClipSelectionDrag::Session session;
    session.begin(ClipSelectionDrag::Gesture::ResizeLeft, 1, clips, environment, 480.0, 0);
    QVERIFY(session.update(-240.0, 0, false));
    const auto *moved = groupPlacement(session.placements(), 1);
    const auto *clamped = groupPlacement(session.placements(), 2);
    QVERIFY(moved && clamped);
    QVERIFY2((moved->properties.clipStart == 0 && groupVisibleStart(*moved) == 0),
             "a clip with trimmed material may still be extended left");
    QVERIFY2((clamped->properties.clipStart == 0 && clamped->properties.clipLen == 480 &&
              groupVisibleStart(*clamped) == 0),
             "a clip already at tick 0 must clamp on its own instead of blocking the batch");
}

void EditorInteractionTests::clipSelectionRealTimeAnchorKeepsTruth() {
    const Timeline timeline({{0, 120}, {5760, 60}});
    const auto environment = groupEnvironment(timeline, 2);
    constexpr double trimStartMs = 500.0;
    constexpr double playLengthMs = 2500.0;
    constexpr double materialLengthMs = 5000.0;
    constexpr int visibleStartTick = 4800;

    const auto caches = AudioClip::deriveTickCaches(trimStartMs, playLengthMs, materialLengthMs,
                                                    visibleStartTick, timeline);
    ClipSelectionDrag::ClipState audio;
    audio.clipId = 7;
    audio.trackIndex = 0;
    audio.realTimeAnchored = true;
    audio.properties.id = 7;
    audio.properties.start = caches.start;
    audio.properties.clipStart = caches.clipStart;
    audio.properties.clipLen = caches.clipLen;
    audio.properties.length = caches.length;
    audio.properties.trimStartMs = trimStartMs;
    audio.properties.playLengthMs = playLengthMs;
    audio.properties.materialLengthMs = materialLengthMs;

    ClipSelectionDrag::Session session;
    // Grab 500 ms into the audio. That offset spans 480 ticks at 120 BPM and
    // only 240 ticks after moving the left edge to the 60 BPM marker.
    const auto other = groupClipState(8, 1, 4320, 0, 480);
    session.begin(ClipSelectionDrag::Gesture::Move, 7, {audio, other}, environment, 5280.0, 0);
    QVERIFY(session.update(6000.0, 0, false));
    const auto *placement = groupPlacement(session.placements(), 7);
    QVERIFY(placement);
    QCOMPARE(groupVisibleStart(*placement), visibleStartTick + 960);
    const auto *companion = groupPlacement(session.placements(), 8);
    QVERIFY(companion);
    QCOMPARE(groupVisibleStart(*companion), 5280);
    QVERIFY2((closeTo(placement->properties.trimStartMs, trimStartMs) &&
              closeTo(placement->properties.playLengthMs, playLengthMs) &&
              closeTo(placement->properties.materialLengthMs, materialLengthMs)),
             "moving a realtime-anchored clip must preserve its millisecond window");
    QVERIFY(session.update(5280.0, 0, true));
    QVERIFY(!session.moved());
}
