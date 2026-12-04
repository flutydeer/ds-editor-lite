#include "tst_application_gui.h"
#include "TransportInput.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/MainWindow.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "UI/Utils/QuickIconProvider.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include "UI/Views/Common/TempoEditWidget.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/TempoComboBox.h"
#include "UI/Views/MainTitleBar/TempoPopupWidget.h"
#include "UI/Views/MainTitleBar/TimeComboBox.h"
#include "UI/Views/MainTitleBar/TimePopupWidget.h"
#include "UI/Views/MainTitleBar/TimeSignatureComboBox.h"
#include "UI/Views/Common/TimeSignaturePopupWidget.h"

#include <lite/History/HistoryManager.h>
#include <lite/MusicBase/MusicTimeConverter.h>
#include <lite/MusicBase/Tempo.h>
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QApplication>
#include <QClipboard>
#include <QLineEdit>
#include <QLocale>
#include <QAccessible>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QPushButton>
#include <QScopeGuard>
#include <QStyleHints>
#include <QSignalSpy>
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
    const auto enter = [&](PopupInlineEditLabel *label, const QString &value,
                           Qt::Key finish = Qt::Key_Return) {
        TransportInput::click(label, Qt::LeftButton, true);
        auto *input = TransportInput::editor(label);
        QVERIFY(input);
        QTRY_VERIFY(input->hasActiveFocus());
        auto *host = TransportInput::host(label);
        QApplication::clipboard()->setText(value);
        QTest::keySequence(host, QKeySequence::SelectAll);
        QTest::keySequence(host, QKeySequence::Paste);
        QTest::keyClick(host, finish);
    };
    enter(tempo, QLocale().toString(132.5));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), 132.5);
    QCOMPARE(tempo->text(), Tempo::formatValue(132.5));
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
}

void ApplicationGuiTests::transportEditsStayWithTheirProjectAndMarker() {
    DocumentWindowManager projects(*context);
    auto &first = projects.createDocument();
    auto &second = projects.createDocument();
    auto &runtime = *first.context->m_coreRuntime;
    {
        const SingletonRegistry::Scope scope(first.context->services());
        QVERIFY(runtime.timeline().setTempo({.expected = runtime.documentVersion()}, 0, 120));
        QVERIFY(runtime.timeline().setTempo({.expected = runtime.documentVersion()}, 1920, 90));
        first.context->m_playbackController->setPosition(0);
    }
    auto &otherRuntime = *second.context->m_coreRuntime;
    {
        const SingletonRegistry::Scope scope(second.context->services());
        QVERIFY(
            otherRuntime.timeline().setTempo({.expected = otherRuntime.documentVersion()}, 0, 72));
        second.context->m_playbackController->setPosition(0);
    }
    const auto otherVersion = otherRuntime.documentVersion();
    first.window->requestActivate();
    QTRY_VERIFY(QGuiApplication::focusWindow() == first.window.get());
    auto *tempo = first.window->findChild<TempoComboBox *>();
    auto *other = second.window->findChild<TimeComboBox *>();
    QVERIFY(tempo && other);
    TransportInput::click(tempo, Qt::LeftButton, true);
    auto *input = TransportInput::editor(tempo);
    QVERIFY(input);
    QTRY_VERIFY(input->hasActiveFocus());
    QTest::keySequence(TransportInput::host(tempo), QKeySequence::SelectAll);
    QTest::keyClick(TransportInput::host(tempo), Qt::Key_9);
    QTest::keyClick(TransportInput::host(tempo), Qt::Key_0);
    {
        const SingletonRegistry::Scope scope(first.context->services());
        first.context->m_playbackController->setPosition(1920);
    }
    QCOMPARE(input->property("text").toString(), QStringLiteral("90"));
    second.window->setGeometry(first.window->geometry());
    second.window->requestActivate();
    QTRY_VERIFY(QGuiApplication::focusWindow() == second.window.get());
    auto *otherTempo = second.window->findChild<TempoComboBox *>();
    QVERIFY(otherTempo);
    TransportInput::click(otherTempo, Qt::RightButton);
    auto *tempoPopup = otherTempo->findChild<TempoPopupWidget *>();
    QTRY_VERIFY(tempoPopup && tempoPopup->isExposed());
    QTRY_COMPARE(first.context->m_appModel->timeline().tempoAt(0), 90.0);
    QCOMPARE(first.context->m_appModel->timeline().tempoAt(1920), 90.0);
    QCOMPARE(second.context->m_appModel->timeline().tempoAt(0), 72.0);

    tempoPopup->close();
    second.window->requestActivate();
    QTRY_VERIFY(QGuiApplication::focusWindow() == second.window.get());
    TransportInput::click(other, Qt::RightButton);
    auto *popup = other->findChild<TimePopupWidget *>();
    QTRY_VERIFY(popup && popup->isExposed());
    auto *elapsed = popup->rootObject()->findChild<QQuickItem *>(QStringLiteral("edPositionTime"));
    QVERIFY(elapsed);
    QTest::mouseClick(popup, Qt::LeftButton, {},
                      elapsed->mapToScene(elapsed->boundingRect().center()).toPoint());
    QTRY_VERIFY(elapsed->hasActiveFocus());
    QTest::keySequence(popup, QKeySequence::SelectAll);
    QCOMPARE(elapsed->property("selectedText").toString(), QStringLiteral("00:00.000"));
    QApplication::clipboard()->setText(QStringLiteral("00:01.000"));
    QTest::keySequence(popup, QKeySequence::Paste);
    QCOMPARE(elapsed->property("text").toString(), QStringLiteral("00:01.000"));
    QSignalSpy submitted(other, &TimeComboBox::positionSubmitted);
    QTest::keyClick(popup, Qt::Key_Return);
    QCOMPARE(submitted.size(), 1);
    QCOMPARE(submitted.first().first().toInt(), 576);
    QTRY_COMPARE(qRound(second.context->m_playbackController->position()), 576);
    QVERIFY(qAbs(first.context->m_playbackController->position() - 1920) < 1.0);
    QCOMPARE(otherRuntime.documentVersion(), otherVersion);
    popup->close();
}

