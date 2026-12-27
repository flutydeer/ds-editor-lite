#include "tst_application_gui.h"
#include "../TestSupport/QuickItems.h"
#include "TransportInput.h"
#include "../TestSupport/MainWindowFixture.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/MainWindow.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/TempoComboBox.h"
#include "UI/Views/MainTitleBar/TempoPopup.h"
#include "UI/Views/MainTitleBar/TimeComboBox.h"
#include "UI/Views/MainTitleBar/TimecodePopup.h"
#include "UI/Views/MainTitleBar/TimeSignatureComboBox.h"
#include "UI/Views/Common/TimeSignaturePopup.h"

#include <lite/History/HistoryManager.h>
#include <lite/MusicBase/MusicTimeConverter.h>
#include <lite/MusicBase/Tempo.h>
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QApplication>
#include <QClipboard>
#include <QLocale>
#include <QAccessible>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QSignalSpy>
#include <QStyleHints>
#include <QtTest/QTest>

namespace {
    struct TransportSurface {
        QQuickWindow window;
        MainTitleBar title{nullptr, &window, {.mainMenu = false}};
        PlaybackView &controls = *title.playbackView();

        void show() {
            window.resize(720, title.height());
            title.attachQuickPresentation(window.contentItem());
            window.show();
            window.requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(&window));
        }
    };
}

