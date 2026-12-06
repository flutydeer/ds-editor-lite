#include "tst_parameters.h"

#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditController.h"
#include "UI/Views/ClipEditor/CurveRenderUtils.h"
#include "UI/Views/ClipEditor/PianoRoll/PitchDisplayStrategy.h"

#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>

#include <QCoreApplication>
#include <QtTest/QTest>
#include "../TestSupport/TestAssertions.h"

namespace {


    using TestSupport::expect;

    AnchorCurve *makeAnchorCurve(const std::initializer_list<int> ticks) {
        auto *curve = new AnchorCurve;
        for (const auto tick : ticks)
            curve->insertNode(new AnchorNode(tick, 6000));
        return curve;
    }

    void testDisplayModeMapping() {
        using namespace EditorViewGlobal;
        expect(PitchDisplayStrategy::displayModeForEditMode(Select) == PitchDisplayMode::Final,
               "selection mode must use the final pitch presentation");
        expect(PitchDisplayStrategy::displayModeForEditMode(DrawPitch) == PitchDisplayMode::Draw,
               "drawing mode must use the draw pitch presentation");
        expect(PitchDisplayStrategy::displayModeForEditMode(ErasePitch) == PitchDisplayMode::Draw,
               "erase mode must use the draw pitch presentation");
        expect(PitchDisplayStrategy::displayModeForEditMode(TracePitch) == PitchDisplayMode::Draw,
               "trace mode must use the draw pitch presentation");
        expect(PitchDisplayStrategy::displayModeForEditMode(ModulatePitch) ==
                   PitchDisplayMode::Draw,
               "modulation mode must use the draw pitch presentation");
        expect(PitchDisplayStrategy::displayModeForEditMode(EditPitchAnchor) ==
                   PitchDisplayMode::Anchor,
               "anchor mode must use the anchor pitch presentation");
    }

    void testPitchEditModeClassification() {
        using namespace EditorViewGlobal;
        expect(!isPitchEditMode(Select), "selection mode must not edit pitch");
        expect(!isPitchEditMode(IntervalSelect), "interval selection mode must not edit pitch");
        expect(!isPitchEditMode(DrawNote), "note drawing mode must not edit pitch");
        expect(!isPitchEditMode(EraseNote), "note erase mode must not edit pitch");
        expect(!isPitchEditMode(SplitNote), "note split mode must not edit pitch");
        expect(isPitchEditMode(DrawPitch), "pitch drawing mode must edit pitch");
        expect(isPitchEditMode(EditPitchAnchor), "pitch anchor mode must edit pitch");
        expect(isPitchEditMode(ErasePitch), "pitch erase mode must edit pitch");
        expect(isPitchEditMode(TracePitch), "pitch trace mode must edit pitch");
        expect(isPitchEditMode(ModulatePitch), "pitch modulation mode must edit pitch");
    }

    void testDisplayLayers() {
        DrawCurve edited;
        edited.setLocalStart(10);
        edited.setValues({6000, 6100, 6200});
        const QList<DrawCurve *> editedCurves{&edited};
        const QList<PitchDisplayInterval> anchorCoverage{
            {15, 30}
        };

        const auto finalLayers = PitchDisplayStrategy::displayLayers(PitchDisplayMode::Final,
                                                                     editedCurves, anchorCoverage);
        expect(finalLayers.size() == 1 &&
                   finalLayers.first().curveSource == PitchDisplayCurveSource::Merged &&
                   finalLayers.first().maximumAlpha == 168 &&
                   finalLayers.first().hiddenCoverage == anchorCoverage,
               "final mode must render one merged layer outside anchor coverage");

        const auto drawLayers = PitchDisplayStrategy::displayLayers(PitchDisplayMode::Draw,
                                                                    editedCurves, anchorCoverage);
        expect(drawLayers.size() == 2 &&
                   drawLayers.first().curveSource == PitchDisplayCurveSource::Original &&
                   drawLayers.last().curveSource == PitchDisplayCurveSource::Edited &&
                   drawLayers.last().maximumAlpha == 230 &&
                   drawLayers.last().dashedCoverage == anchorCoverage,
               "draw mode must share its original and edited layer policy");

        const auto anchorLayers = PitchDisplayStrategy::displayLayers(PitchDisplayMode::Anchor,
                                                                      editedCurves, anchorCoverage);
        expect(anchorLayers.size() == 1 &&
                   anchorLayers.first().curveSource == PitchDisplayCurveSource::Merged &&
                   anchorLayers.first().maximumAlpha == 80 &&
                   anchorLayers.first().dashedCoverage == anchorCoverage,
               "anchor mode must render one muted merged layer");
    }

