#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/TracksEditorGlobal.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/RenderedColors.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QScopeGuard>
#include <QtTest/QTest>

namespace {
    void showArrangement(TestSupport::TrackCanvasWindow &window) {
        TestSupport::showQuickEditorWindow(window, {640, 200});
        auto &canvas = window.canvas();
        canvas.setSceneLength(15360);
        QVERIFY(canvas.setViewScale(1, 1));
        canvas.setScrollOffset({});
    }
}

void ApplicationGuiTests::trackGridIsVisibleBeyondClips() {
    auto &runtime = *context->m_coreRuntime;
    for (int row = 0; row < 2; ++row)
        QVERIFY(runtime.project().insertTrack(commandContext(), row, Automation::TrackDraftDto{}));
    appStatus->selectedTrackIndex = -1;
    TestSupport::TrackCanvasWindow window;
    showArrangement(window);
    if (QTest::currentTestFailed())
        return;

    const auto &canvas = window.canvas();
    const auto background =
        ThemeManager::instance()->semanticColor(ThemeToken::EditorCanvasAlternate);
    // Look for a continuous line within a band, allowing subpixel alignment and antialiasing.
    const auto hasLine = [&](const QRectF &region, Qt::Orientation orientation) {
        const auto sample = TestSupport::grabQuickRect(window, region);
        if (TestSupport::countColor(sample, background) <= sample.width() * sample.height() / 2)
            return false;
        const bool horizontal = orientation == Qt::Horizontal;
        const int length = horizontal ? sample.width() : sample.height();
        const int breadth = horizontal ? sample.height() : sample.width();
        for (int i = 0; i < breadth; ++i) {
            const auto strip =
                horizontal ? sample.copy(0, i, length, 1) : sample.copy(i, 0, 1, length);
            if (TestSupport::countColor(strip, background) < length / 4)
                return true;
        }
        return false;
    };
    const auto bar = TestSupport::trackSceneX(&canvas, 1920) - canvas.scrollOffset().x();
    const auto divider = TracksEditorGlobal::trackHeight * canvas.scaleY();
    QTRY_VERIFY(hasLine({bar - 6, divider + 10, 12, 32}, Qt::Vertical));
    QTRY_VERIFY(hasLine({bar, divider - 6, 64, 12}, Qt::Horizontal));
}

void ApplicationGuiTests::trackSplitPreviewFollowsTheActiveTheme() {
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto track;
    Automation::ClipDraftDto clip;
    clip.properties.length = clip.properties.clipLen = 1920;
    track.clips.append(clip);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));

    auto *themes = ThemeManager::instance();
    const auto previous = themes->currentThemeId();
    const auto restore = qScopeGuard([&] { themes->applyTheme(previous); });
    TestSupport::TrackCanvasWindow window;
    showArrangement(window);
    if (QTest::currentTestFailed())
        return;
    auto &canvas = window.canvas();
    constexpr int splitTick = 960;
    const auto x = TestSupport::trackSceneX(&canvas, splitTick) - canvas.scrollOffset().x();
    const auto previewMatches = [&](bool visible) {
        const auto ink = themes->semanticColor(ThemeToken::EditorSplitLine);
        const auto pixels = TestSupport::grabQuickRect(window, {x - 5, 24, 10, 32});
        return !pixels.isNull() &&
               (TestSupport::countColor(pixels, ink, 8) >= pixels.height() / 2) == visible;
    };
    QVERIFY(themes->applyTheme(QStringLiteral("lite-dark")));
    canvas.showTrackSplitPreview({0, splitTick});
    QTRY_VERIFY(previewMatches(true));
    QVERIFY(themes->applyTheme(QStringLiteral("lite-light")));
    QTRY_VERIFY(previewMatches(true));
    canvas.clearTrackSplitPreview();
    QTRY_VERIFY(previewMatches(false));
}
