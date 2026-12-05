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
#include "Modules/FillLyric/Widgets/SplitterConfigTab.h"
#include "Modules/FillLyric/Widgets/TaggerConfigTab.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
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

#include <QApplication>
#include <QQmlEngine>
#include <QCursor>
#include <QComboBox>
#include <QDrag>
#include <QQuickItemGrabResult>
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
    const bool scrollToEdge = touch && from == 0;
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    const SpeakerInfo air(QStringLiteral("air"), QStringLiteral("Air"));
    QList<SpeakerInfo> speakers{bright, warm, air};
    QVector<QString> labels{bright.id(), warm.id(), air.id()};
    QVector<int> values{20, 30, 50};
    if (scrollToEdge) {
        for (int i = 3; i < 12; ++i) {
            speakers.append(
                SpeakerInfo(QString::number(i), QStringLiteral("Voice number %1").arg(i)));
            labels.append(speakers.last().id());
            values.append(0);
        }
    }
    const SingerInfo singer(
        {QStringLiteral("voice"), QStringLiteral("mix-fixture"), QVersionNumber(1)},
        QStringLiteral("Fixture voice"), speakers);
    SpeakerMixModel::SpeakerMixData initial;
    initial.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
    for (const auto &speaker : speakers)
        initial.sources.append({speaker});
    for (qsizetype i = 0; i < values.size() - 1; ++i)
        initial.fixedWeights.append(values.at(i) / 100.0);
    SpeakerMixDialog dialog(singer, initial);
    dialog.resize(scrollToEdge ? QSize(500, 400) : QSize(600, 500));
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    auto *list = dialog.findChild<SpeakerMixList *>();
    QVERIFY(list);
    QCOMPARE(list->getLabels(), labels);
    QCOMPARE(list->getValues(), values);
    auto *handle = SpeakerMixInput::item(dialog, QStringLiteral("mixHandle-") + labels.at(from));
    const int to = from == 0 ? int(labels.size()) - 1 : 0;
    auto *target = SpeakerMixInput::item(
        dialog, scrollToEdge ? QStringLiteral("mixRows")
                             : QStringLiteral("mixHandle-") + labels.at(to));
    QVERIFY(handle && target);
    if (scrollToEdge)
        QVERIFY(target->property("contentHeight").toReal() > target->height());
    const auto start = TestSupport::quickCenter(handle);
    const auto finish =
        target->mapToScene(QPointF(scrollToEdge ? 14.0 : target->width() / 2,
                                   from == 0 ? target->height() - 2 : 1))
            .toPoint();
    const auto version = fixture.context->m_coreRuntime->documentVersion();
    auto *window = &dialog;
    auto *device = touch ? QTest::createTouchDevice() : nullptr;
    if (touch) {
        QTest::touchEvent(window, device).press(0, start);
        QTest::touchEvent(window, device).move(0, finish);
    } else {
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        QTest::mouseMove(window, finish);
    }
    bool pressed = true;
    const auto release = qScopeGuard([&] {
        if (!pressed)
            return;
        if (touch) {
            QTouchEvent canceled(QEvent::TouchCancel, device);
            QApplication::sendEvent(window, &canceled);
            QTest::touchEvent(window, device).release(0, finish);
        } else {
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::mouseRelease(window, Qt::LeftButton, {}, finish);
        }
    });
    if (scrollToEdge)
        QTRY_VERIFY(target->property("atYEnd").toBool());
    auto *indicator = SpeakerMixInput::item(dialog, QStringLiteral("mixDropIndicator"));
    QTRY_VERIFY(indicator && indicator->isVisible());
    QCOMPARE(list->getLabels(), labels);
    QCOMPARE(list->getValues(), values);
    if (touch) {
        if (cancel) {
            QTouchEvent event(QEvent::TouchCancel, device);
            QApplication::sendEvent(window, &event);
            QVERIFY(!indicator->isVisible());
            QCOMPARE(list->getLabels(), labels);
        }
        QTest::touchEvent(window, device).release(0, finish);
    } else {
        if (cancel)
            QTest::keyClick(window, Qt::Key_Escape);
        QTest::mouseRelease(window, Qt::LeftButton, {}, finish);
    }
    pressed = false;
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
    QVERIFY(SpeakerMixInput::complete(dialog, true));
    QCOMPARE(dialog.result(), QuickFormDialog::Accepted);
    const auto result = dialog.speakerMixData();
    QCOMPARE(result.sources.size(), expectedLabels.size());
    for (int index = 0; index < result.sources.size(); ++index)
        QCOMPARE(result.sources[index].speaker.id(), expectedLabels[index]);
    QVector<double> explicitWeights;
    for (qsizetype i = 0; i < expectedValues.size() - 1; ++i)
        explicitWeights.append(expectedValues.at(i) / 100.0);
    QCOMPARE(result.fixedWeights, explicitWeights);
    SpeakerMixDialog reopened(singer, result);
    auto *reopenedList = reopened.findChild<SpeakerMixList *>();
    QVERIFY(reopenedList);
    QCOMPARE(reopenedList->getLabels(), expectedLabels);
    QCOMPARE(reopenedList->getValues(), expectedValues);
    QCOMPARE(fixture.context->m_coreRuntime->documentVersion(), version);
    QVERIFY(!historyManager->canUndo());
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
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    auto *list = dialog.findChild<SpeakerMixList *>();
    QVERIFY(list && list->rowCount() == 2);
    auto *choice = SpeakerMixInput::item(dialog, QStringLiteral("mixChoice-warm"));
    QVERIFY(choice && choice->isEnabled());
    QCOMPARE(choice->property("currentText").toString(), warm.name());
    QSignalSpy changed(list, &SpeakerMixList::speakerChanged);
    choice->forceActiveFocus();
    QTest::keyClick(&dialog, Qt::Key_Home);
    QTest::keyClick(&dialog, Qt::Key_Down);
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
    QVERIFY(SpeakerMixInput::complete(dialog, true));
    QCOMPARE(dialog.result(), QuickFormDialog::Accepted);
    const auto result = dialog.speakerMixData();
    QCOMPARE(result.sources.last().speaker.id(), air.id());
    QCOMPARE(result.fixedWeights, QVector<double>{0.2});
}