    void testAnchorCoverage() {
        auto *source = makeAnchorCurve({0, 10});
        auto *target = makeAnchorCurve({20, 30});
        auto *dragged = source->nodes().toList().last();
        dragged->setPos(25);

        AnchorEditor::AnchorOverlayState state;
        state.visibleCurves = {source, target};
        state.dragging = true;
        state.dragNodeInfos = {
            {dragged, source, target, 10, 6000}
        };
        const auto coverage = PitchDisplayStrategy::anchorCoverage(state);
        expect(coverage.size() == 1 && coverage.first().startTick == 20 &&
                   coverage.first().endTick == 30,
               "anchor coverage must use the shared drag presentation state");

        delete source;
        delete target;
    }

    void testCurveSampling() {
        DrawCurve curve;
        curve.setLocalStart(0);
        curve.setValues({0, 1, 2, 3, 4, 5});

        const auto sparse = CurveRenderUtils::sampleCurve(curve, 0, 20, 0.2, 1.0);
        expect(sparse.pointIndices == QVector<int>({0, 2, 4}) && sparse.lastVisitedIndex == 5,
               "sampling must retain the classic strict pixel-distance threshold");

        const auto clipped = CurveRenderUtils::sampleCurve(curve, 12, 20, 1.0, 1.0);
        expect(clipped.pointIndices == QVector<int>({2, 3, 4, 5}) && clipped.lastVisitedIndex == 5,
               "sampling must retain one accepted point beyond the visible end");

        // A short viewport of a long imported curve fits in a few dozen pixels.
        curve.setValues(QList<int>(1'000'000, 0));
        curve.replaceValue(100'026, 800);
        const auto longCurve = CurveRenderUtils::sampleCurve(curve, 500'000, 500'200, 0.125, 1.0);
        expect(longCurve.pointIndices.first() == 100'000 &&
                   longCurve.pointIndices.last() == 100'040 &&
                   longCurve.lastVisitedIndex == 100'041,
               "sampling must retain the viewport's first and last crossings in a long curve");
        expect(longCurve.pointIndices.contains(100'026),
               "the same narrow extrema must remain visible after clipping a long curve");
        expect(longCurve.pointIndices.capacity() * sizeof(int) < 4096,
               "a short viewport must not allocate storage for the rest of the recording");
        const auto overview = CurveRenderUtils::sampleCurve(curve, 0, 4'999'995, 0.0001, 1.0);
        expect(overview.pointIndices.size() <= 501 && overview.lastVisitedIndex == 999'999,
               "an overview must visit the final sample within a screen-sized vertex budget");
    }

    void testMergedCurveCache() {
        DrawCurve original;
        original.setLocalStart(0);
        original.setValues({100, 100, 100});
        DrawCurve edited;
        edited.setLocalStart(0);
        edited.setValues({200, 200, 200});
        const QList<DrawCurve *> originalCurves{&original};
        const QList<DrawCurve *> editedCurves{&edited};

        PitchDisplayStrategy::MergedCurveCache cache;
        const auto &initial = cache.mergedCurves(originalCurves, editedCurves);
        expect(initial.size() == 1 && initial.first()->values().first() == 200,
               "merged curve cache must build the current pitch data");

        edited.setValues({300, 300, 300});
        const auto &cached = cache.mergedCurves(originalCurves, editedCurves);
        expect(cached.first()->values().first() == 200,
               "merged curve cache must reuse data between snapshots");

        cache.invalidate();
        const auto &rebuilt = cache.mergedCurves(originalCurves, editedCurves);
        expect(rebuilt.first()->values().first() == 300,
               "merged curve cache must rebuild after pitch data changes");
    }
}

void ParametersTests::pitchDisplayStrategyDisplayModeMapping() {
    testDisplayModeMapping();
}

void ParametersTests::pitchDisplayStrategyPitchEditModeClassification() {
    testPitchEditModeClassification();
}

void ParametersTests::pitchDisplayStrategyDisplayLayers() {
    testDisplayLayers();
}

void ParametersTests::pitchDisplayStrategyAnchorCoverage() {
    testAnchorCoverage();
}

void ParametersTests::pitchDisplayStrategyCurveSampling() {
    testCurveSampling();
}

void ParametersTests::pitchDisplayStrategyMergedCurveCache() {
    testMergedCurveCache();
}
