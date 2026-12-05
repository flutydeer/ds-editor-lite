#include "tst_gui_components.h"
#include <QAccessible>

#include <lite/GUI/Animation/ElasticAnimator.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Controls/ToolTipFilter.h>

#include <QtTest/QTest>
#include <QPointer>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QPushButton>
#include <QEnterEvent>

#include <memory>

void GuiComponentTests::reachesTarget_data() {
    QTest::addColumn<QPointF>("target");
    QTest::newRow("positive") << QPointF(100, 50);
    QTest::newRow("negative") << QPointF(-80, -20);
}

void GuiComponentTests::reachesTarget() {
    QFETCH(QPointF, target);
    ElasticAnimator animator;
    animator.setSmoothness(0.1);
    animator.setResponsiveness(0.2);
    QSignalSpy updates(&animator, &ElasticAnimator::positionUpdated);
    animator.setTarget(target);
    QTRY_COMPARE_WITH_TIMEOUT(animator.position(), target, 5000);
    QCOMPARE(animator.velocity(), QPointF());
    QVERIFY(!updates.isEmpty());
    QCOMPARE(updates.last().at(0).toPointF(), target);
}

void GuiComponentTests::replacingTargetChangesDestination() {
    ElasticAnimator animator;
    animator.setSmoothness(0.1);
    animator.setResponsiveness(0.2);
    animator.setTarget(QPointF(100, 50));
    QTRY_VERIFY(animator.position() != QPointF());
    const QPointF replacement(-20, 60);
    animator.setTarget(replacement);
    QTRY_COMPARE_WITH_TIMEOUT(animator.position(), replacement, 5000);
    QCOMPARE(animator.velocity(), QPointF());
}

void GuiComponentTests::meterPeaksHoldDecayAndKeepClippingLatched() {
    LevelMeterViewModel model(20, 20);
    QSignalSpy peakText(&model, &LevelMeterViewModel::peakValueChanged);
    model.setLevels(0, -6);
    QVERIFY(!model.clippedL() && !model.clippedR());
    QCOMPARE(model.levelL(), 1.0);
    QCOMPARE(model.peakValue(), 0.0);
    model.setLevels(3, 6);
    QVERIFY(model.clippedL() && model.clippedR());
    QVERIFY(model.levelR() > model.levelL() && model.levelL() > 1.0);
    QCOMPARE(model.peakValue(), 6.0);
    model.setLevels(-70, -70);
    QCOMPARE(model.levelL(), 0.0);
    QCOMPARE(model.levelR(), 0.0);
    QCOMPARE(model.peakValue(), 6.0);
    QTRY_COMPARE(model.displayedPeakL(), 0.0);
    QTRY_COMPARE(model.displayedPeakR(), 0.0);
    QCOMPARE(model.peakValue(), -70.0);
    QVERIFY(!peakText.isEmpty());
    QCOMPARE(peakText.last().at(0).toDouble(), -70.0);
    QVERIFY(model.clippedL() && model.clippedR());
    model.resetClip();
    QVERIFY(!model.clippedL() && !model.clippedR());
}

void GuiComponentTests::aNewMeterPeakInterruptsDecay() {
    LevelMeterViewModel model(1, 60000);
    model.setLevels(0, -70);
    model.setLevels(-70, -70);
    QTRY_VERIFY(model.displayedPeakL() > 0.0 && model.displayedPeakL() < 1.0);
    model.setLevels(6, -70);
    QVERIFY(model.displayedPeakL() > 1.0);
    QCOMPARE(model.peakValue(), 6.0);
    model.setLevels(-70, -70);
    QCOMPARE(model.peakValue(), 6.0);
}

void GuiComponentTests::toastContextLifetime_data() {
    QTest::addColumn<bool>("replaceContext");
    QTest::newRow("replace-context") << true;
    QTest::newRow("destroy-owner") << false;
}