void EditorInteractionTests::trackListDragReordersOrCancels_data() {
    QTest::addColumn<int>("from");
    QTest::addColumn<ReorderResult>("result");
    QTest::addColumn<bool>("touch");
    QTest::addColumn<bool>("scrollToEdge");
    QTest::newRow("first-to-last") << 0 << ReorderResult::Commit << false << true;
    QTest::newRow("last-to-first") << 2 << ReorderResult::Commit << false << false;
    QTest::newRow("escape-preserves-order") << 0 << ReorderResult::Cancel << false << false;
    QTest::newRow("touch-first-to-last") << 0 << ReorderResult::Commit << true << false;
    QTest::newRow("touch-last-to-first") << 2 << ReorderResult::Commit << true << false;
    QTest::newRow("system-cancel-preserves-order-and-allows-retry")
        << 0 << ReorderResult::Cancel << true << false;
    QTest::newRow("touch-edge-scroll-to-last") << 0 << ReorderResult::Commit << true << true;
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
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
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
        document.tracks.append(draft);
    }
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    auto *list = editor.findChild<TrackListView *>();
    QVERIFY(list);
    editor.resize(1200, 550);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive() && list->rootObject()->isVisible());
    const auto trackIds = [&] {
        QList<int> ids;
        for (const auto *track : context->m_appModel->tracks())
            ids.append(track->id());
        return ids;
    };
    const auto original = trackIds();
    const auto movedClipId = (*context->m_appModel->tracks().at(from)->clips().begin())->id();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalProject = TestSupport::projectSnapshot(*context->m_appModel);
    const auto source = QPoint(12, qRound(list->rowRect(from).center().y()));
    QVERIFY(list->rootObject()->boundingRect().contains(source));
    QCOMPARE(list->rowAt(source), from);
    const int to = scrollToEdge ? static_cast<int>(names.size()) - 1 : (from == 0 ? 2 : 0);
    const auto targetRect = list->rowRect(to).toAlignedRect();
    const QPoint destination(source.x(), scrollToEdge ? qRound(list->rootObject()->height()) - 2
                                         : from == 0  ? targetRect.bottom() - 2
                                                      : targetRect.top() + 2);
    const auto verifyPreview = [&] {
        QCOMPARE(trackIds(), original);
        QTRY_VERIFY(runtime.documentBusy(before.documentId));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalProject);
        QVERIFY(!historyManager->canUndo());
        auto *indicator =
            list->rootObject()->findChild<QQuickItem *>(QStringLiteral("trackDropIndicator"));
        QTRY_VERIFY(indicator && indicator->isVisible());
        QCOMPARE(QQmlEngine::objectOwnership(&editor), QQmlEngine::CppOwnership);
    };
    const auto verifyThumbnail = [&] {
        auto *root = list->rootObject();
        auto *preview = root->findChild<QQuickWindow *>(QStringLiteral("trackDragPreview"));
        auto *inScene = root->findChild<QQuickItem *>(QStringLiteral("trackDragPreviewItem"));
        QVERIFY(preview && inScene);
        QTRY_VERIFY(preview->isExposed() || inScene->isVisible());
        QCOMPARE(QGuiApplication::focusWindow(), &editor);
        QImage thumbnail;
        if (preview->isExposed()) {
            QCOMPARE(preview->transientParent(), &editor);
            QCOMPARE(preview->width(), qRound(root->width()));
            thumbnail = preview->grabWindow();
        } else {
            QCOMPARE(inScene->window(), &editor);
            QCOMPARE(inScene->width(), root->width());
            const auto rendered = inScene->grabToImage();
            QVERIFY(rendered);
            QTRY_VERIFY(!rendered->image().isNull());
            thumbnail = rendered->image();
        }
        QVERIFY(!thumbnail.isNull());
        const QPoint center(thumbnail.width() / 2, thumbnail.height() / 2);
        for (const int y : {thumbnail.height() / 4, thumbnail.height() * 3 / 4})
            QVERIFY(thumbnail.pixelColor(center.x(), y).alpha() > 0);
        QVERIFY(thumbnail.pixelColor(thumbnail.width() / 32, center.y()) !=
                thumbnail.pixelColor(center));
    };
    auto *touchDevice = touch ? QTest::createTouchDevice() : nullptr;
    int nextTouchId = 0;
    const auto drag = [&](ReorderResult gesture) {
        const bool cancelGesture = gesture != ReorderResult::Commit;
        auto *root = list->rootObject();
        const auto start = root->mapToScene(source).toPoint();
        const auto finish = root->mapToScene(destination).toPoint();
        auto *window = &editor;
        if (!touch) {
            auto release = qScopeGuard([&] {
                if (cancelGesture || QTest::currentTestFailed())
                    QTest::keyClick(window, Qt::Key_Escape);
                QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, finish);
            });
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
            QTRY_COMPARE(list->currentRow(), from);
            QTest::mouseMove(window, finish);
            if (scrollToEdge) {
                verifyThumbnail();
                if (QTest::currentTestFailed())
                    return;
                QTRY_COMPARE(list->scrollOffset(), list->maximumScrollOffset());
                verifyPreview();
                QTest::mouseMove(window,
                                 root->mapToScene({root->width() + 16, qreal(destination.y())}).toPoint());
                auto *indicator = root->findChild<QQuickItem *>(QStringLiteral("trackDropIndicator"));
                QVERIFY(indicator);
                QTRY_VERIFY(!indicator->isVisible());
                QTest::mouseMove(window, finish);
            }
            verifyPreview();
            return;
        }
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
            if (gesture == ReorderResult::ReleaseModel) {
                QVERIFY(grip);
                grip->setTrackList(nullptr);
                sequence.move(touchId, finish - QPoint(0, 2)).commit(false);
            } else {
                QTouchEvent canceled(QEvent::TouchCancel, touchDevice);
                QApplication::sendEvent(window, &canceled);
            }
            QVERIFY(!list->rootObject()
                         ->findChild<QQuickItem *>(QStringLiteral("trackDropIndicator"))
                         ->isVisible());
        }
        sequence.release(touchId, finish).commit(false);
        pressed = false;
        if (gesture == ReorderResult::ReleaseModel)
            grip->setTrackList(list->trackModel());
    };
    drag(result);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!runtime.documentBusy(before.documentId));
    auto reordered = original;
    reordered.move(from, to);
    auto expected = cancel ? original : reordered;
    QCOMPARE(trackIds(), expected);
    const auto verifyPresentation = [&] {
        const int index = int(trackIds().indexOf(original.at(from)));
        QVERIFY(index >= 0);
        const auto *track = context->m_appModel->tracks().at(index);
        auto *control = list->trackAt(index);
        QVERIFY(control);
        QCOMPARE(control->id(), track->id());
        QCOMPARE(control->name(), track->name());
        QQuickItem *label = nullptr;
        QTRY_VERIFY2((label = TestSupport::sidebarControl(list, index, QStringLiteral("trackIndex"))),
                     qPrintable(QStringLiteral("Track %1 at offset %2 inside %3")
                                    .arg(index + 1)
                                    .arg(list->scrollOffset())
                                    .arg(QDebug::toString(list->rootObject()->boundingRect()))));
        QCOMPARE(label->property("text").toString(), QLocale().toString(index + 1));
        const auto clip = TestSupport::trackClip(editor, movedClipId);
        QVERIFY(clip);
        QCOMPARE(clip->trackIndex(), index);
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

        drag(ReorderResult::ReleaseModel);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!runtime.documentBusy(before.documentId));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(trackIds(), original);
        QVERIFY(!historyManager->canUndo());
        drag(ReorderResult::Commit);
        if (QTest::currentTestFailed())
            return;
        expected = reordered;
        QCOMPARE(trackIds(), expected);
        verifyPresentation();
    }
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QTRY_COMPARE(list->currentRow(), to);
    const auto committed = TestSupport::projectSnapshot(*context->m_appModel);
    if (scrollToEdge) {
        QCoreApplication::processEvents();
        // Leave the limit so a stale drag timer cannot be hidden by scroll clamping.
        list->setScrollOffset(0);
        QSignalSpy continuedScrolling(list, &TrackListView::scrollOffsetChanged);
        QVERIFY(!continuedScrolling.wait(50));
    }
    historyManager->undo();
    QCOMPARE(trackIds(), original);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalProject);
    verifyPresentation();
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(trackIds(), expected);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), committed);
    if (!scrollToEdge)
        verifyPresentation();
    if (!(scrollToEdge && touch) || QTest::currentTestFailed())
        return;

    // A drag outside the reorder grip scrolls the tracks without moving one.
    list->setScrollOffset(0);
    const auto version = runtime.documentVersion();
    const auto contents = TestSupport::projectSnapshot(*context->m_appModel);
    auto gesture = QTest::touchEvent(&editor, touchDevice, false);
    const auto *root = list->rootObject();
    const auto start = root->mapToScene({120, root->height() - 55}).toPoint();
    const auto touchId = nextTouchId++;
    gesture.press(touchId, start).commit();
    gesture.move(touchId, start - QPoint(0, 32)).commit();
    gesture.move(touchId, start - QPoint(0, 120)).commit();
    gesture.release(touchId, start - QPoint(0, 120)).commit();
    const auto *canvas = editor.editor().canvas();
    QTRY_VERIFY(list->scrollOffset() > 30 &&
                qRound(list->scrollOffset()) == qRound(canvas->scrollOffset().y()));
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contents);
}