void ApplicationGuiTests::playbackPopupsEditTheMarkerChosenWhenTheyOpen() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, 120));
    QVERIFY(runtime.timeline().setTempo(commandContext(), 1920, 90));
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 2, 3, 4));
    playbackController->setPosition(0);
    TransportSurface surface;
    surface.show();
    auto &controls = surface.controls;
    auto *tempo = controls.findChild<TempoComboBox *>();
    auto *signature = controls.findChild<TimeSignatureComboBox *>();
    QVERIFY(tempo && signature);
    auto *tempoPopup = tempo->findChild<TempoPopupWidget *>();
    auto *signaturePopup = signature->findChild<TimeSignaturePopupWidget *>();
    QVERIFY(tempoPopup && signaturePopup);
    const auto closePopups = qScopeGuard([&] {
        tempoPopup->close();
        signaturePopup->close();
    });
    historyManager->reset();
    const auto before = runtime.documentVersion();

    TransportInput::click(tempo, Qt::LeftButton);
    QTRY_VERIFY(tempoPopup->isVisible());
    QTRY_VERIFY(tempoPopup->isExposed());
    auto *spin = tempoPopup->rootObject()->findChild<QQuickItem *>(QStringLiteral("spinTempo"));
    QVERIFY(spin);
    QCOMPARE(QLocale().toDouble(spin->property("text").toString()), 120.0);
    playbackController->setPosition(1920);
    QCOMPARE(tempo->text(), Tempo::formatValue(90));
    QTest::mouseClick(tempoPopup, Qt::LeftButton, {},
                      spin->mapToScene(QPointF(12, spin->height() / 2)).toPoint());
    QTRY_VERIFY(spin->hasActiveFocus());
    QTest::keySequence(tempoPopup, QKeySequence::SelectAll);
    for (const char key : QByteArray("100+50"))
        QTest::keyClick(tempoPopup, key);
    QTest::keyClick(tempoPopup, Qt::Key_Return);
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
    QTRY_VERIFY(signaturePopup->isVisible());
    QTRY_VERIFY(signaturePopup->isExposed());
    auto *denominator =
        signaturePopup->rootObject()->findChild<QQuickItem *>(QStringLiteral("cbDenominator"));
    QVERIFY(denominator);
    auto *choices = denominator->findChild<QObject *>(QStringLiteral("denominatorMenu"));
    QVERIFY(choices);
    const auto position = denominator->mapToScene(denominator->boundingRect().center()).toPoint();
    QTest::mouseClick(signaturePopup, Qt::LeftButton, {}, position);
    QTRY_VERIFY(choices->property("opened").toBool());
    QTest::keyClick(signaturePopup, Qt::Key_Escape);
    QTRY_VERIFY(!choices->property("visible").toBool());
    QVERIFY(signaturePopup->isVisible());
    QTest::mouseClick(signaturePopup, Qt::LeftButton, {}, position);
    QTRY_VERIFY(choices->property("opened").toBool());
    QQuickItem *sixteenth = nullptr;
    QVERIFY(QMetaObject::invokeMethod(choices, "itemAt", Q_RETURN_ARG(QQuickItem *, sixteenth),
                                      Q_ARG(int, 4)));
    QVERIFY(sixteenth && sixteenth->window());
    QTest::mouseClick(sixteenth->window(), Qt::LeftButton, {},
                      sixteenth->mapToScene(sixteenth->boundingRect().center()).toPoint());
    QTRY_COMPARE(context->m_appModel->timeline().timeSignatureAt(0).denominator, 16);
    QTRY_VERIFY(!choices->property("visible").toBool());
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

    auto *popup = combo->findChild<TimePopupWidget *>();
    QVERIFY(popup);
    const auto closePopup = qScopeGuard([&] { popup->close(); });

    historyManager->reset();
    const auto document = runtime.documentVersion();

    // A single click opens the popup; both fields describe the same playhead.
    TransportInput::click(combo, Qt::LeftButton);
    QTRY_VERIFY(popup->isVisible() && popup->isExposed());
    auto *form = popup->rootObject();
    QVERIFY(form);
    auto *barBeatEditor = form->findChild<QQuickItem *>(QStringLiteral("edPosition"));
    auto *minSecEditor = form->findChild<QQuickItem *>(QStringLiteral("edPositionTime"));
    auto *formatBar = form->findChild<QQuickItem *>(QStringLiteral("formatBar"));
    QVERIFY(barBeatEditor && minSecEditor && formatBar);
    auto *formats = formatBar->property("tabs").value<QAbstractItemModel *>();
    QVERIFY(formats);
    QCOMPARE(formats->rowCount(), 3);
    QCOMPARE(formatBar->property("currentIndex").toInt(), 0);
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
    QTRY_VERIFY(qAbs(playbackController->position() - 1920) < 1.0);
    QTRY_COMPARE(barBeatEditor->property("text").toString(), QStringLiteral("002:01:000"));
    QTRY_COMPARE(minSecEditor->property("text").toString(), QStringLiteral("00:02.000"));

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
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 0, 3, 4));
    QVERIFY(runtime.playback().clearLoop(commandContext()));
    auto *strip = controls.quickTransportItem();
    QVERIFY(strip && strip->window());
    auto *loop = strip->findChild<QQuickItem *>(QStringLiteral("btnLoop"));
    QVERIFY(loop && !loop->property("checked").toBool());
    QVERIFY(runtime.playback().seek(commandContext(), 1920));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto project = TestSupport::projectSnapshot(*context->m_appModel);
    const auto snapshot = [&] { return runtime.playback().getPlayback(before.documentId); };
    const auto toggle = [&] {
        if (shortcut)
            QTest::keyClick(&surface.window, Qt::Key_L, Qt::AltModifier);
        else
            QTest::mouseClick(&surface.window, Qt::LeftButton, {},
                              loop->mapToScene(loop->boundingRect().center()).toPoint());
    };

    toggle();
    QVERIFY(loop->property("checked").toBool());
    QVERIFY(snapshot() && snapshot().get().loop.enabled);
    const LoopSettings selected(true, 1440, 1440);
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
    toggle();
    QTRY_VERIFY(snapshot() && !snapshot().get().loop.enabled);
    QCOMPARE(snapshot().get().loop, LoopSettings(false, selected.start, selected.length));
    QVERIFY(!loop->property("checked").toBool());
    QCOMPARE(runtime.documentVersion().revision, beforeDisable.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(snapshot().get().loop, selected);
    QVERIFY(loop->property("checked").toBool());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), project);
}