void GuiComponentTests::toastContextLifetime() {
    QFETCH(bool, replaceContext);
    auto *toast = Toast::instance();
    const auto animationEnabled = toast->animationEnabled();
    const auto cleanup = qScopeGuard([&] {
        Toast::setPresentationWindow(nullptr);
        toast->setAnimationEnabled(animationEnabled);
    });
    toast->setAnimationEnabled(false);
    const auto currentToast = [toast] {
        return QPointer(toast->findChild<QQuickWindow *>(QStringLiteral("toast")));
    };
    auto owner = std::make_unique<QQuickWindow>();
    QQuickWindow nextOwner;
    nextOwner.setGeometry(30, 30, 400, 260);
    Toast::setPresentationWindow(owner.get());
    Toast::show(QStringLiteral("Current owner message"));
    Toast::show(QStringLiteral("Queued owner message"));
    QVERIFY(!currentToast());
    owner->show();
    QTRY_VERIFY(currentToast());
    const auto original = currentToast();
    QVERIFY(original->isVisible());
    QCOMPARE(original->transientParent(), owner.get());
    QVERIFY(original->flags().testFlag(Qt::WindowDoesNotAcceptFocus));
    QVERIFY(original->flags().testFlag(Qt::WindowTransparentForInput));
    if (replaceContext) {
        Toast::setPresentationWindow(&nextOwner);
        QVERIFY(!original);
    }
    owner.reset();
    QVERIFY(!original);
    // Deliver the same callback as an expired timer without waiting on wall-clock time.
    QVERIFY(QMetaObject::invokeMethod(toast, "hideToast", Qt::DirectConnection));
    Toast::setPresentationWindow(&nextOwner);
    nextOwner.show();
    Toast::show(QStringLiteral("New owner message"));
    Toast::show(QStringLiteral("Next queued message"));
    QTRY_VERIFY(currentToast());
    const auto first = currentToast();
    QCOMPARE(first->title(), QStringLiteral("New owner message"));
    QCOMPARE(first->transientParent(), &nextOwner);
    QVERIFY(QTest::qWaitForWindowExposed(first));
    QImage frame;
    const auto painted = [&] {
        frame = first->grabWindow();
        return !frame.isNull() && frame.pixelColor(frame.rect().center()).alpha() > 0;
    };
    QTRY_VERIFY(painted());
    QCOMPARE(frame.pixelColor(0, 0).alpha(), 0);
    const auto origin = nextOwner.position();
    const auto presented = first->position();
    nextOwner.setPosition(origin + QPoint(28, 34));
    QTRY_COMPARE(first->position(), presented + QPoint(28, 34));
    QVERIFY(QMetaObject::invokeMethod(toast, "hideToast", Qt::DirectConnection));
    QVERIFY(!first);
    const auto second = currentToast();
    QVERIFY(second);
    QCOMPARE(second->title(), QStringLiteral("Next queued message"));
    QVERIFY(QMetaObject::invokeMethod(toast, "hideToast", Qt::DirectConnection));
    QVERIFY(!second);
    QVERIFY(!currentToast());
}

void GuiComponentTests::tooltipHoverRestoresUpdatedContent() {
    QPushButton button(QStringLiteral("Action"));
    button.setToolTip(QStringLiteral("Action tooltip"));
    button.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
    ToolTipFilter filter(&button, 0, false, false);
    button.installEventFilter(&filter);
    filter.setMessage({QStringLiteral("First description"), QStringLiteral("Second description")});
    button.show();
    const auto enter = [&] {
        const QPointF position = button.rect().center();
        QEnterEvent event(position, position, button.mapToGlobal(position.toPoint()));
        QApplication::sendEvent(&button, &event);
    };
    enter();
    QTRY_VERIFY(button.findChild<ToolTip *>());
    auto tip = QPointer(button.findChild<ToolTip *>());
    QVERIFY(tip);
    QTRY_VERIFY(tip->isExposed());
    QCOMPARE(tip->title(), button.toolTip());
    QCOMPARE(tip->shortcutKey(), button.shortcut().toString());
    QCOMPARE(tip->message(), filter.message());
#if QT_CONFIG(accessibility)
    const auto *accessible = QAccessible::queryAccessibleInterface(tip);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::ToolTip);
    QCOMPARE(accessible->text(QAccessible::Name), button.toolTip());
    QCOMPARE(accessible->text(QAccessible::Accelerator), button.shortcut().toString());
    QCOMPARE(accessible->text(QAccessible::Description), filter.message().join('\n'));
#endif
    const auto original = tip->grabWindow();
    QVERIFY(!original.isNull());
    filter.setMessage({QStringLiteral("Updated description")});
    QCOMPARE(tip->message(), QStringList{QStringLiteral("Updated description")});
    QTRY_VERIFY([&] {
        const auto updated = tip->grabWindow();
        return !updated.isNull() && updated.height() < original.height();
    }());

    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(&button, &leave);
    // An owner can dismiss the same card while its deferred deletion is pending.
    if (tip)
        tip->hideWithAnimation();
    QTRY_VERIFY(tip.isNull());
    button.setToolTip(QStringLiteral("Changed action"));
    filter.setMessage({QStringLiteral("Description after reopening")});
    enter();
    QTRY_VERIFY(button.findChild<ToolTip *>());
    tip = button.findChild<ToolTip *>();
    QTRY_VERIFY(tip->isVisible());
    QCOMPARE(tip->title(), button.toolTip());
    QCOMPARE(tip->shortcutKey(), button.shortcut().toString());
    QCOMPARE(tip->message(), QStringList{QStringLiteral("Description after reopening")});
    button.hide();
    QTRY_VERIFY(tip.isNull());
}