void ApplicationGuiTests::playbackTextInputsValidateCommitAndCancel() {
    auto &runtime = *context->m_coreRuntime;
    playbackController->setPosition(0);
    TransportSurface surface;
    surface.show();
    auto &controls = surface.controls;
    auto *tempo = controls.findChild<TempoComboBox *>();
    auto *signature = controls.findChild<TimeSignatureComboBox *>();
    auto *position = controls.findChild<TimeComboBox *>("elTime");
    QVERIFY(tempo && signature && position);
    historyManager->reset();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto before = runtime.documentVersion();
    const auto draft = [&](PopupInlineEditLabel *label, const QString &value) {
        TransportInput::click(label, Qt::LeftButton, true);
        auto *input = TransportInput::editor(label);
        QVERIFY(input);
        QTRY_VERIFY(input->hasActiveFocus());
        auto *host = TransportInput::host(label);
        QApplication::clipboard()->setText(value);
        QTest::keySequence(host, QKeySequence::SelectAll);
        QTest::keySequence(host, QKeySequence::Paste);
    };
    const auto enter = [&](PopupInlineEditLabel *label, const QString &value,
                           Qt::Key finish = Qt::Key_Return) {
        draft(label, value);
        if (!QTest::currentTestFailed())
            QTest::keyClick(TransportInput::host(label), finish);
    };
    enter(tempo, QLocale().toString(132.5));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), 132.5);
    QCOMPARE(tempo->text(), Tempo::formatValue(132.5));
    QVERIFY(!tempo->editing());
    QCOMPARE(surface.window.activeFocusItem(), TransportInput::readout(tempo));
    const auto tempoEdit = runtime.documentVersion();
    enter(tempo, QStringLiteral("-1"));
    enter(tempo, QStringLiteral("160"), Qt::Key_Escape);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), tempoEdit);
    QCOMPARE(tempo->text(), Tempo::formatValue(132.5));

    const auto editedSignature = QStringLiteral("%L1/%L2").arg(7).arg(8);
    enter(signature, editedSignature);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(context->m_appModel->timeline().timeSignatureAt(0).numerator, 7);
    QCOMPARE(context->m_appModel->timeline().timeSignatureAt(0).denominator, 8);
    QCOMPARE(signature->text(), editedSignature);
    const auto signatureEdit = runtime.documentVersion();
    enter(signature, QStringLiteral("7/3"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), signatureEdit);
    QCOMPARE(signature->text(), editedSignature);
    QCOMPARE(signatureEdit.revision, before.revision + 2);

    const auto destination = context->m_appModel->timeline().getBarBeatTickTime(1920);
    enter(position, destination);
    if (QTest::currentTestFailed())
        return;
    // The audio transport snaps the requested position to a sample boundary.
    QVERIFY(qAbs(playbackController->position() - 1920.0) < 1.0);
    QCOMPARE(position->text(), destination);
    QCOMPARE(runtime.documentVersion(), signatureEdit);
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());

    playbackController->setPosition(0);
    const auto hideTempo = QLocale().toString(144.0);
    const auto beforeHide = runtime.documentVersion();
    draft(tempo, hideTempo);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), beforeHide);
    surface.window.hide();
    QTRY_VERIFY(!tempo->editing());
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), 144.0);
    QCOMPARE(runtime.documentVersion().revision, beforeHide.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::transportHoverArrowsOpenPopupsImmediately() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *fixture.window;
    auto *tempo = window.findChild<TempoComboBox *>();
    auto *meter = window.findChild<TimeSignatureComboBox *>();
    auto *time = window.findChild<TimeComboBox *>();
    QVERIFY(tempo && meter && time);
    const auto initialPosition = playbackController->position();
    TransportInput::click(tempo, Qt::LeftButton);
    QVERIFY(!QTest::qWaitFor([&] { return tempo->popupOpen(); },
                             QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100));
    QVERIFY(!tempo->editing());

    for (auto *control : QList<PopupInlineEditLabel *>{time, tempo, meter}) {
        auto *field = TransportInput::readout(control);
        QVERIFY(field);
        const auto initialRect = field->mapRectToScene(field->boundingRect());
        const auto anchor = field->mapToGlobal(QPointF(0, field->height())).toPoint();
        TransportInput::expand(control);
        if (QTest::currentTestFailed())
            return;
        auto *popup = control->findChild<TransportPopupWindow *>();
        QTRY_VERIFY(popup && popup->isExposed());
        QCOMPARE(field->mapRectToScene(field->boundingRect()), initialRect);
        const auto available = popup->screen()->availableGeometry();
        if (anchor.y() >= available.top() && anchor.y() + popup->height() <= available.bottom() + 1)
            QVERIFY(qAbs(popup->y() - anchor.y()) <= 1);
        if (anchor.x() >= available.left() && anchor.x() + popup->width() <= available.right() + 1)
            QVERIFY(qAbs(popup->x() - anchor.x()) <= 1);
        QVERIFY(!control->editing());
        QCOMPARE(playbackController->position(), initialPosition);
        auto *arrow = field->findChild<QQuickItem *>(QStringLiteral("transportExpand"));
        QVERIFY(arrow);
        TestSupport::hoverPopupControl(field);
        QVERIFY(control->popupOpen());
        QVERIFY(!arrow->isVisible());
        if (control == tempo) {
            auto *neighbor = TransportInput::readout(meter);
            QVERIFY(neighbor);
            auto *otherArrow = neighbor->findChild<QQuickItem *>(QStringLiteral("transportExpand"));
            QVERIFY(otherArrow);
            TestSupport::hoverPopupControl(neighbor);
            QVERIFY(control->popupOpen());
            QVERIFY(!otherArrow->isVisible());
            TestSupport::hoverPopupControl(field);
            TransportInput::click(control, Qt::LeftButton);
            QTRY_VERIFY(!control->popupOpen());
            TestSupport::hoverPopupControl(neighbor);
            QTRY_VERIFY(otherArrow->isVisible());
            TransportInput::expand(control);
            if (QTest::currentTestFailed())
                return;
            QTRY_VERIFY(popup->isExposed());
            QVERIFY(!arrow->isVisible());
        }
        QTest::keyClick(popup, Qt::Key_Escape);
        QTRY_VERIFY(!control->popupOpen());
        const auto below = TestSupport::quickCenter(arrow) + QPoint(0, 40);
        TestSupport::hoverWindowAtGlobal(window, window.mapToGlobal(below));
        QVERIFY(TransportInput::waitForHoverFrame(window));
        QTRY_VERIFY(!arrow->isVisible());
        TestSupport::hoverPopupControl(arrow);
        QVERIFY(!arrow->isVisible());
    }
}