void ApplicationGuiTests::nativeTransportSupportsAccessibleKeyboardAndPointerActions() {
    auto *style = QGuiApplication::styleHints();
    const auto previousTabFocus = style->tabFocusBehavior();
    const auto restoreFocus = qScopeGuard([&] { style->setTabFocusBehavior(previousTabFocus); });
    style->setTabFocusBehavior(Qt::TabFocusAllControls);
    PlaybackView host;
    auto *embedded = host.quickTransportItem();
    QVERIFY(embedded);
    QQmlEngine engine;
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/TransportButtons.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQuickWindow window;
    std::unique_ptr<QObject> owner(component.createWithInitialProperties({
        {"colors", embedded->property("colors")},
        {"labels", embedded->property("labels")}
    }));
    auto *buttons = qobject_cast<QQuickItem *>(owner.get());
    QVERIFY2(buttons, qPrintable(component.errorString()));
    buttons->setParentItem(window.contentItem());
    buttons->setPosition({13, 7});
    buttons->setSize({buttons->implicitWidth(), buttons->implicitHeight()});
    window.resize(260, 60);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    auto *loop = buttons->findChild<QQuickItem *>(QStringLiteral("btnLoop"));
    QVERIFY(loop);
    const auto *accessible = QAccessible::queryAccessibleInterface(loop);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::Button);
    QCOMPARE(accessible->text(QAccessible::Name), PlaybackView::tr("Loop"));
    QVERIFY(accessible->state().checkable);
    QVERIFY(!accessible->state().checked);
    QSignalSpy toggled(buttons, SIGNAL(loopRequested()));
    QSignalSpy hints(buttons, SIGNAL(hintRequested(QString)));
    const auto center = loop->mapToScene(loop->boundingRect().center()).toPoint();
    QTest::mouseMove(&window, center);
    QTRY_VERIFY(!hints.isEmpty() && hints.constLast().first() == PlaybackView::tr("Loop"));
    QTest::mousePress(&window, Qt::LeftButton, {}, center);
    QVERIFY(loop->property("down").toBool());
    QCOMPARE(hints.last().first().toString(), QString{});
    QTest::mouseRelease(&window, Qt::LeftButton, {}, QPoint(2, 2));
    QCOMPARE(toggled.size(), 0);
    QTest::mouseClick(&window, Qt::LeftButton, {}, center);
    QCOMPARE(toggled.size(), 1);
    buttons->setProperty("looping", true);
    QVERIFY(accessible->state().checked);
    auto *pause = buttons->findChild<QQuickItem *>(QStringLiteral("btnPause"));
    QVERIFY(pause);
    pause->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_Tab);
    QTRY_VERIFY(loop->hasActiveFocus() && loop->property("visualFocus").toBool());
    QTest::keyClick(&window, Qt::Key_Space);
    QCOMPARE(toggled.size(), 2);
    QVERIFY(accessible->state().checked);
    buttons->setProperty("looping", false);
    QVERIFY(!accessible->state().checked);
    auto *autoPage = buttons->findChild<QQuickItem *>(QStringLiteral("btnAutoPageTurn"));
    QVERIFY(autoPage);
    QSignalSpy pageRequested(buttons, SIGNAL(autoPageTurnRequested()));
    buttons->setProperty("autoPageTurnAvailable", false);
    const auto pageCenter = autoPage->mapToScene(autoPage->boundingRect().center()).toPoint();
    QTest::mouseClick(&window, Qt::LeftButton, {}, pageCenter);
    QCOMPARE(pageRequested.size(), 1);
    buttons->setEnabled(false);
    QTest::mouseClick(&window, Qt::LeftButton, {}, pageCenter);
    QCOMPARE(pageRequested.size(), 1);
}

