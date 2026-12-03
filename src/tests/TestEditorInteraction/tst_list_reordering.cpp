#include "tst_editor_interaction.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/LyricRuleItems.h"
#include "../TestSupport/ProjectSnapshot.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Modules/FillLyric/Utils/LyricRuleAutomationUtils.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"
#include "Modules/FillLyric/Utils/TextTagger.h"
#include "Modules/FillLyric/Widgets/RuleListItemWidget.h"
#include "Modules/FillLyric/Widgets/RuleListWidget.h"
#include "Modules/FillLyric/Widgets/SplitterConfigTab.h"
#include "Modules/FillLyric/Widgets/TaggerConfigTab.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/SpeakerMixInput.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/TrackEditor/TrackSidebarGrip.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixList.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixBar.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/IconLabel.h>

#include <QAbstractItemView>
#include <QApplication>
#include <QCursor>
#include <QComboBox>
#include <QDrag>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QScrollBar>
#include <QTimer>
#include <QTouchEvent>
#include <QWindow>
#include <QtTest/QTest>

namespace {
    enum class ReorderResult { Commit, Cancel, ReleaseModel };

    template <typename AfterPress, typename BeforeDrop>
    void dragSurface(QWidget &surface, QObject &owner, const QPoint &source,
                     const QPoint &destination, bool cancel, const AfterPress &afterPress,
                     const BeforeDrop &beforeDrop) {
        QVERIFY(surface.rect().contains(source));
        QVERIFY(surface.rect().contains(destination));
        auto *window = surface.window()->windowHandle();
        QVERIFY(window);
        const auto start = window->mapFromGlobal(surface.mapToGlobal(source));
        const auto finish = window->mapFromGlobal(surface.mapToGlobal(destination));
        const auto previousCursor = QCursor::pos();
        const auto restoreInput = qScopeGuard([&] {
            if (QGuiApplication::mouseButtons().testFlag(Qt::LeftButton))
                QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, finish);
            QCursor::setPos(previousCursor);
        });
        QCursor::setPos(surface.mapToGlobal(source));
        QTest::mouseMove(window, start);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        afterPress();
        QVERIFY(QGuiApplication::mouseButtons().testFlag(Qt::LeftButton));
        bool entered = false;
        QTimer finishDrag;
        finishDrag.setInterval(10);
        QObject::connect(&finishDrag, &QTimer::timeout, &owner, [&] {
            if (!owner.findChild<QDrag *>())
                return;
            finishDrag.stop();
            entered = true;
            const auto release = qScopeGuard([&] {
                if (cancel || QTest::currentTestFailed())
                    QTest::keyClick(window, Qt::Key_Escape);
                QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, finish);
            });
            QTest::mouseMove(window, finish);
            beforeDrop();
        });
        finishDrag.start();
        const int direction = finish.y() > start.y() ? 1 : -1;
        QTest::mouseMove(window,
                         start + QPoint(0, direction * (QApplication::startDragDistance() + 2)));
        finishDrag.stop();
        QVERIFY2(entered, "The handle gesture did not enter Qt's drag loop");
        QCoreApplication::processEvents();
    }

    template <typename BeforeDrop>
    void dragListItem(QAbstractItemView &list, const QPoint &source, const QPoint &destination,
                      bool cancel, const BeforeDrop &beforeDrop) {
        dragSurface(
            *list.viewport(), list, source, destination, cancel,
            [&] { QTRY_COMPARE(list.currentIndex(), list.indexAt(source)); }, beforeDrop);
    }
}

void EditorInteractionTests::speakerMixDragKeepsWeightsWithTheirSources_data() {
    QTest::addColumn<int>("from");
    QTest::addColumn<bool>("cancel");
    QTest::addColumn<bool>("touch");
    QTest::newRow("first-to-last") << 0 << false << false;
    QTest::newRow("last-to-first") << 2 << false << false;
    QTest::newRow("escape-preserves-mix") << 0 << true << false;
    QTest::newRow("touch-first-to-last") << 0 << false << true;
    QTest::newRow("touch-cancel") << 2 << true << true;
}