void ApplicationGuiTests::transportReadoutsSupportKeyboardAndTouch() {
    TransportSurface surface;
    surface.show();
    if (QTest::currentTestFailed())
        return;
    auto *time = surface.controls.findChild<TimeComboBox *>();
    auto *tempo = surface.controls.findChild<TempoComboBox *>();
    QVERIFY(time && tempo);
    auto *field = TransportInput::readout(time);
    auto *popup = time->findChild<TimecodePopup *>();
    QVERIFY(field && popup);
    field->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(field->hasActiveFocus());
    QTest::keyClick(&surface.window, Qt::Key_Down, Qt::AltModifier);
    QTRY_VERIFY(popup->isExposed());
    QTest::keyClick(popup, Qt::Key_Escape);
    QTRY_VERIFY(!time->popupOpen());

    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&surface.window, device, false);
    const auto tap = [&](QQuickItem *item) {
        const auto center = TestSupport::quickCenter(item);
        touch.press(0, center).commit();
        touch.release(0, center).commit();
    };
    tap(field);
    QTRY_VERIFY(popup->isExposed());
    QTest::keyClick(popup, Qt::Key_Escape);
    QTRY_VERIFY(!time->popupOpen());
    auto *tempoField = TransportInput::readout(tempo);
    QVERIFY(tempoField);
    tap(tempoField);
    tap(tempoField);
    QTRY_VERIFY(tempo->editing());
    QVERIFY(!tempo->popupOpen());
    QTest::keyClick(&surface.window, Qt::Key_Escape);
    QTRY_VERIFY(!tempo->editing());
}

