#include "tst_gui_components.h"

#include <lite/GUI/Controls/MixerSliderItem.h>
#include <QQuickWindow>
#include <lite/GUI/Controls/SvsSeekbar.h>
#include <lite/GUI/Controls/OverlayScrollBar.h>
#include <lite/GUI/Controls/SvsExpressionSpinBox.h>
#include <lite/GUI/Controls/SvsExpressionDoubleSpinBox.h>
#include <lite/GUI/Controls/LineEdit.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/Menu.h>

#include <QAbstractScrollArea>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyle>
#include <QStyleFactory>
#include <QTimer>
#include <QClipboard>
#include <QMimeData>
#include <QtTest/QTest>

#include <type_traits>
#include <memory>

namespace {
    void moveWithLeftButton(QWidget &widget, const QPoint &position) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position),
                         QPointF(widget.mapToGlobal(position)), Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&widget, &move);
    }
}

void GuiComponentTests::textInputMenusKeepEditingActionsAndCopyAppearance_data() {
    QTest::addColumn<bool>("combo");
    QTest::newRow("text-field") << false;
    QTest::newRow("editable-combo") << true;
}

void GuiComponentTests::textInputMenusKeepEditingActionsAndCopyAppearance() {
    QFETCH(bool, combo);
    auto savedClipboard = std::make_unique<QMimeData>();
    if (const auto *mime = QApplication::clipboard()->mimeData()) {
        for (const auto &format : mime->formats())
            savedClipboard->setData(format, mime->data(format));
    }
    const auto restoreClipboard =
        qScopeGuard([&] { QApplication::clipboard()->setMimeData(savedClipboard.release()); });
    std::unique_ptr<QWidget> owner;
    QLineEdit *input = nullptr;
    if (combo) {
        auto editor = std::make_unique<ComboBox>();
        editor->setEditable(true);
        input = editor->lineEdit();
        owner = std::move(editor);
    } else {
        auto editor = std::make_unique<LineEdit>();
        input = editor.get();
        owner = std::move(editor);
    }
    QVERIFY(input);
    owner->resize(320, 40);
    owner->show();
    owner->activateWindow();
    QTest::mouseClick(input, Qt::LeftButton);
    QTRY_VERIFY(input->hasFocus());
    QTest::keyClicks(input, "selected words");
    QTest::keySequence(input, QKeySequence::SelectAll);

    const auto choose = [&](const QString &name, QImage *icon = nullptr) {
        const auto position = input->rect().center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, input->mapToGlobal(position));
        QApplication::sendEvent(input, &event);
        QPointer<Menu> menu = qobject_cast<Menu *>(QApplication::activePopupWidget());
        QVERIFY(menu);
        const auto close = qScopeGuard([&] {
            if (menu)
                menu->close();
        });
        auto *action = menu->findChild<QAction *>(name);
        QVERIFY(action && action->isEnabled());
        if (icon)
            *icon = action->icon().pixmap(16, 16).toImage();
        QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier,
                          menu->actionGeometry(action).center());
        QTRY_VERIFY(menu.isNull());
    };
    QImage editableCopyIcon;
    choose(QStringLiteral("edit-copy"), &editableCopyIcon);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("selected words"));
    QVERIFY(!editableCopyIcon.isNull());
    QApplication::clipboard()->setText(QStringLiteral("replacement"));
    choose(QStringLiteral("edit-paste"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(input->text(), QStringLiteral("replacement"));
    choose(QStringLiteral("edit-undo"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(input->text(), QStringLiteral("selected words"));

    input->setReadOnly(true);
    QTest::keySequence(input, QKeySequence::SelectAll);
    QImage readOnlyCopyIcon;
    choose(QStringLiteral("edit-copy"), &readOnlyCopyIcon);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("selected words"));
    QCOMPARE(input->text(), QStringLiteral("selected words"));
    QCOMPARE(readOnlyCopyIcon, editableCopyIcon);
}

void GuiComponentTests::expressionSpinBoxMenuEditsTheDisplayedValue_data() {
    QTest::addColumn<bool>("fractional");
    QTest::newRow("integer") << false;
    QTest::newRow("fractional") << true;
}

void GuiComponentTests::expressionSpinBoxMenuEditsTheDisplayedValue() {
    QFETCH(bool, fractional);
    const auto exercise = [](auto &editor) {
        using Editor = std::remove_reference_t<decltype(editor)>;
        editor.setRange(0, 100);
        if constexpr (std::is_same_v<Editor, SVS::ExpressionDoubleSpinBox>)
            editor.setSingleStep(0.25);
        else
            editor.setSingleStep(2);
        editor.resize(220, 32);
        editor.show();
        editor.activateWindow();
        QTRY_VERIFY(editor.isVisible());
        auto *input = editor.template findChild<QLineEdit *>();
        QVERIFY(input);
        QTest::mouseClick(input, Qt::LeftButton);
        input->selectAll();
        QTest::keyClicks(input, "6/2");
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(double(editor.value()), 3.0);

        for (const bool up : {true, false}) {
            const auto position = editor.rect().center();
            QContextMenuEvent event(QContextMenuEvent::Mouse, position,
                                    editor.mapToGlobal(position));
            QApplication::sendEvent(&editor, &event);
            QPointer<QMenu> menu = editor.template findChild<QMenu *>();
            QVERIFY(menu);
            QTRY_VERIFY(menu->isVisible());
            QAction *chosen = nullptr;
            for (auto *action : menu->actions()) {
                if (action->text() == (up ? Editor::tr("Step Up") : Editor::tr("Step Down")))
                    chosen = action;
            }
            QVERIFY(chosen && chosen->isEnabled());
            const auto closeOnFailure = qScopeGuard([&] {
                if (menu)
                    menu->close();
            });
            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier,
                              menu->actionGeometry(chosen).center());
            QCOMPARE(double(editor.value()), up ? 3.0 + editor.singleStep() : 3.0);
            QTRY_VERIFY(menu.isNull());
        }
    };
    if (fractional) {
        SVS::ExpressionDoubleSpinBox editor;
        exercise(editor);
    } else {
        SVS::ExpressionSpinBox editor;
        exercise(editor);
    }
}

void GuiComponentTests::seekBarTrackingControlsWhenDraggedValuesCommit_data() {
    QTest::addColumn<bool>("tracking");
    QTest::newRow("live-value") << true;
    QTest::newRow("commit-on-release") << false;
}

void GuiComponentTests::seekBarTrackingControlsWhenDraggedValuesCommit() {
    QFETCH(bool, tracking);
    const auto originalCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(originalCursor); });
    SVS::SeekBar slider;
    slider.setAnimationEnabled(false);
    slider.setRange(0, 100);
    slider.setInterval(5);
    slider.setValue(50);
    slider.setTracking(tracking);
    slider.resize(220, 20);
    slider.show();
    slider.activateWindow();
    QTRY_VERIFY(slider.isVisible());
    const QPoint press(110, 10);
    const QPoint release(150, 10);
    QCursor::setPos(slider.mapToGlobal(press));
    QCoreApplication::processEvents();
    QSignalSpy moved(&slider, &SVS::SeekBar::sliderMoved);
    QSignalSpy changed(&slider, &SVS::SeekBar::valueChanged);
    const auto releaseOnFailure = qScopeGuard([&] {
        if (slider.isSliderDown())
            QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier, release);
    });
    QTest::mouseClick(&slider, Qt::RightButton, Qt::NoModifier, release);
    QCOMPARE(slider.value(), 50.0);
    QCOMPARE(slider.sliderPosition(), 50.0);
    QVERIFY(!slider.isSliderDown());
    QVERIFY(moved.isEmpty());
    QVERIFY(changed.isEmpty());
    QTest::mousePress(&slider, Qt::LeftButton, Qt::NoModifier, press);
    QVERIFY(slider.isSliderDown());
    moveWithLeftButton(slider, release);
    QCOMPARE(slider.sliderPosition(), 70.0);
    QCOMPARE(slider.value(), tracking ? 70.0 : 50.0);
    QCOMPARE(moved.count(), 1);
    QCOMPARE(moved.first().first().toDouble(), 70.0);
    QCOMPARE(changed.count(), tracking ? 1 : 0);
    QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(!slider.isSliderDown());
    QCOMPARE(slider.value(), 70.0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().first().toDouble(), 70.0);
    slider.setValue(20);
    QCOMPARE(slider.value(), 20.0);
    QCOMPARE(moved.count(), 1);
    QCOMPARE(changed.count(), 2);
}