void EditorInteractionTests::speakerMixDragKeepsWeightsWithTheirSources() {
    QFETCH(int, from);
    QFETCH(bool, cancel);
    QFETCH(bool, touch);
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    const SpeakerInfo air(QStringLiteral("air"), QStringLiteral("Air"));
    const SingerInfo singer(
        {QStringLiteral("voice"), QStringLiteral("mix-fixture"), QVersionNumber(1)},
        QStringLiteral("Fixture voice"), {bright, warm, air});
    SpeakerMixModel::SpeakerMixData initial;
    initial.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
    initial.sources = {{bright}, {warm}, {air}};
    initial.fixedWeights = {0.2, 0.3};
    SpeakerMixDialog dialog(singer, initial);
    dialog.resize(600, 500);
    dialog.show();
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    auto *list = dialog.findChild<SpeakerMixList *>();
    QVERIFY(list);
    const QVector<QString> labels{bright.id(), warm.id(), air.id()};
    const QVector<int> values{20, 30, 50};
    QCOMPARE(list->getLabels(), labels);
    QCOMPARE(list->getValues(), values);
    auto *host = SpeakerMixInput::view(dialog);
    auto *handle = SpeakerMixInput::item(dialog, QStringLiteral("mixHandle-") + labels.at(from));
    const int to = from == 0 ? 2 : 0;
    auto *target = SpeakerMixInput::item(dialog, QStringLiteral("mixHandle-") + labels.at(to));
    QVERIFY(host && handle && target);
    const auto source = handle->mapToScene(handle->boundingRect().center()).toPoint();
    const auto destination =
        target->mapToScene(QPointF(target->width() / 2, from == 0 ? target->height() - 1 : 1))
            .toPoint();
    const auto version = fixture.context->m_coreRuntime->documentVersion();
    auto *window = dialog.windowHandle();
    const auto start = host->mapTo(&dialog, source);
    const auto finish = host->mapTo(&dialog, destination);
    auto *device = touch ? QTest::createTouchDevice() : nullptr;
    if (touch) {
        QTest::touchEvent(window, device).press(0, start);
        QTest::touchEvent(window, device).move(0, finish);
    } else {
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        QTest::mouseMove(window, finish);
    }
    auto *indicator = SpeakerMixInput::item(dialog, QStringLiteral("mixDropIndicator"));
    QTRY_VERIFY(indicator && indicator->isVisible());
    QCOMPARE(list->getLabels(), labels);
    QCOMPARE(list->getValues(), values);
    if (touch) {
        if (cancel) {
            QTouchEvent event(QEvent::TouchCancel, device);
            QApplication::sendEvent(host, &event);
            QVERIFY(!indicator->isVisible());
            QCOMPARE(list->getLabels(), labels);
        }
        QTest::touchEvent(window, device).release(0, finish);
    } else {
        if (cancel)
            QTest::keyClick(window, Qt::Key_Escape);
        QTest::mouseRelease(window, Qt::LeftButton, {}, finish);
    }
    QTRY_VERIFY(!indicator->isVisible());
    auto expectedLabels = labels;
    auto expectedValues = values;
    if (!cancel) {
        expectedLabels.move(from, to);
        expectedValues.move(from, to);
    }
    QCOMPARE(list->getLabels(), expectedLabels);
    QCOMPARE(list->getValues(), expectedValues);
    QCOMPARE(list->getMixBar()->getValues(), expectedValues);
    QTest::mouseClick(dialog.okButton(), Qt::LeftButton);
    QCOMPARE(dialog.result(), QDialog::Accepted);
    const auto result = dialog.speakerMixData();
    QCOMPARE(result.sources.size(), expectedLabels.size());
    for (int index = 0; index < result.sources.size(); ++index)
        QCOMPARE(result.sources[index].speaker.id(), expectedLabels[index]);
    QCOMPARE(result.fixedWeights,
             (QVector<double>{expectedValues[0] / 100.0, expectedValues[1] / 100.0}));
    SpeakerMixDialog reopened(singer, result);
    auto *reopenedList = reopened.findChild<SpeakerMixList *>();
    QVERIFY(reopenedList);
    QCOMPARE(reopenedList->getLabels(), expectedLabels);
    QCOMPARE(reopenedList->getValues(), expectedValues);
    QCOMPARE(fixture.context->m_coreRuntime->documentVersion(), version);
    QVERIFY(!historyManager->canUndo());
}