void ApplicationGuiTests::playbackPopupsEditTheMarkerChosenWhenTheyOpen() {
    DocumentWindowManager projects(*context);
    auto &first = projects.createDocument();
    auto &second = projects.createDocument();
    auto &runtime = *first.context->m_coreRuntime;
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, 120));
    QVERIFY(runtime.timeline().setTempo(commandContext(), 1920, 90));
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 2, 3, 4));
    playbackController->setPosition(0);
    auto &otherRuntime = *second.context->m_coreRuntime;
    {
        const SingletonRegistry::Scope scope(second.context->services());
        QVERIFY(
            otherRuntime.timeline().setTempo({.expected = otherRuntime.documentVersion()}, 0, 72));
        second.context->m_playbackController->setPosition(0);
    }
    const auto otherVersion = otherRuntime.documentVersion();
    projects.activate(first);
    QVERIFY(QTest::qWaitForWindowActive(first.window.get()));
    // The virtual desktop can be narrower than the title bar at high DPI.
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        first.window->resize(first.window->size().expandedTo(first.window->minimumSizeHint()));
    second.window->setGeometry(first.window->geometry());
    auto *tempo = first.window->findChild<TempoComboBox *>();
    auto *signature = first.window->findChild<TimeSignatureComboBox *>();
    QVERIFY(tempo && signature);
    auto *tempoPopup = tempo->findChild<TempoPopup *>();
    auto *signaturePopup = signature->findChild<TimeSignaturePopup *>();
    QVERIFY(tempoPopup && signaturePopup);
    const auto closePopups = qScopeGuard([&] {
        tempoPopup->close();
        signaturePopup->close();
    });
    historyManager->reset();
    const auto before = runtime.documentVersion();

    TransportInput::click(signature, Qt::LeftButton);
    TransportInput::expand(tempo);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(tempoPopup->isExposed());
    QVERIFY(!signaturePopup->isVisible());
    auto *spin = tempoPopup->rootObject()->findChild<QQuickItem *>(QStringLiteral("spinTempo"));
    QVERIFY(spin);
    QCOMPARE(QLocale().toDouble(spin->property("text").toString()), 120.0);
    playbackController->setPosition(1920);
    QCOMPARE(tempo->text(), Tempo::formatValue(90));
    QTest::mouseClick(tempoPopup, Qt::LeftButton, {},
                      spin->mapToScene(QPointF(12, spin->height() / 2)).toPoint());
    QTRY_VERIFY(spin->hasActiveFocus());
    auto *keyWindow = QGuiApplication::focusWindow();
    QVERIFY(keyWindow);
    if (QGuiApplication::platformName() == QStringLiteral("windows"))
        QCOMPARE(keyWindow, first.window.get());
    QTest::keySequence(keyWindow, QKeySequence::SelectAll);
    for (const char key : QByteArray("100+50"))
        QTest::keyClick(keyWindow, key);
    QTest::keyClick(keyWindow, Qt::Key_Return);
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), 150.0);
    QCOMPARE(context->m_appModel->timeline().tempoAt(1920), 90.0);
    QCOMPARE(tempo->text(), Tempo::formatValue(90));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QTest::keyClick(tempoPopup, Qt::Key_Escape);
    QTRY_VERIFY(!tempoPopup->isVisible());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), 120.0);
    QCOMPARE(tempo->text(), Tempo::formatValue(90));

    playbackController->setPosition(0);
    TransportInput::click(signature, Qt::RightButton);
    QTRY_VERIFY(signaturePopup->isExposed());
    auto *denominator =
        signaturePopup->rootObject()->findChild<QQuickItem *>(QStringLiteral("cbDenominator"));
    QVERIFY(denominator);
    auto *choices = denominator->property("popup").value<QObject *>();
    QVERIFY(choices);
    const auto position = denominator->mapToScene(denominator->boundingRect().center()).toPoint();
    QTest::mouseClick(signaturePopup, Qt::LeftButton, {}, position);
    QTRY_VERIFY(choices->property("opened").toBool());
    QTest::keyClick(signaturePopup, Qt::Key_Escape);
    QTRY_VERIFY(!choices->property("visible").toBool());
    QVERIFY(signaturePopup->isVisible());
    QTest::mouseClick(signaturePopup, Qt::LeftButton, {}, position);
    QTRY_VERIFY(choices->property("opened").toBool());
    auto *list = choices->property("contentItem").value<QQuickItem *>();
    QVERIFY(list);
    QQuickItem *sixteenth = nullptr;
    QTRY_VERIFY((sixteenth = TestSupport::findQuickItem(list, [](QQuickItem *item) {
        return item->property("text").toString() == QStringLiteral("16");
    })));
    TestSupport::clickPopupControl(sixteenth);
    QTRY_COMPARE(context->m_appModel->timeline().timeSignatureAt(0).denominator, 16);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(context->m_appModel->timeline().timeSignatureAt(0).denominator, 4);
    QVERIFY(signaturePopup->isVisible());
    auto *preset =
        signaturePopup->rootObject()->findChild<QQuickItem *>(QStringLiteral("preset6_8"));
    QVERIFY(preset);
    QCOMPARE(preset->property("text").toString(), QStringLiteral("%L1/%L2").arg(6).arg(8));
    playbackController->setPosition(3840);
    const auto currentSignature = QStringLiteral("%L1/%L2").arg(3).arg(4);
    QCOMPARE(signature->text(), currentSignature);
    QTest::mouseClick(signaturePopup, Qt::LeftButton, {},
                      preset->mapToScene(preset->boundingRect().center()).toPoint());
    const auto edited = context->m_appModel->timeline().timeSignatureAt(0);
    QCOMPARE(edited.numerator, 6);
    QCOMPARE(edited.denominator, 8);
    const auto untouched = context->m_appModel->timeline().timeSignatureAt(2);
    QCOMPARE(untouched.numerator, 3);
    QCOMPARE(untouched.denominator, 4);
    QCOMPARE(signature->text(), currentSignature);
    QTest::keyClick(signaturePopup, Qt::Key_Escape);
    QTRY_VERIFY(!signaturePopup->isVisible());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(context->m_appModel->timeline().timeSignatureAt(0).numerator, 4);
    QVERIFY(!historyManager->canUndo());

    playbackController->setPosition(0);
    TransportInput::click(tempo, Qt::LeftButton, true);
    auto *input = TransportInput::editor(tempo);
    QVERIFY(input);
    QTRY_VERIFY(input->hasActiveFocus());
    auto *tempoHost = TransportInput::host(tempo);
    QTest::keySequence(tempoHost, QKeySequence::SelectAll);
    for (const char digit : QByteArray("135"))
        QTest::keyClick(tempoHost, digit);
    playbackController->setPosition(1920);
    QCOMPARE(input->property("text").toString(), QStringLiteral("135"));

    projects.activate(second);
    QVERIFY(QTest::qWaitForWindowActive(second.window.get()));
    auto *otherPosition = second.window->findChild<TimeComboBox *>();
    QVERIFY(otherPosition);
    TransportInput::click(otherPosition, Qt::RightButton);
    auto *otherPopup = otherPosition->findChild<TimecodePopup *>();
    QTRY_VERIFY(otherPopup && otherPopup->isExposed());
    const auto closeOther = qScopeGuard([&] { otherPopup->close(); });
    QTRY_COMPARE(context->m_appModel->timeline().tempoAt(0), 135.0);
    QCOMPARE(context->m_appModel->timeline().tempoAt(1920), 90.0);
    QCOMPARE(second.context->m_appModel->timeline().tempoAt(0), 72.0);

    auto *elapsed = otherPopup->rootObject()->findChild<QQuickItem *>(QStringLiteral("edPositionTime"));
    QVERIFY(elapsed);
    QTest::mouseClick(otherPopup, Qt::LeftButton, {}, TestSupport::quickCenter(elapsed));
    QTRY_VERIFY(elapsed->hasActiveFocus());
    QApplication::clipboard()->setText(QStringLiteral("00:01.000"));
    QTest::keySequence(otherPopup, QKeySequence::SelectAll);
    QTest::keySequence(otherPopup, QKeySequence::Paste);
    QTest::keyClick(otherPopup, Qt::Key_Return);
    QTRY_VERIFY(qAbs(second.context->m_playbackController->position() - 576.0) < 1.0);
    QVERIFY(qAbs(playbackController->position() - 1920.0) < 1.0);
    QCOMPARE(otherRuntime.documentVersion(), otherVersion);
}