void ApplicationGuiTests::tapTempoMeasuresASequenceAndResetsAfterInactivity() {
    qint64 nowMs = 0;
    TempoEditWidget editor(nullptr, [&] { return nowMs; });
    editor.setTempo(120);
    editor.show();
    editor.activateWindow();
    QTRY_VERIFY(editor.isActiveWindow());
    QTRY_VERIFY(!editor.grabFramebuffer().isNull());
    QVERIFY(editor.rootObject());
    auto *tap = editor.rootObject()->findChild<QQuickItem *>(QStringLiteral("btnTapTempo"));
    QVERIFY(tap);
    const auto press = [&] {
        QTest::mouseClick(&editor, Qt::LeftButton, {},
                          tap->mapToScene(tap->boundingRect().center()).toPoint());
    };
    QSignalSpy changed(&editor, &TempoEditWidget::tempoChanged);
    press();
    QCOMPARE(tap->property("text").toString(), TempoEditWidget::tr("Keep Tapping"));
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
    QCOMPARE(tap->property("text").toString(), TempoEditWidget::tr("Keep Tapping"));
    QVERIFY(!tap->property("stable").toBool());
    QCOMPARE(tap->property("progress").toDouble(), 0.0);
    nowMs += 500;
    press();
    QVERIFY(tap->property("progress").toDouble() > 0);
    QVERIFY(!tap->property("stable").toBool());
    editor.resetTapTempo();
    QCOMPARE(tap->property("text").toString(), TempoEditWidget::tr("Tap Tempo"));
    QCOMPARE(tap->property("progress").toDouble(), 0.0);
    QCOMPARE(editor.tempo(), 120.0);
    QVERIFY(changed.isEmpty());
}