void EditorInteractionTests::speakerMixDragScrollsPastWrappedSourceTags() {
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    QList<SpeakerInfo> speakers;
    for (int i = 0; i < 24; ++i)
        speakers.append(SpeakerInfo(QString::number(i), QStringLiteral("Voice number %1").arg(i)));
    SingerInfo singer({QStringLiteral("voice"), QStringLiteral("mix-fixture"), QVersionNumber(1)},
                      QStringLiteral("Singer"), speakers);
    SpeakerMixDialog dialog(singer, {});
    dialog.resize(500, 400);
    dialog.show();
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    auto *host = SpeakerMixInput::view(dialog);
    auto *handle = SpeakerMixInput::item(dialog, QStringLiteral("mixHandle-0"));
    auto *rows = SpeakerMixInput::item(dialog, QStringLiteral("mixRows"));
    auto *mix = dialog.findChild<SpeakerMixList *>();
    QVERIFY(host && handle && rows && mix);
    QVERIFY(rows->height() > handle->height());
    const auto from = handle->mapToScene(handle->boundingRect().center()).toPoint();
    const auto to = rows->mapToScene(QPointF(14, rows->height() - 2)).toPoint();
    const auto start = host->mapTo(&dialog, from);
    const auto finish = host->mapTo(&dialog, to);
    auto *window = dialog.windowHandle();
    auto *device = QTest::createTouchDevice();
    auto expected = mix->getLabels();
    auto weights = mix->getValues();
    QTest::touchEvent(window, device).press(0, start);
    QTest::touchEvent(window, device).move(0, finish);
    QTRY_VERIFY(rows->property("atYEnd").toBool());
    QCOMPARE(mix->getLabels(), expected);
    QTest::touchEvent(window, device).release(0, finish);
    expected.move(0, expected.size() - 1);
    weights.move(0, weights.size() - 1);
    QTRY_COMPARE(mix->getLabels(), expected);
    QCOMPARE(mix->getValues(), weights);
}

void EditorInteractionTests::speakerMixSourceChoicePreservesWeightsAndUpdatesTags() {
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    const SpeakerInfo air(QStringLiteral("air"), QStringLiteral("Air"));
    const SingerInfo singer(
        {QStringLiteral("voice"), QStringLiteral("mix-fixture"), QVersionNumber(1)},
        QStringLiteral("Fixture voice"), {bright, warm, air});
    SpeakerMixModel::SpeakerMixData initial;
    initial.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
    initial.sources = {{bright}, {warm}};
    initial.fixedWeights = {0.2};
    SpeakerMixDialog dialog(singer, initial);
    dialog.show();
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    auto *list = dialog.findChild<SpeakerMixList *>();
    QVERIFY(list && list->rowCount() == 2);
    auto *host = SpeakerMixInput::view(dialog);
    auto *choice = SpeakerMixInput::item(dialog, QStringLiteral("mixChoice-warm"));
    QVERIFY(host && choice && choice->isEnabled());
    QCOMPARE(choice->property("currentText").toString(), warm.name());
    QSignalSpy changed(list, &SpeakerMixList::speakerChanged);
    host->setFocus();
    choice->forceActiveFocus();
    QTest::keyClick(host, Qt::Key_Home);
    QTest::keyClick(host, Qt::Key_Down);
    QCOMPARE(choice->property("currentText").toString(), air.name());
    QCOMPARE(changed.size(), 1);
    QCOMPARE(changed.first().at(0).toString(), warm.id());
    QCOMPARE(changed.first().at(1).toString(), air.id());
    QCOMPARE(list->getLabels(), (QVector<QString>{bright.id(), air.id()}));
    QCOMPARE(list->getValues(), (QVector<int>{20, 80}));
    auto *warmTag = SpeakerMixInput::item(dialog, QStringLiteral("mixTag-warm"));
    auto *airTag = SpeakerMixInput::item(dialog, QStringLiteral("mixTag-air"));
    QVERIFY(warmTag && airTag);
    QVERIFY(!warmTag->property("selected").toBool());
    QVERIFY(airTag->property("selected").toBool());
    auto *first = SpeakerMixInput::item(dialog, QStringLiteral("mixChoice-bright"));
    QVERIFY(first);
    const auto options = first->property("model").toList();
    QCOMPARE(options.size(), 3);
    QVERIFY(options[1].toMap().value("available").toBool());
    QVERIFY(!options[2].toMap().value("available").toBool());
    QTest::mouseClick(dialog.okButton(), Qt::LeftButton);
    QCOMPARE(dialog.result(), QDialog::Accepted);
    const auto result = dialog.speakerMixData();
    QCOMPARE(result.sources.last().speaker.id(), air.id());
    QCOMPARE(result.fixedWeights, QVector<double>{0.2});
}