void ApplicationGuiTests::timePopupEditsPositionAndDisplayFormat() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, 120));
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 0, 4, 4));
    playbackController->setPosition(0);

    auto *appearance = appOptions->appearance();
    const auto originalFormat = appearance->timecodeFormat;
    const auto restoreOptions = qScopeGuard([&] {
        appearance->timecodeFormat = originalFormat;
        appOptions->saveAndNotify(AppOptionsGlobal::Appearance);
    });
    appearance->timecodeFormat = AppearanceOption::TimecodeFormat::BarBeatTick;
    appOptions->notifyOptionsChanged(AppOptionsGlobal::Appearance);

    TransportSurface surface;
    surface.show();
    auto &controls = surface.controls;
    auto *combo = controls.findChild<TimeComboBox *>(QStringLiteral("elTime"));
    QVERIFY(combo);
    const auto &timeline = context->m_appModel->timeline();
    QCOMPARE(combo->text(), timeline.getBarBeatTickTime(0));

    auto *popup = combo->findChild<TimecodePopup *>();
    QVERIFY(popup);
    const auto closePopup = qScopeGuard([&] { popup->close(); });

    historyManager->reset();
    const auto document = runtime.documentVersion();

    // Both fields describe the same playhead.
    TransportInput::click(combo, Qt::RightButton);
    QTRY_VERIFY(popup->isVisible() && popup->isExposed());
    auto *form = popup->rootObject();
    QVERIFY(form);
    auto *barBeatEditor = form->findChild<QQuickItem *>(QStringLiteral("edPosition"));
    auto *minSecEditor = form->findChild<QQuickItem *>(QStringLiteral("edPositionTime"));
    auto *formatBar = form->findChild<QQuickItem *>(QStringLiteral("formatBar"));
    QVERIFY(barBeatEditor && minSecEditor && formatBar);
    const auto click = [popup](const QQuickItem *item) {
        QTest::mouseClick(popup, Qt::LeftButton, {},
                          item->mapToScene(item->boundingRect().center()).toPoint());
    };
    const auto type = [&](QQuickItem *field, const QString &value) {
        click(field);
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keySequence(popup, QKeySequence::SelectAll);
        QApplication::clipboard()->setText(value);
        QTest::keySequence(popup, QKeySequence::Paste);
    };
    QCOMPARE(barBeatEditor->property("text").toString(), QStringLiteral("001:01:000"));
    QCOMPARE(minSecEditor->property("text").toString(), QStringLiteral("00:00.000"));

    // The seconds field moves the playhead to that instant: 1 s at 120 BPM
    // is two quarter notes, i.e. tick 960.
    type(minSecEditor, QStringLiteral("00:01.000"));
    QTest::keyClick(popup, Qt::Key_Return);
    QTRY_VERIFY(qAbs(playbackController->position() - 960.0) < 1.0);
    QCOMPARE(minSecEditor->property("text").toString(), QStringLiteral("00:01.000"));
    QCOMPARE(barBeatEditor->property("text").toString(), QStringLiteral("001:03:000"));
    QCOMPARE(combo->text(), QStringLiteral("001:03:000"));

    // Unparseable input reverts to the current position instead of jumping.
    type(barBeatEditor, QStringLiteral("nope"));
    QTest::keyClick(popup, Qt::Key_Return);
    QCOMPARE(barBeatEditor->property("text").toString(), QStringLiteral("001:03:000"));
    QVERIFY(qAbs(playbackController->position() - 960.0) < 1.0);

    type(barBeatEditor, QStringLiteral("002:01:000"));
    playbackController->setPosition(240);
    QCOMPARE(barBeatEditor->property("text").toString(), QStringLiteral("002:01:000"));
    QTRY_COMPARE(minSecEditor->property("text").toString(), QStringLiteral("00:00.250"));
    click(minSecEditor);
    QTRY_VERIFY(qAbs(playbackController->position() - 1920) < 1.0 &&
                minSecEditor->property("text").toString() == QStringLiteral("00:02.000"));
    QCOMPARE(barBeatEditor->property("text").toString(), QStringLiteral("002:01:000"));

    // Switching the readout reformats the transport field and persists.
    QQuickItem *timeTab = nullptr;
    QVERIFY(QMetaObject::invokeMethod(formatBar, "tabAt", qReturnArg(timeTab), 1));
    QVERIFY(timeTab);
    click(timeTab);
    QCOMPARE(combo->text(), QStringLiteral("00:02.000"));
    QCOMPARE(appearance->timecodeFormat, AppearanceOption::TimecodeFormat::Time);
    QCOMPARE(appearance->value().value(QStringLiteral("timecodeFormat")).toString(),
             QStringLiteral("time"));
    click(minSecEditor);
    QTest::keyClick(popup, Qt::Key_Tab);
    QTRY_VERIFY(timeTab->hasActiveFocus());
    QTest::keyClick(popup, Qt::Key_Right);
    QCOMPARE(combo->text(), QStringLiteral("002:01:000 · 00:02.000"));
    QCOMPARE(appearance->timecodeFormat, AppearanceOption::TimecodeFormat::Both);

    // Position edits never touch the document.
    QCOMPARE(runtime.documentVersion(), document);
    QVERIFY(!historyManager->canUndo());

    // The inline editor accepts the seconds readout on its own, and the
    // combined readout's musical half stays authoritative.
    type(minSecEditor, QStringLiteral("00:09.000"));
    QTest::keyClick(popup, Qt::Key_Escape);
    QTRY_VERIFY(!popup->isVisible());
    QVERIFY(qAbs(playbackController->position() - 1920) < 1.0);
    const auto typeInline = [&](const QString &text) {
        TransportInput::click(combo, Qt::LeftButton, true);
        auto *input = TransportInput::editor(combo);
        QVERIFY(input);
        QTRY_VERIFY(input->hasActiveFocus());
        auto *host = TransportInput::host(combo);
        QTest::keySequence(host, QKeySequence::SelectAll);
        QApplication::clipboard()->setText(text);
        QTest::keySequence(host, QKeySequence::Paste);
        QTest::keyClick(host, Qt::Key_Return);
    };
    typeInline(QStringLiteral("00:03.000"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(qAbs(playbackController->position() - 2880.0) < 1.0);
    typeInline(QStringLiteral("003:01:000"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(qAbs(playbackController->position() - 3840.0) < 1.0);
    QCOMPARE(combo->text(), QStringLiteral("003:01:000 · 00:04.000"));
}

void ApplicationGuiTests::loopControlsCommitAndUndoTheSelectedRange_data() {
    QTest::addColumn<bool>("shortcut");
    QTest::newRow("button") << false;
    QTest::newRow("shortcut") << true;
}

void ApplicationGuiTests::loopControlsCommitAndUndoTheSelectedRange() {
    QFETCH(bool, shortcut);
    auto &runtime = *context->m_coreRuntime;
    TransportSurface surface;
    surface.show();
    auto &controls = surface.controls;
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 0, 4, 4));
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 1, 3, 4));
    QVERIFY(runtime.playback().clearLoop(commandContext()));
    auto *strip = controls.quickTransportItem();
    QVERIFY(strip && strip->window());
    auto *loop = strip->findChild<QQuickItem *>(QStringLiteral("btnLoop"));
    QVERIFY(loop);
    const auto *accessible = QAccessible::queryAccessibleInterface(loop);
    QVERIFY(accessible && accessible->state().checkable && !accessible->state().checked);
    QCOMPARE(accessible->role(), QAccessible::Button);
    QCOMPARE(accessible->text(QAccessible::Name), PlaybackView::tr("Loop"));
    // The third bar starts after one bar of 4/4 and one bar of 3/4.
    QVERIFY(runtime.playback().seek(commandContext(), 3840));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto project = TestSupport::projectSnapshot(*context->m_appModel);
    const auto snapshot = [&] { return runtime.playback().getPlayback(before.documentId); };
    if (shortcut) {
        QTest::keyClick(&surface.window, Qt::Key_L, Qt::AltModifier);
    } else {
        const auto center = TestSupport::quickCenter(loop);
        QTest::mousePress(&surface.window, Qt::LeftButton, {}, center);
        QTest::mouseRelease(&surface.window, Qt::LeftButton, {}, QPoint(2, 2));
        QVERIFY(!accessible->state().checked);
        QTest::mouseClick(&surface.window, Qt::LeftButton, {}, center);
    }
    QVERIFY(accessible->state().checked);
    QVERIFY(snapshot() && snapshot().get().loop.enabled);
    const LoopSettings selected(true, 3360, 1440);
    QCOMPARE(snapshot().get().loop.start, selected.start);
    QCOMPARE(snapshot().get().loop.length, selected.length);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), project);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(snapshot().get().loop, LoopSettings{});
    QVERIFY(!loop->property("checked").toBool());
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(snapshot().get().loop, selected);
    QVERIFY(loop->property("checked").toBool());

    const auto beforeDisable = runtime.documentVersion();
    if (shortcut) {
        QTest::keyClick(&surface.window, Qt::Key_L, Qt::AltModifier);
    } else {
        // Exercise the focused button without the title bar's playback shortcut.
        controls.setPresentationWindow(nullptr);
        loop->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&surface.window, Qt::Key_Space);
    }
    QTRY_VERIFY(snapshot() && !snapshot().get().loop.enabled);
    QCOMPARE(snapshot().get().loop, LoopSettings(false, selected.start, selected.length));
    QVERIFY(!loop->property("checked").toBool());
    QCOMPARE(runtime.documentVersion().revision, beforeDisable.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(snapshot().get().loop, selected);
    QVERIFY(loop->property("checked").toBool());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), project);
}

