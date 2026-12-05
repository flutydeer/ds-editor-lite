#include "tst_native_desktop.h"

#include <QtTest/QTest>
#include "../TestSupport/TestAssertions.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Dialogs/Base/ProgressDialog.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"

#include <lite/GUI/Animation/IAnimatable.h>
#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QAbstractAnimation>
#include <QApplication>
#include <QScopeGuard>
#include <QLineEdit>
#include <QQuickItem>
#include <QScreen>
#include <QVariantAnimation>

namespace {

    using TestSupport::expect;

    class AnimationProbe final : public IAnimatable {
    public:
        AnimationProbe() {
            initializeAnimation();
        }

        [[nodiscard]] int effectiveDuration(int duration) const {
            return getEffectiveAnimationTime(duration);
        }

    protected:
        void afterSetAnimationEnabled(bool enabled) override {
            Q_UNUSED(enabled)
        }

        void afterSetTimeScale(double scale) override {
            Q_UNUSED(scale)
        }
    };

} // namespace

namespace {
    struct AnimationSettingsReset {
        ~AnimationSettingsReset() {
            ThemeManager::instance()->setAnimationSettings(true, 1.0);
        }
    };
}

void NativeDesktopTests::effectiveDurationPolicy() {
    AnimationSettingsReset fixture;
    auto *theme = ThemeManager::instance();
    theme->setAnimationSettings(true, 2.0);
    AnimationProbe probe;

    expect(probe.effectiveDuration(100) == 200,
           "enabled animations should use the configured time scale");

    theme->setAnimationSettings(false, 2.0);
    expect(probe.effectiveDuration(100) == 0, "disabled animations should be immediate");
}

void NativeDesktopTests::dialogTitleBarRuntimeUpdate() {
    AnimationSettingsReset fixture;
    auto *theme = ThemeManager::instance();
    auto *appearance = appOptions->appearance();
    const auto previousFrame = appearance->nativeFrameOverride;
    const auto restoreFrame = qScopeGuard([&] { appearance->nativeFrameOverride = previousFrame; });
    appearance->nativeFrameOverride = false;

    QuickFormDialog dialog;
    dialog.resize(320, 120);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto *title = dialog.rootObject()->findChild<QQuickItem *>(QStringLiteral("DialogTitleBar"));
    QVERIFY(title);

    QEvent activate(QEvent::WindowActivate);
    QEvent deactivate(QEvent::WindowDeactivate);
    theme->setAnimationSettings(false, 1);
    QApplication::sendEvent(&dialog, &activate);
    QCOMPARE(title->opacity(), 1.0);
    theme->setAnimationSettings(true, 2);
    QApplication::sendEvent(&dialog, &deactivate);
    QVERIFY(title->opacity() > 0.5);
    theme->setAnimationSettings(false, 2);
    QCOMPARE(title->opacity(), 0.5);
    theme->setAnimationSettings(true, 1);
    QApplication::sendEvent(&dialog, &activate);
    QTRY_COMPARE(title->opacity(), 1.0);
}

void NativeDesktopTests::progressAndTapTempoLevels() {
    AnimationSettingsReset fixture;
    auto *theme = ThemeManager::instance();
    theme->setAnimationSettings(true, 2.0);

    ProgressDialog progress;
    progress.show();
    QVERIFY(QTest::qWaitForWindowExposed(&progress));
    auto *bar = progress.formItem()->findChild<QQuickItem *>(QStringLiteral("taskProgressBar"));
    QVERIFY(bar);
    progress.setProgressIndeterminate(false);
    progress.setProgressValue(75);
    QCOMPARE(bar->property("value").toReal(), 75.0);
    QVERIFY(bar->property("paintedPosition").toReal() < 0.75);
    theme->setAnimationSettings(false, 2.0);
    QCOMPARE(bar->property("paintedPosition").toReal(), 0.75);
    progress.forceClose();

    theme->setAnimationSettings(true, 2.0);
    qint64 now = 0;
    EditTempoDialog tempo(0, 120, {}, [&] { return now; });
    QVERIFY(tempo.formItem());
    auto *editor = tempo.findChild<TimelineMarkerEditor *>();
    auto *tap = tempo.formItem()->findChild<QQuickItem *>(QStringLiteral("btnTapTempo"));
    QVERIFY(editor && tap);
    for (int i = 0; i < 13; ++i) {
        editor->recordTap();
        now += 500;
    }
    QVERIFY(tap->property("progress").toReal() < 0.75);
    theme->setAnimationSettings(false, 2.0);
    QCOMPARE(tap->property("progress").toReal(), 0.75);
}

void NativeDesktopTests::toolTipImmediateCompletion() {
    AnimationSettingsReset fixture;
    auto *theme = ThemeManager::instance();
    theme->setAnimationSettings(true, 2.0);

    ToolTip toolTip(QStringLiteral("Animation settings"));

    toolTip.showAt(QPoint());
    expect(!qFuzzyCompare(toolTip.windowOpacity(), 1.0),
           "tooltip presentation should animate when enabled");

    theme->setAnimationSettings(false, 2.0);
    expect(qFuzzyCompare(toolTip.windowOpacity(), 1.0),
           "disabling animations should finish tooltip presentation");

    int finishedCount = 0;
    QObject::connect(&toolTip, &ToolTip::hideAnimationFinished,
                     [&finishedCount] { ++finishedCount; });
    toolTip.hideWithAnimation();
    expect(finishedCount == 1, "an immediate tooltip hide should preserve its completion signal");
    expect(!toolTip.isVisible(), "an immediate tooltip hide should hide the widget");
}

void NativeDesktopTests::toolTipAnchorScreenClamping() {
    AnimationSettingsReset fixture;
    const auto *screen = QApplication::primaryScreen();
    expect(screen, "the tooltip anchor test requires a screen");
    if (!screen)
        return;

    QLineEdit editor;
    editor.show();
    editor.raise();
    editor.activateWindow();
    editor.setFocus();
    QTRY_VERIFY(editor.hasFocus());
    ToolTip toolTip(QStringLiteral("Anchored tooltip"), &editor);
    toolTip.setAnimationEnabled(false);
    const auto available = screen->availableGeometry();
    toolTip.showAbove({available.topLeft(), QSize(8, 8)});
    QTRY_VERIFY(toolTip.isExposed());
    QCOMPARE(QGuiApplication::focusWindow(), editor.windowHandle());
    QVERIFY(editor.hasFocus());

    const auto geometry = toolTip.frameGeometry();
    expect(geometry.left() >= available.left() && geometry.top() >= available.top(),
           "an anchored tooltip must remain on the anchor's screen at its top-left edge");
}