void EditorInteractionTests::trackListDragReordersOrCancels_data() {
    QTest::addColumn<int>("from");
    QTest::addColumn<ReorderResult>("result");
    QTest::addColumn<bool>("touch");
    QTest::addColumn<bool>("scrollToEdge");
    QTest::newRow("first-to-last") << 0 << ReorderResult::Commit << false << false;
    QTest::newRow("last-to-first") << 2 << ReorderResult::Commit << false << false;
    QTest::newRow("escape-preserves-order") << 0 << ReorderResult::Cancel << false << false;
    QTest::newRow("touch-first-to-last") << 0 << ReorderResult::Commit << true << false;
    QTest::newRow("touch-last-to-first") << 2 << ReorderResult::Commit << true << false;
    QTest::newRow("system-cancel-preserves-order-and-allows-retry")
        << 0 << ReorderResult::Cancel << true << false;
    QTest::newRow("touch-edge-scroll-to-last") << 0 << ReorderResult::Commit << true << true;
    QTest::newRow("mouse-leaves-and-reenters-after-edge-scroll")
        << 0 << ReorderResult::Commit << false << true;
    QTest::newRow("released-document-cancels-a-touch-reorder")
        << 0 << ReorderResult::ReleaseModel << true << false;
}

void EditorInteractionTests::trackListDragReordersOrCancels() {
    QFETCH(int, from);
    QFETCH(ReorderResult, result);
    QFETCH(bool, touch);
    QFETCH(bool, scrollToEdge);
    const bool cancel = result != ReorderResult::Commit;
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    auto &context = fixture.context;
    auto &runtime = *context->m_coreRuntime;
    const auto commandContext = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TrackEditorView editor;
    const auto clearParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    QStringList names{QStringLiteral("First"), QStringLiteral("Second"), QStringLiteral("Third")};
    if (scrollToEdge) {
        for (int index = 3; index < 12; ++index)
            names.append(QStringLiteral("Track %1").arg(index + 1));
    }
    for (int index = 0; index < names.size(); ++index) {
        Automation::ClipDraftDto clip;
        clip.properties.name = names.at(index);
        clip.properties.start = 480;
        clip.properties.length = 960;
        clip.properties.clipLen = 960;
        Automation::TrackDraftDto draft;
        draft.name = names.at(index);
        draft.clips.append(clip);
        QVERIFY(runtime.project().insertTrack(commandContext(), index, draft));
    }
    auto *list = editor.findChild<TrackListView *>();
    QVERIFY(list);
    editor.resize(1200, 550);
    editor.show();
    editor.activateWindow();
    QTRY_VERIFY(editor.isActiveWindow() && list->isVisible());
    const auto trackIds = [&] {
        QList<int> ids;
        for (const auto *track : context->m_appModel->tracks())
            ids.append(track->id());
        return ids;
    };
    const auto original = trackIds();
    QHash<int, int> clipIds;
    for (const auto *track : context->m_appModel->tracks())
        clipIds.insert(track->id(), (*track->clips().begin())->id());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalProject = TestSupport::projectSnapshot(*context->m_appModel);
    const auto source = QPoint(12, qRound(list->rowRect(from).center().y()));
    QVERIFY(list->rect().contains(source));
    QCOMPARE(list->rowAt(source), from);
    const int to = scrollToEdge ? static_cast<int>(names.size()) - 1 : (from == 0 ? 2 : 0);
    const auto targetRect = list->rowRect(to).toAlignedRect();
    const QPoint destination(source.x(), scrollToEdge ? list->height() - 2
                                         : from == 0  ? targetRect.bottom() - 2
                                                      : targetRect.top() + 2);
    const auto verifyPreview = [&] {
        QCOMPARE(trackIds(), original);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalProject);
        QVERIFY(!historyManager->canUndo());
        auto *indicator =
            list->rootObject()->findChild<QQuickItem *>(QStringLiteral("trackDropIndicator"));
        QTRY_VERIFY(indicator && indicator->isVisible());
    };
    auto *touchDevice = touch ? QTest::createTouchDevice() : nullptr;
    int nextTouchId = 0;
    const auto drag = [&](bool cancelGesture) {
        if (!touch) {
            dragSurface(
                *list, *list, source, destination, cancelGesture,
                [&] { QTRY_COMPARE(list->currentRow(), from); },
                [&] {
                    QVERIFY(runtime.documentBusy(before.documentId));
                    if (scrollToEdge) {
                        QTRY_COMPARE(list->scrollOffset(), list->maximumScrollOffset());
                        verifyPreview();
                        auto *window = editor.windowHandle();
                        const auto pointInWindow = [&](QPoint p) {
                            return window->mapFromGlobal(list->mapToGlobal(p));
                        };
                        QTest::mouseMove(window, pointInWindow({list->width() + 16, destination.y()}));
                        auto *indicator = list->rootObject()->findChild<QQuickItem *>(
                            QStringLiteral("trackDropIndicator"));
                        QVERIFY(indicator);
                        QTRY_VERIFY(!indicator->isVisible());
                        QTest::mouseMove(window, pointInWindow(destination));
                    }
                    verifyPreview();
                });
            return;
        }
        auto *window = editor.windowHandle();
        QVERIFY(window);
        const auto start = window->mapFromGlobal(list->mapToGlobal(source));
        const auto finish = window->mapFromGlobal(list->mapToGlobal(destination));
        const auto touchId = nextTouchId++;
        auto sequence = QTest::touchEvent(window, touchDevice, false);
        bool pressed = false;
        const auto cleanup = qScopeGuard([&] {
            if (pressed)
                sequence.release(touchId, finish).commit(false);
        });
        sequence.press(touchId, start).commit(false);
        pressed = true;
        sequence.move(touchId, finish).commit(false);
        if (scrollToEdge) {
            QVERIFY(list->maximumScrollOffset() > 0);
            QTRY_COMPARE(list->scrollOffset(), list->maximumScrollOffset());
        }
        verifyPreview();
        if (QTest::currentTestFailed())
            return;
        auto *grip = list->rootObject()->findChild<TrackSidebarGrip *>();
        if (cancelGesture) {
            if (result == ReorderResult::ReleaseModel) {
                QVERIFY(grip);
                grip->setTrackList(nullptr);
                sequence.move(touchId, finish - QPoint(0, 2)).commit(false);
            } else {
                QTouchEvent canceled(QEvent::TouchCancel, touchDevice);
                QApplication::sendEvent(list, &canceled);
            }
            QVERIFY(!list->rootObject()
                         ->findChild<QQuickItem *>(QStringLiteral("trackDropIndicator"))
                         ->isVisible());
        }
        sequence.release(touchId, finish).commit(false);
        pressed = false;
        if (cancelGesture && result == ReorderResult::ReleaseModel)
            grip->setTrackList(list->trackModel());
    };
    drag(cancel);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!runtime.documentBusy(before.documentId));
    auto reordered = original;
    reordered.move(from, to);
    auto expected = cancel ? original : reordered;
    QCOMPARE(trackIds(), expected);
    const auto verifyPresentation = [&] {
        QCOMPARE(list->trackCount(), context->m_appModel->tracks().size());
        const auto initialViewport = editor.viewState();
        const auto restoreViewport = qScopeGuard([&] { editor.setViewport(initialViewport); });
        for (int index = 0; index < list->trackCount(); ++index) {
            const auto *track = context->m_appModel->tracks().at(index);
            auto *control = list->trackAt(index);
            QVERIFY(control);
            QCOMPARE(control->id(), track->id());
            QCOMPARE(control->name(), track->name());
            if (scrollToEdge)
                QVERIFY(editor.centerAt(960, index));
            QTRY_VERIFY(TestSupport::sidebarControl(list, index, QStringLiteral("trackIndex")));
            const auto *label = TestSupport::sidebarControl(list, index, QStringLiteral("trackIndex"));
            QCOMPARE(label->property("text").toString(), QLocale().toString(index + 1));
            const auto clip = TestSupport::trackClip(editor, clipIds.value(track->id()));
            QVERIFY(clip);
            QCOMPARE(clip->trackIndex(), index);
        }
    };
    verifyPresentation();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!list->rootObject()
                 ->findChild<QQuickItem *>(QStringLiteral("trackDropIndicator"))
                 ->isVisible());
    if (cancel) {
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalProject);
        QVERIFY(!historyManager->canUndo());
        if (!touch)
            return;
        drag(false);
        if (QTest::currentTestFailed())
            return;
        expected = reordered;
        QCOMPARE(trackIds(), expected);
        verifyPresentation();
    }
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QTRY_COMPARE(list->currentRow(), to);
    if (scrollToEdge) {
        QCoreApplication::processEvents();
        // Leave the limit so a stale drag timer cannot be hidden by scroll clamping.
        list->setScrollOffset(0);
        QTest::qWait(50);
        QCOMPARE(list->scrollOffset(), 0);
    }
    historyManager->undo();
    QCOMPARE(trackIds(), original);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalProject);
    verifyPresentation();
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(trackIds(), expected);
    verifyPresentation();
}