void GuiComponentTests::seekBarKeyboardStepsClampAndDoubleClickResets() {
    const auto originalCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(originalCursor); });
    SVS::SeekBar slider;
    slider.setAnimationEnabled(false);
    slider.setRange(-10, 10);
    slider.setSingleStep(2);
    slider.setPageStep(6);
    slider.setDefaultValue(2);
    slider.resize(220, 20);
    slider.show();
    slider.activateWindow();
    slider.setFocus();
    QTRY_VERIFY(slider.hasFocus());
    QSignalSpy moved(&slider, &SVS::SeekBar::sliderMoved);
    QSignalSpy changed(&slider, &SVS::SeekBar::valueChanged);
    QTest::keyClick(&slider, Qt::Key_Right);
    QCOMPARE(slider.value(), 2.0);
    QTest::keyClick(&slider, Qt::Key_Up);
    QCOMPARE(slider.value(), 4.0);
    QTest::keyClick(&slider, Qt::Key_Left);
    QCOMPARE(slider.value(), 2.0);
    QTest::keyClick(&slider, Qt::Key_PageUp);
    QCOMPARE(slider.value(), 8.0);
    QTest::keyClick(&slider, Qt::Key_PageDown);
    QCOMPARE(slider.value(), 2.0);
    QTest::keyClick(&slider, Qt::Key_End);
    QCOMPARE(slider.value(), 10.0);
    const auto atMaximum = changed.count();
    QTest::keyClick(&slider, Qt::Key_Right);
    QCOMPARE(slider.value(), 10.0);
    QCOMPARE(changed.count(), atMaximum);
    QTest::keyClick(&slider, Qt::Key_Home);
    QCOMPARE(slider.value(), -10.0);
    const auto atMinimum = changed.count();
    QTest::keyClick(&slider, Qt::Key_Down);
    QCOMPARE(slider.value(), -10.0);
    QCOMPARE(changed.count(), atMinimum);
    QVERIFY(moved.isEmpty());
    for (const auto key : {Qt::Key_Return, Qt::Key_Space}) {
        slider.setValue(6);
        const auto beforeKeyReset = changed.count();
        QTest::keyClick(&slider, key);
        QCOMPARE(slider.value(), 2.0);
        QCOMPARE(changed.count(), beforeKeyReset + 1);
        QTest::keyClick(&slider, key);
        QCOMPARE(changed.count(), beforeKeyReset + 1);
    }
    QVERIFY(moved.isEmpty());
    slider.setValue(0);
    const auto beforeReset = changed.count();
    const QPoint center(110, 10);
    QCursor::setPos(slider.mapToGlobal(center));
    QCoreApplication::processEvents();
    QTest::mouseDClick(&slider, Qt::RightButton, Qt::NoModifier, center);
    QTest::mouseRelease(&slider, Qt::RightButton, Qt::NoModifier, center);
    QCOMPARE(slider.value(), 0.0);
    QCOMPARE(changed.count(), beforeReset);
    QVERIFY(!slider.isSliderDown());
    // The QWidget overload sends only the double-click event, so supply the first click.
    QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, center);
    QCOMPARE(slider.value(), 0.0);
    QCOMPARE(changed.count(), beforeReset);
    QTest::mouseDClick(&slider, Qt::LeftButton, Qt::NoModifier, center);
    QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier, center);
    QCOMPARE(slider.value(), 2.0);
    QCOMPARE(changed.count(), beforeReset + 1);
    QVERIFY(!slider.isSliderDown());
}