void ApplicationGuiTests::tapTempoMeasuresASequenceAndResetsAfterInactivity() {
    qint64 nowMs = 0;
    EditTempoDialog editor(0, 120, {}, [&] { return nowMs; });
    editor.show();
    editor.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&editor));
    QVERIFY(editor.formItem());
    auto *marker = editor.findChild<TimelineMarkerEditor *>();
    auto *tap = editor.formItem()->findChild<QQuickItem *>(QStringLiteral("btnTapTempo"));
    QVERIFY(marker && tap);
    const auto press = [&] {
        QTest::mouseClick(&editor, Qt::LeftButton, {},
                          tap->mapToScene(tap->boundingRect().center()).toPoint());
    };
    QSignalSpy changed(marker, &TimelineMarkerEditor::tempoEdited);
    press();
    QCOMPARE(tap->property("text").toString(), TimelineMarkerEditor::tr("Keep Tapping"));
    QVERIFY(!tap->property("stable").toBool());
    for (int i = 0; i < 16; ++i) {
        nowMs += 500;
        press();
    }
    QVERIFY(tap->property("stable").toBool());
    QCOMPARE(tap->property("progress").toDouble(), 1.0);
    QVERIFY(tap->property("text").toString().endsWith(QStringLiteral(" BPM")));
    QCOMPARE(tap->property("text").toString(), QStringLiteral("%L1 BPM").arg(120));
    press();
    QCOMPARE(tap->property("text").toString(), QStringLiteral("%L1 BPM").arg(120));
    for (int i = 0; i < 32; ++i) {
        nowMs += 250;
        press();
    }
    QCOMPARE(tap->property("text").toString(), QStringLiteral("%L1 BPM").arg(240));
    QVERIFY(tap->property("stable").toBool());
    QCOMPARE(editor.tempo(), 120.0);
    QVERIFY(changed.isEmpty());

    nowMs += 3100;
    press();
    QCOMPARE(tap->property("text").toString(), TimelineMarkerEditor::tr("Keep Tapping"));
    QVERIFY(!tap->property("stable").toBool());
    QCOMPARE(tap->property("progress").toDouble(), 0.0);
    nowMs += 500;
    press();
    QVERIFY(tap->property("progress").toDouble() > 0);
    QVERIFY(!tap->property("stable").toBool());
    marker->resetTapTempo();
    QCOMPARE(tap->property("text").toString(), TimelineMarkerEditor::tr("Tap Tempo"));
    QCOMPARE(tap->property("progress").toDouble(), 0.0);
    QCOMPARE(editor.tempo(), 120.0);
    QVERIFY(changed.isEmpty());

    auto *tempo = editor.formItem()->findChild<QQuickItem *>(QStringLiteral("spinTempo"));
    QVERIFY(tempo);
    TestSupport::clickTextEditAction(
        *tempo, QCoreApplication::translate("SVS::ExpressionSpinBox", "Step Up"));
    QCOMPARE(editor.tempo(), 121.0);
    QCOMPARE(QLocale().toDouble(tempo->property("text").toString()), 121.0);
    TestSupport::clickTextEditAction(
        *tempo, QCoreApplication::translate("SVS::ExpressionSpinBox", "Step Down"));
    QCOMPARE(editor.tempo(), 120.0);
}
