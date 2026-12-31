#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/RenderedColors.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QScopeGuard>
#include <QtTest/QTest>

namespace {
    QColor blendOver(const QColor &backdrop, const QColor &ink, const double alpha) {
        return QColor::fromRgb(qRound(backdrop.red() + (ink.red() - backdrop.red()) * alpha),
                               qRound(backdrop.green() + (ink.green() - backdrop.green()) * alpha),
                               qRound(backdrop.blue() + (ink.blue() - backdrop.blue()) * alpha));
    }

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
    const auto previousVariant = themes->currentVariantId();
    const auto restore = qScopeGuard([&] {
        if (!previous.isEmpty() && !previousVariant.isEmpty())
            themes->applyTheme(previous, previousVariant);
    });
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
    QVERIFY(themes->applyTheme(QStringLiteral("lite"), QStringLiteral("dark")));
    canvas.showTrackSplitPreview({0, splitTick});
    QTRY_VERIFY(previewMatches(true));
    QVERIFY(themes->applyTheme(QStringLiteral("lite"), QStringLiteral("light")));
    QTRY_VERIFY(previewMatches(true));
    canvas.clearTrackSplitPreview();
    QTRY_VERIFY(previewMatches(false));
}

void ApplicationGuiTests::trackTouchClipHandlesMatchTheNoteRing() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    Automation::TrackDraftDto track;
    Automation::ClipDraftDto clip;
    clip.properties.name = QStringLiteral("Handle clip");
    clip.properties.start = 480;
    clip.properties.length = 1920;
    clip.properties.clipLen = 1920;
    track.clips.append(clip);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    const auto id = (*context->m_appModel->tracks().first()->clips().begin())->id();
    appStatus->selectedClips = QList<int>{id};
    appStatus->selectedTrackIndex = -1;

    auto *themes = ThemeManager::instance();
    const auto previous = themes->currentThemeId();
    const auto previousVariant = themes->currentVariantId();
    const auto restore = qScopeGuard([&] {
        EditorPointer::clearTouchAffordance();
        if (!previous.isEmpty() && !previousVariant.isEmpty())
            themes->applyTheme(previous, previousVariant);
    });
    QVERIFY(themes->applyTheme(QStringLiteral("lite"), QStringLiteral("dark")));
    EditorPointer::clearTouchAffordance();
    TestSupport::TrackCanvasWindow window;
    showArrangement(window);
    if (QTest::currentTestFailed())
        return;
    auto &canvas = window.canvas();
    QTRY_VERIFY(canvas.clipPresentation(id).has_value());
    const auto rect = canvas.clipPresentation(id)->viewportRect;
    const auto handleFill = themes->semanticColor(ThemeToken::EditorClipHandleFill);
    const auto countRegion = [&](const QRectF &region, int tolerance = 4) {
        return TestSupport::countColor(TestSupport::grabQuickRect(window, region), handleFill,
                                       tolerance);
    };
    const QRectF leftBand(rect.left() - 6, rect.center().y() - 10, 4, 20);
    const QRectF rightBand(rect.right() + 2, rect.center().y() - 10, 4, 20);
    const QRectF inside(rect.left() + 2, rect.center().y() - 10, 4, 20);
    const QRectF outside(rect.left() - 20, rect.center().y() - 10, 3, 20);
    const auto area = qRound(leftBand.width() * leftBand.height());

    QTRY_COMPARE(countRegion(leftBand), 0);
    EditorPointer::latchTouchAffordance();
    canvas.requestSnapshot();
    QTRY_VERIFY(countRegion(leftBand) >= area * 3 / 4);
    QTRY_VERIFY(countRegion(rightBand) >= area * 3 / 4);
    QCOMPARE(countRegion(inside), 0);
    QCOMPARE(countRegion(outside), 0);

    EditorPointer::clearTouchAffordance();
    canvas.requestSnapshot();
    QTRY_COMPARE(countRegion(leftBand), 0);
}

void ApplicationGuiTests::mutedClipAppearanceFollowsTheme_data() {
    QTest::addColumn<QString>("themeId");
    QTest::newRow("dark") << QStringLiteral("dark");
    QTest::newRow("light") << QStringLiteral("light");
}