void EditorInteractionTests::trackSidebarTouchScrollsOutsideTheReorderGrip() {
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    auto &runtime = *fixture.context->m_coreRuntime;
    Automation::DocumentDraftDto project = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    for (int i = 0; i < 12; ++i) {
        Automation::TrackDraftDto row;
        row.name = QString::number(i + 1);
        project.tracks.append(row);
    }
    const Automation::CommandContext command{.expected = runtime.documentVersion(),
                                              .source = Automation::InvocationSource::Test};
    TrackEditorView editor;
    const auto clearParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    QVERIFY(runtime.documents().commitNewDocument(command, project));
    editor.resize(1000, 500);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));
    auto *sidebar = editor.findChild<TrackListView *>();
    auto *canvas = editor.findChild<TracksRhiWidget *>();
    QVERIFY(sidebar && canvas && sidebar->maximumScrollOffset() > 150);
    sidebar->setScrollOffset(0);
    historyManager->reset();
    const auto version = runtime.documentVersion();
    const auto contents = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    auto *window = editor.windowHandle();
    auto touch = QTest::touchEvent(window, QTest::createTouchDevice(), false);
    const auto start = window->mapFromGlobal(sidebar->mapToGlobal(QPoint(120, sidebar->height() - 55)));
    touch.press(0, start).commit();
    touch.move(0, start - QPoint(0, 32)).commit();
    touch.move(0, start - QPoint(0, 120)).commit();
    touch.release(0, start - QPoint(0, 120)).commit();
    QTRY_VERIFY(sidebar->scrollOffset() > 30);
    QTRY_COMPARE(qRound(sidebar->scrollOffset()), qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    QCOMPARE(sidebar->trackModel()->dragRow(), -1);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), contents);
    QVERIFY(!historyManager->canUndo());
}