void GuiComponentTests::mixerSliderDragsCommitAndDoubleClickResets_data() {
    QTest::addColumn<bool>("vertical");
    QTest::addColumn<bool>("touch");
    QTest::newRow("gain-fader") << true << false;
    QTest::newRow("pan-slider") << false << false;
    QTest::newRow("gain-touch") << true << true;
    QTest::newRow("pan-touch") << false << true;
}

void GuiComponentTests::mixerSliderDragsCommitAndDoubleClickResets() {
    QFETCH(bool, vertical);
    QFETCH(bool, touch);
    const auto originalCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(originalCursor); });
    QQuickWindow window;
    window.resize(vertical ? QSize(64, 220) : QSize(220, 24));
    MixerSliderItem slider(window.contentItem());
    slider.setKind(vertical ? MixerSliderItem::Gain : MixerSliderItem::Pan);
    slider.setSize(window.size());
    const QPoint press = vertical ? QPoint(32, 199) : QPoint(110, 12);
    const QPoint release = vertical ? QPoint(32, 120) : QPoint(160, 12);
    const double initialValue = vertical ? -54. : 0.;
    const double externalValue = vertical ? -12. : -0.3;
    slider.setValue(initialValue);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy moved(&slider, &MixerSliderItem::previewed);
    QSignalSpy changed(&slider, &MixerSliderItem::valueChanged);
    auto *touchDevice = QTest::createTouchDevice();
    auto gesture = QTest::touchEvent(&window, touchDevice, false);
    slider.setValue(externalValue);
    const auto changesBeforeReset = changed.count();
    if (!touch && vertical) {
        const QPoint outsideThumb(window.width() / 2, window.height() / 10);
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, outsideThumb);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, outsideThumb);
        QCOMPARE(slider.value(), externalValue);
        QCOMPARE(changed.count(), changesBeforeReset);
    }
    const auto resetPoint = touch ? QPoint(window.width() / 2, window.height() / 2) : release;
    if (touch) {
        gesture.press(0, resetPoint).commit();
        gesture.release(0, resetPoint).commit();
    } else {
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, resetPoint);
    }
    QCOMPARE(slider.value(), externalValue);
    QCOMPARE(changed.count(), changesBeforeReset);
    if (touch) {
        gesture.press(0, resetPoint).commit();
        gesture.release(0, resetPoint).commit();
    } else {
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, resetPoint);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, resetPoint);
    }
    QCOMPARE(slider.value(), 0.0);
    QCOMPARE(slider.sliderPosition(), 0.0);
    QCOMPARE(changed.count(), changesBeforeReset + 1);
    QVERIFY(moved.isEmpty());
    slider.setValue(initialValue);
    for (int step = 0; step < 2; ++step) {
        const auto from = step == 0 ? press : release;
        const auto to = step == 0 ? release : release + (release - press) / 2;
        const auto releaseInput = [&] {
            if (touch) gesture.release(0, to).commit();
            else QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, to);
        };
        const auto cleanup = qScopeGuard([&] {
            if (slider.isPressed()) releaseInput();
        });
        const auto oldValue = slider.value();
        const auto previousMoves = moved.count();
        const auto previousChanges = changed.count();
        if (touch) {
            gesture.press(0, from).commit();
            QCOMPARE(slider.value(), oldValue);
            gesture.move(0, to).commit();
        } else {
            QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, from);
            QCOMPARE(slider.value(), oldValue);
            QTest::mouseMove(&window, to);
        }
        QTRY_VERIFY2(moved.count() > previousMoves, "Dragging the slider must preview the change");
        QCOMPARE(changed.count(), previousChanges);
        const auto preview = slider.sliderPosition();
        QVERIFY(preview > oldValue);
        QCOMPARE(moved.last().first().toDouble(), preview);
        releaseInput();
        QCOMPARE(slider.value(), preview);
        QCOMPARE(changed.count(), previousChanges + 1);
        QCOMPARE(changed.last().first().toDouble(), preview);
    }
    const auto completedMoves = moved.count();
    const auto changesBeforeExternal = changed.count();
    slider.setValue(externalValue);
    QCOMPARE(slider.value(), externalValue);
    QCOMPARE(changed.count(), changesBeforeExternal + 1);
    QCOMPARE(changed.last().first().toDouble(), externalValue);
    QCOMPARE(moved.count(), completedMoves);

    slider.setValue(initialValue);
    const auto changesBeforeCancel = changed.count();
    QSignalSpy cancelled(&slider, &MixerSliderItem::previewCancelled);
    if (touch) {
        gesture.press(0, press).commit();
        gesture.move(0, release).commit();
    } else {
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(&window, release);
    }
    QTRY_VERIFY(slider.sliderPosition() > initialValue);
    if (touch) {
        QTouchEvent interrupted(QEvent::TouchCancel, touchDevice);
        QApplication::sendEvent(&window, &interrupted);
        gesture.release(0, release).commit();
    } else {
        QTest::keyClick(&window, Qt::Key_Escape);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
    }
    QCOMPARE(cancelled.count(), 1);
    QCOMPARE(slider.sliderPosition(), initialValue);
    QCOMPARE(slider.value(), initialValue);
    QCOMPARE(changed.count(), changesBeforeCancel);
    if (touch) {
        const auto increment = vertical ? QPoint(0, -4) : QPoint(6, 0);
        for (int i = 0; i < 2; ++i) {
            const auto previous = slider.value();
            const auto from = press + i * increment;
            const auto to = from + increment;
            gesture.press(0, from).commit();
            gesture.move(0, to).commit();
            QTRY_VERIFY(slider.sliderPosition() > previous);
            gesture.release(0, to).commit();
            QVERIFY(slider.value() > previous);
        }
    }
}