void ApplicationGuiTests::mutedClipAppearanceFollowsTheme() {
    QFETCH(QString, themeId);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));

    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Muted appearance");
    const auto addClip = [&](const QString &name, int start, int length, bool muted) {
        Automation::ClipDraftDto clip;
        clip.type = Automation::ClipDraftDto::Type::Singing;
        clip.properties.name = name;
        clip.properties.start = start;
        clip.properties.length = length;
        clip.properties.clipLen = length;
        clip.properties.mute = muted;
        trackDraft.clips.append(clip);
    };
    addClip(QStringLiteral("A"), 0, 1300, false);
    addClip(QStringLiteral("B"), 1500, 1800, true);
    addClip(QStringLiteral("C"), 4200, 300, true);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    auto *track = context->m_appModel->tracks().first();
    QCOMPARE(track->clips().count(), 3);
    int normalId = -1, mutedId = -1, narrowId = -1;
    for (const auto *clip : track->clips()) {
        if (clip->name() == QStringLiteral("A"))
            normalId = clip->id();
        else if (clip->name() == QStringLiteral("B"))
            mutedId = clip->id();
        else if (clip->name() == QStringLiteral("C"))
            narrowId = clip->id();
    }
    QVERIFY(normalId >= 0 && mutedId >= 0 && narrowId >= 0);

    auto *themes = ThemeManager::instance();
    const auto previousTheme = themes->currentThemeId();
    const auto previousVariant = themes->currentVariantId();
    const auto restoreTheme = qScopeGuard([&] {
        if (!previousTheme.isEmpty() && !previousVariant.isEmpty())
            themes->applyTheme(previousTheme, previousVariant);
    });
    QVERIFY(themes->applyTheme(QStringLiteral("lite"), themeId));
    appStatus->selectedTrackIndex = -1;
    TestSupport::TrackCanvasWindow window;
    TestSupport::showQuickEditorWindow(window, {640, 200});
    auto &canvas = window.canvas();
    canvas.setSceneLength(4800);
    QVERIFY(canvas.setViewScale(1, 1));
    canvas.setScrollOffset({});
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(canvas.clipPresentation(normalId).has_value());
    QTRY_VERIFY(canvas.clipPresentation(mutedId).has_value());
    QTRY_VERIFY(canvas.clipPresentation(narrowId).has_value());
    const auto normal = *canvas.clipPresentation(normalId);
    const auto muted = *canvas.clipPresentation(mutedId);
    const auto narrow = *canvas.clipPresentation(narrowId);

    const auto mutedFill = themes->semanticColor(ThemeToken::EditorClipMutedFill);
    const auto mutedForeground = themes->semanticColor(ThemeToken::EditorClipMutedForeground);
    const auto canvasColor = themes->semanticColor(ThemeToken::EditorCanvasAlternate);
    const auto normalFill = AppColorPalette::instance()->clipBackground(0);
    QVERIFY(mutedFill.isValid() && mutedForeground.isValid() && canvasColor.isValid());
    QVERIFY(mutedFill != normalFill);

    const auto countRegion = [&](const QRectF &region, const QColor &color, int tolerance = 4) {
        return TestSupport::countColor(TestSupport::grabQuickRect(window, region), color,
                                       tolerance);
    };
    const auto regionArea = [](const QRectF &region) {
        return qRound(region.width() * region.height());
    };

    const QRectF normalTitlePatch(normal.titleViewportRect.right() - 34,
                                  normal.titleViewportRect.top() + 3, 24,
                                  normal.titleViewportRect.height() - 6);
    const QRectF mutedTitlePatch(muted.titleViewportRect.right() - 34,
                                 muted.titleViewportRect.top() + 3, 24,
                                 muted.titleViewportRect.height() - 6);
    QVERIFY(normalTitlePatch.width() > 0 && normalTitlePatch.height() > 0);
    QTRY_VERIFY(countRegion(normalTitlePatch, normalFill) >= regionArea(normalTitlePatch) * 6 / 10);
    QTRY_VERIFY(countRegion(mutedTitlePatch, mutedFill) >= regionArea(mutedTitlePatch) * 6 / 10);

    const QRectF mutedBodyPatch(muted.viewportRect.left() + 40,
                                muted.titleViewportRect.bottom() + 8,
                                muted.viewportRect.width() - 80,
                                muted.viewportRect.bottom() -
                                    muted.titleViewportRect.bottom() - 16);
    QVERIFY(mutedBodyPatch.width() > 0 && mutedBodyPatch.height() > 0);
    const auto mutedBodyColor = blendOver(canvasColor, mutedFill, 64.0 / 255.0);
    QTRY_VERIFY(countRegion(mutedBodyPatch, mutedBodyColor) >= regionArea(mutedBodyPatch) / 2);
    QVERIFY(countRegion(mutedBodyPatch, mutedFill) < regionArea(mutedBodyPatch) / 10);

    const QRectF narrowIconPatch(narrow.titleViewportRect.left() + 2,
                                 narrow.titleViewportRect.top() + 2, 18,
                                 narrow.titleViewportRect.height() - 4);
    QTRY_VERIFY(countRegion(narrowIconPatch, mutedForeground, 40) >= 4);
}