void EditorInteractionTests::lyricRuleDragPreservesEditsAndChangesPriority_data() {
    QTest::addColumn<bool>("tagger");
    QTest::addColumn<bool>("touch");
    QTest::newRow("splitter") << false << false;
    QTest::newRow("splitter-touch") << false << true;
    QTest::newRow("tagger") << true << false;
}

void EditorInteractionTests::lyricRuleDragPreservesEditsAndChangesPriority() {
    QFETCH(bool, tagger);
    QFETCH(bool, touch);
    using TestSupport::lyricRuleControl;
    using TestSupport::lyricRuleRow;
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    auto &runtime = *fixture.context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    auto settings = snapshot.get().fillLyric;
    const auto firstId = FillLyric::createAutomationRuleId();
    const auto secondId = FillLyric::createAutomationRuleId();
    if (tagger) {
        for (const auto &language : FillLyric::TextTagger::builtinLanguages())
            settings.builtinTaggerEnabled.insert(language, false);
        settings.customTaggerRules = {
            {.ruleId = firstId,
             .name = QStringLiteral("First"),
             .language = QStringLiteral("eng"),
             .entries = {{.type = QStringLiteral("array"),
                          .value = {QStringLiteral("abc")},
                          .tag = QStringLiteral("first")}},
             .enabled = true},
            {.ruleId = secondId,
             .name = QStringLiteral("Second"),
             .language = QStringLiteral("jpn"),
             .entries = {{.type = QStringLiteral("array"),
                          .value = {QStringLiteral("abc")},
                          .tag = QStringLiteral("second")}},
             .enabled = true}
        };
        settings.taggerOrder = {QStringLiteral("custom:eng"), QStringLiteral("custom:jpn")};
    } else {
        for (const auto &rule : FillLyric::TextSplitter::ruleInfoList()) {
            if (rule.builtin)
                settings.builtinSplitterEnabled.insert(rule.name, false);
        }
        settings.customSplitterRules = {
            {.ruleId = firstId,
             .name = QStringLiteral("First"),
             .regexes = {QStringLiteral("(ab)")},
             .enabled = true},
            {.ruleId = secondId,
             .name = QStringLiteral("Second"),
             .regexes = {QStringLiteral("(bc)")},
             .enabled = true}
        };
        settings.splitterOrder = {QStringLiteral("First"), QStringLiteral("Second")};
    }
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    const auto makePage = [&]() -> std::unique_ptr<QWidget> {
        if (tagger) {
            auto page = std::make_unique<FillLyric::TaggerConfigTab>();
            page->loadFromOption(appOptions->fillLyric());
            return page;
        }
        auto page = std::make_unique<FillLyric::SplitterConfigTab>();
        page->loadFromOption(appOptions->fillLyric());
        return page;
    };
    auto page = makePage();
    page->resize(1000, 550);
    page->show();
    page->activateWindow();
    QTRY_VERIFY(page->isActiveWindow());
    const auto rowName = [](QWidget &surface, int row) {
        if (auto *quick = qobject_cast<QQuickWidget *>(&surface)) {
            auto *list = lyricRuleControl(quick, QStringLiteral("lyricRuleList"));
            const auto *item = lyricRuleRow(list, row);
            return item ? item->property("ruleName").toString() : QString{};
        }
        const auto *list = surface.findChild<FillLyric::RuleListWidget *>();
        const auto *item =
            list ? qobject_cast<FillLyric::RuleListItemWidget *>(list->itemWidget(list->item(row)))
                 : nullptr;
        return item ? item->name() : QString{};
    };
    const auto firstName = tagger ? QStringLiteral("eng") : QStringLiteral("First");
    const auto secondName = tagger ? QStringLiteral("jpn") : QStringLiteral("Second");
    QTRY_COMPARE(rowName(*page, 0), firstName);
    QTRY_COMPARE(rowName(*page, 1), secondName);
    const auto before = runtime.documentVersion();
    const auto beforeUndo = historyManager->nextUndoEntry();
    QSignalSpy applied(page.get(), SIGNAL(configChanged()));
    QVERIFY(applied.isValid());
    if (tagger) {
        auto *list = page->findChild<FillLyric::RuleListWidget *>();
        QVERIFY(list);
        const auto *handle =
            list->itemWidget(list->item(0))->findChild<QLabel *>(QStringLiteral("dragHandle"));
        QVERIFY(handle);
        const auto source = handle->mapTo(list->viewport(), handle->rect().center());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, source);
        QCOMPARE(list->currentRow(), 0);
        QLineEdit *tag = nullptr;
        for (auto *edit : page->findChildren<QLineEdit *>()) {
            if (edit->isVisible() && edit->text() == QStringLiteral("first"))
                tag = edit;
        }
        QVERIFY(tag);
        QTest::mouseClick(tag, Qt::LeftButton);
        QTest::keySequence(tag, QKeySequence::SelectAll);
        QTest::keyClicks(tag, "edited");
        const auto tagged = FillLyric::TextTagger::tag({"abc"});
        QCOMPARE(tagged.size(), size_t{1});
        QCOMPARE(tagged.front().language, std::string("eng"));
        QCOMPARE(tagged.front().tag, std::string("first"));
        const auto destination =
            QPoint(source.x(), list->visualItemRect(list->item(1)).bottom() - 2);
        dragListItem(*list, source, destination, false, [&] {
            QCOMPARE(rowName(*page, 0), firstName);
            QCOMPARE(applied.size(), 0);
        });
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(rowName(*page, 0), secondName);
        QCOMPARE(rowName(*page, 1), firstName);
        QPushButton *apply = nullptr;
        for (auto *button : page->findChildren<QPushButton *>()) {
            if (button->text() == FillLyric::TaggerConfigTab::tr("Apply"))
                apply = button;
        }
        QVERIFY(apply);
        QCOMPARE(applied.size(), 0);
        QTest::mouseClick(apply, Qt::LeftButton);
    } else {
        auto *view = qobject_cast<QQuickWidget *>(page.get());
        auto *list = lyricRuleControl(view, QStringLiteral("lyricRuleList"));
        auto *handle = lyricRuleControl(lyricRuleRow(list, 0), QStringLiteral("lyricRuleDragHandle"));
        auto *target = lyricRuleRow(list, 1);
        QVERIFY(view && list && handle && target);
        const auto source = TestSupport::quickCenter(handle);
        QTest::mouseMove(view->windowHandle(), source);
        QTest::mouseClick(view, Qt::LeftButton, {}, source);
        QTRY_COMPARE(list->property("currentIndex").toInt(), 0);
        auto *pattern = lyricRuleControl(view, QStringLiteral("splitterRulePatterns"));
        QVERIFY(pattern);
        QTest::mouseClick(view, Qt::LeftButton, {}, TestSupport::quickCenter(pattern));
        QTRY_VERIFY(pattern->hasActiveFocus());
        QTest::keySequence(view, QKeySequence::SelectAll);
        QTest::keyClicks(view, "(ab|zz)");
        QCOMPARE(FillLyric::TextSplitter::split(std::string("abc")),
                 (std::vector<std::string>{"ab", "c"}));
        const auto destination =
            target->mapToScene(QPointF(handle->width() / 2, target->height() - 3)).toPoint();
        auto *window = page->windowHandle();
        QVERIFY(window);
        auto *device = touch ? QTest::createTouchDevice() : nullptr;
        if (touch) {
            QTest::touchEvent(window, device).press(0, source);
            QTest::touchEvent(window, device).move(0, destination);
        } else {
            QTest::mousePress(window, Qt::LeftButton, {}, source);
            QTest::mouseMove(window, destination);
        }
        const auto releaseGesture = [&] {
            if (touch)
                QTest::touchEvent(window, device).release(0, destination);
            else
                QTest::mouseRelease(window, Qt::LeftButton, {}, destination);
        };
        auto releaseOnFailure = qScopeGuard(releaseGesture);
        auto *indicator = lyricRuleControl(target, QStringLiteral("lyricRuleDropIndicator"));
        QTRY_VERIFY(indicator && indicator->isVisible());
        QCOMPARE(rowName(*page, 0), firstName);
        QCOMPARE(applied.size(), 0);
        releaseOnFailure.dismiss();
        releaseGesture();
        QTRY_COMPARE(rowName(*page, 0), secondName);
        QCOMPARE(rowName(*page, 1), firstName);
        QCOMPARE(applied.size(), 0);
        auto *apply = lyricRuleControl(view, QStringLiteral("applyLyricRules"));
        QVERIFY(apply);
        QTest::mouseClick(view, Qt::LeftButton, {}, TestSupport::quickCenter(apply));
    }
    QCOMPARE(applied.size(), 1);
    AppOptions reopened;
    if (tagger) {
        const auto &rules = reopened.fillLyric()->customTaggerRules;
        QCOMPARE(rules.size(), 2);
        QCOMPARE(rules.at(0).ruleId, secondId);
        QCOMPARE(rules.at(1).ruleId, firstId);
        QCOMPARE(rules.at(1).entries.size(), 1);
        QCOMPARE(rules.at(1).entries.first().tag, QStringLiteral("edited"));
        const auto tagged = FillLyric::TextTagger::tag({"abc"});
        QCOMPARE(tagged.size(), size_t{1});
        QCOMPARE(tagged.front().language, std::string("jpn"));
        QCOMPARE(tagged.front().tag, std::string("second"));
    } else {
        const auto &rules = reopened.fillLyric()->customSplitterRules;
        QCOMPARE(rules.size(), 2);
        QCOMPARE(rules.at(0).ruleId, secondId);
        QCOMPARE(rules.at(1).ruleId, firstId);
        QCOMPARE(rules.at(1).regexes, QStringList{QStringLiteral("(ab|zz)")});
        QCOMPARE(FillLyric::TextSplitter::split(std::string("abc")),
                 (std::vector<std::string>{"a", "bc"}));
        QCOMPARE(FillLyric::TextSplitter::split(std::string("zzx")),
                 (std::vector<std::string>{"zz", "x"}));
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
    page.reset();
    page = makePage();
    page->resize(1000, 550);
    page->show();
    QTRY_COMPARE(rowName(*page, 0), secondName);
    QTRY_COMPARE(rowName(*page, 1), firstName);
}