void EditorInteractionTests::lyricRuleDragPreservesEditsAndChangesPriority_data() {
    QTest::addColumn<bool>("tagger");
    QTest::addColumn<bool>("touch");
    QTest::addColumn<bool>("testCancel");
    QTest::newRow("splitter") << false << false << true;
    QTest::newRow("splitter-touch") << false << true << true;
    QTest::newRow("tagger") << true << false << false;
}

void EditorInteractionTests::lyricRuleDragPreservesEditsAndChangesPriority() {
    QFETCH(bool, tagger);
    QFETCH(bool, touch);
    QFETCH(bool, testCancel);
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
    const auto makeController = [tagger](QuickFormDialog &dialog) -> FillLyric::LyricRulePage * {
        if (tagger) {
            auto *page = new FillLyric::TaggerConfigTab(&dialog);
            page->loadFromOption(appOptions->fillLyric());
            return page;
        }
        auto *page = new FillLyric::SplitterConfigTab(&dialog);
        page->loadFromOption(appOptions->fillLyric());
        return page;
    };
    const QUrl sourceUrl(tagger ? QStringLiteral("qrc:/ui/TaggerRuleConfig.qml")
                                : QStringLiteral("qrc:/ui/SplitterRuleConfig.qml"));
    const auto showPage = [&](QuickFormDialog &dialog, FillLyric::LyricRulePage *editor) {
        dialog.setFormMargins({});
        auto *form = dialog.setFormSource(sourceUrl, {{"editor", QVariant::fromValue(editor)},
                                                    {"controlFont", QGuiApplication::font()}});
        dialog.resize(1000, 550);
        dialog.show();
        dialog.requestActivate();
        return form;
    };
    QuickFormDialog dialog;
    auto *page = makeController(dialog);
    auto *form = showPage(dialog, page);
    QTRY_VERIFY(dialog.isActive());
    const auto rowName = [](QQuickItem *form, int row) {
        auto *list = lyricRuleControl(form, QStringLiteral("lyricRuleList"));
        const auto *item = lyricRuleRow(list, row);
        return item ? item->property("ruleName").toString() : QString{};
    };
    const auto firstName = tagger ? QStringLiteral("eng") : QStringLiteral("First");
    const auto secondName = tagger ? QStringLiteral("jpn") : QStringLiteral("Second");
    QTRY_COMPARE(rowName(form, 0), firstName);
    QTRY_COMPARE(rowName(form, 1), secondName);
    const auto before = runtime.documentVersion();
    const auto beforeUndo = historyManager->nextUndoEntry();
    QSignalSpy applied(page, SIGNAL(configChanged()));
    QVERIFY(applied.isValid());
    auto *list = lyricRuleControl(form, QStringLiteral("lyricRuleList"));
    auto *handle = lyricRuleControl(lyricRuleRow(list, 0), QStringLiteral("lyricRuleDragHandle"));
    auto *target = lyricRuleRow(list, 1);
    auto *window = &dialog;
    QVERIFY(list && handle && target);
    const auto source = TestSupport::quickCenter(handle);
    QTest::mouseMove(window, source);
    QTest::mouseClick(window, Qt::LeftButton, {}, source);
    QTRY_COMPARE(list->property("currentIndex").toInt(), 0);
    auto *field = lyricRuleControl(form, tagger ? QStringLiteral("taggerEntryTag0")
                                              : QStringLiteral("splitterRulePatterns"));
    TestSupport::typeLyricRuleText(field, tagger ? QStringLiteral("edited")
                                               : QStringLiteral("(ab|zz)"));
    if (QTest::currentTestFailed())
        return;
    if (tagger) {
        const auto tagged = FillLyric::TextTagger::tag({"abc"});
        QCOMPARE(tagged.size(), size_t{1});
        QCOMPARE(tagged.front().language, std::string("eng"));
        QCOMPARE(tagged.front().tag, std::string("first"));
    } else {
        QCOMPARE(FillLyric::TextSplitter::split(std::string("abc")),
                 (std::vector<std::string>{"ab", "c"}));
    }

    const auto destination =
        target->mapToScene(QPointF(handle->width() / 2, target->height() - 3)).toPoint();
    auto *device = touch ? QTest::createTouchDevice() : nullptr;
    auto *indicator = lyricRuleControl(target, QStringLiteral("lyricRuleDropIndicator"));
    const auto drag = [&](bool cancel) {
        if (touch) {
            QTest::touchEvent(window, device).press(0, source);
            QTest::touchEvent(window, device).move(0, destination);
        } else {
            QTest::mouseMove(window, source);
            QTest::mousePress(window, Qt::LeftButton, {}, source);
            QTest::mouseMove(window, destination);
        }
        const auto releaseGesture = [&] {
            if (touch)
                QTest::touchEvent(window, device).release(0, destination);
            else
                QTest::mouseRelease(window, Qt::LeftButton, {}, destination);
        };
        const auto release = qScopeGuard(releaseGesture);
        QTRY_VERIFY(indicator && indicator->isVisible());
        QCOMPARE(rowName(form, 0), firstName);
        QCOMPARE(applied.size(), 0);
        if (cancel && touch) {
            QTouchEvent event(QEvent::TouchCancel, device);
            QApplication::sendEvent(window, &event);
        } else if (cancel) {
            QTest::keyClick(window, Qt::Key_Escape);
        }
    };
    if (testCancel) {
        drag(true);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!indicator->isVisible());
        QCOMPARE(rowName(form, 0), firstName);
        QCOMPARE(rowName(form, 1), secondName);
    }
    drag(false);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(rowName(form, 0), secondName);
    QCOMPARE(rowName(form, 1), firstName);
    QCOMPARE(applied.size(), 0);
    auto *apply = lyricRuleControl(form, QStringLiteral("applyLyricRules"));
    QVERIFY(apply);
    QTest::mouseClick(window, Qt::LeftButton, {}, TestSupport::quickCenter(apply));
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
    if (touch)
        return;
    dialog.close();
    QuickFormDialog reopenedDialog;
    auto *reopenedForm = showPage(reopenedDialog, makeController(reopenedDialog));
    QTRY_COMPARE(rowName(reopenedForm, 0), secondName);
    QTRY_COMPARE(rowName(reopenedForm, 1), firstName);
}