void GuiComponentTests::overlayScrollMenuNavigatesTheAttachedArea_data() {
    QTest::addColumn<bool>("horizontal");
    QTest::newRow("horizontal") << true;
    QTest::newRow("vertical") << false;
}

void GuiComponentTests::overlayScrollMenuNavigatesTheAttachedArea() {
    QFETCH(bool, horizontal);
    const auto originalCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(originalCursor); });
    QAbstractScrollArea area;
    area.resize(420, 420);
    auto *source = horizontal ? area.horizontalScrollBar() : area.verticalScrollBar();
    source->setRange(10, 1010);
    source->setPageStep(100);
    source->setSingleStep(5);
    auto *bar = OverlayScrollBar::install(&area, horizontal ? Qt::Horizontal : Qt::Vertical);
    auto *style = QStyleFactory::create("Fusion");
    QVERIFY(style);
    style->setParent(bar);
    bar->setStyle(style);
    bar->setAnimationEnabled(false);
    source->setValue(510);
    area.show();
    area.activateWindow();
    QTRY_VERIFY(bar->isVisible());
    QCOMPARE(bar->value(), source->value());
    const auto choose = [&](const QString &label) {
        bool used = false;
        QTimer select;
        select.setInterval(10);
        connect(&select, &QTimer::timeout, bar, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu)
                return;
            select.stop();
            const auto close = qScopeGuard([&] { menu->close(); });
            if (label.isEmpty()) {
                QTest::keyClick(menu, Qt::Key_Escape);
            } else {
                QAction *choice = nullptr;
                for (auto *action : menu->actions()) {
                    if (action->text() == label)
                        choice = action;
                }
                QVERIFY(choice && choice->isEnabled());
                QVERIFY(menu->windowHandle());
                const auto position = menu->actionGeometry(choice).center();
                QTest::mouseMove(menu->windowHandle(), position);
                QTRY_COMPARE(menu->activeAction(), choice);
                QSignalSpy activated(choice, &QAction::triggered);
                QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, position);
                QTRY_COMPARE(activated.size(), 1);
            }
            used = true;
        });
        const auto position = bar->rect().center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, bar->mapToGlobal(position));
        select.start();
        QApplication::sendEvent(bar, &event);
        QVERIFY(used);
        QVERIFY(event.isAccepted());
        QCOMPARE(bar->value(), source->value());
    };
    choose({});
    QCOMPARE(source->value(), 510);
    choose(OverlayScrollBar::tr(horizontal ? "Right edge" : "Bottom"));
    QCOMPARE(source->value(), 1010);
    choose(OverlayScrollBar::tr(horizontal ? "Page left" : "Page up"));
    QCOMPARE(source->value(), 910);
    choose(OverlayScrollBar::tr(horizontal ? "Scroll left" : "Scroll up"));
    QCOMPARE(source->value(), 905);
    choose(OverlayScrollBar::tr("Scroll here"));
    QVERIFY(source->value() > 400 && source->value() < 650);
}
