#include "tst_application_gui.h"
#include "QuickParameterInputs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "Model/Utils/ParamUtils.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorGraphicsView.h"
#include "UI/Views/ClipEditor/ParamEditor/SpeakerMixEditorView.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTimer>
#include <QImage>
#include <QQuickItemGrabResult>
#include <QWindow>
#include <QtTest/QTest>

namespace {
    void showSpeakerMixPanel(ParamEditorView &panel, SingingClip *clip) {
        panel.setDataContext(clip);
        panel.resize(900, 360);
        panel.show();
        panel.activateWindow();
        QTRY_VERIFY(panel.isActiveWindow());
        auto *foreground = ParameterInputs::find(panel, "cbForegroundParam");
        QVERIFY(foreground);
        ParameterInputs::choose(panel, *foreground, paramUtils->nameFromType(ParamInfo::SpeakerMix));
        QCOMPARE(panel.viewState().foreground, ParamInfo::SpeakerMix);
    }

    QPoint speakerMixPoint(ParamEditorGraphicsView &graphics, int tick, double heightRatio) {
        const auto visible = graphics.visibleRect();
        const auto ratio =
            (tick - graphics.startTick()) / (graphics.endTick() - graphics.startTick());
        auto *mix = graphics.speakerMixView();
        const auto y = mix->mapToScene(QPointF(0, mix->height() * heightRatio)).y();
        return graphics.mapFromScene(QPointF(visible.left() + ratio * visible.width(), y));
    }

    void movePressedMouse(QWidget &viewport, const QPoint &position,
                          Qt::KeyboardModifiers modifiers = {}) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position),
                         QPointF(viewport.mapToGlobal(position)), Qt::NoButton, Qt::LeftButton,
                         modifiers);
        QApplication::sendEvent(&viewport, &move);
    }

    void seedDynamicMix(Automation::CoreRuntime &runtime, const Automation::CommandContext &command,
                        SingingClip &clip) {
        const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
        const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
        const SingerInfo singer(
            {QStringLiteral("mix"), QStringLiteral("gui"), QVersionNumber(1, 0)},
            QStringLiteral("Mix"), {bright, warm});
        SpeakerMixModel::SpeakerMixData mix;
        mix.mode = SpeakerMixModel::SingerSourceMode::DynamicMix;
        mix.sources = {{bright}, {warm}};
        mix.fixedWeights = {0.5};
        mix.dynamicKeyframes = {
            {0,   {0.5} },
            {480, {0.25}},
            {960, {0.75}}
        };
        QVERIFY(runtime.parameters().applyClipSpeakerMix(command, Automation::ClipId(clip.id()),
                                                         singer, bright, mix));
    }
}

void ApplicationGuiTests::dynamicSpeakerMixGesturesPreserveIdentityAndUndo_data() {
    QTest::addColumn<bool>("proportionalDrag");
    QTest::newRow("adjacent-speakers") << false;
    QTest::newRow("alt-preserves-speaker-group-ratio") << true;
}

void ApplicationGuiTests::dynamicSpeakerMixGesturesPreserveIdentityAndUndo() {
    QFETCH(bool, proportionalDrag);
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    const SpeakerInfo soft(QStringLiteral("soft"), QStringLiteral("Soft"));
    const QList<SpeakerInfo> speakers = proportionalDrag ? QList<SpeakerInfo>{bright, warm, soft}
                                                         : QList<SpeakerInfo>{bright, warm};
    const SingerInfo singer({QStringLiteral("mix"), QStringLiteral("gui"), QVersionNumber(1, 0)},
                            QStringLiteral("Mix"), speakers);
    SpeakerMixModel::SpeakerMixData fixed;
    fixed.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
    fixed.sources = {{bright}, {warm}};
    if (proportionalDrag)
        fixed.sources.append({soft});
    fixed.fixedWeights = proportionalDrag ? QVector<double>{0.2, 0.3} : QVector<double>{0.5};
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.parameters().applyClipSpeakerMix(
        commandContext(), Automation::ClipId(singingClip->id()), singer, bright, fixed));
    ParamEditorView panel;
    const auto detach = qScopeGuard([&] { panel.setDataContext(nullptr); });
    showSpeakerMixPanel(panel, singingClip);
    if (QTest::currentTestFailed())
        return;
    auto *empty = ParameterInputs::find(panel, "speakerMixEmptyState");
    QVERIFY(empty);
    QTRY_VERIFY(empty->isVisible());
    auto *enable = ParameterInputs::find(empty, "parameterEmptyStateAction");
    QVERIFY(enable);
    ParameterInputs::click(panel, *enable);
    QTRY_VERIFY(!empty->isVisible());
    QCOMPARE(singingClip->speakerMixData().mode, SpeakerMixModel::SingerSourceMode::DynamicMix);
    auto *graphics = panel.graphicsView();
    auto *mix = graphics->speakerMixView();
    QVERIFY(mix);
    QTRY_VERIFY(mix->isVisible() && mix->height() > 200);
    QVERIFY(mix->isEditable());
    QVERIFY(graphics->setViewportScale(1.0, 1.0));
    graphics->setViewportStartTick(0);
    historyManager->reset();
    const auto initial = singingClip->speakerMixData();
    QCOMPARE(initial.dynamicKeyframes.size(), 1);
    const auto anchorId = initial.dynamicKeyframes.first().id;
    QCOMPARE(mix->workingMixData(), initial);
    QCOMPARE(mix->committedMixData(), initial);
    QSignalSpy commits(mix, &SpeakerMixEditorView::speakerMixEdited);

    const auto point = [&](const int tick, const double heightRatio) {
        return speakerMixPoint(*graphics, tick, heightRatio);
    };
    const auto dragTo = [&](const QPoint &position, Qt::KeyboardModifiers modifiers = {}) {
        movePressedMouse(*graphics->viewport(), position, modifiers);
    };
    const auto addPoint = point(480, 0.5);
    QVERIFY(graphics->viewport()->rect().contains(addPoint));
    QTest::mouseClick(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, addPoint);
    QTest::mouseDClick(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, addPoint);
    QTest::mouseRelease(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, addPoint);
    QCOMPARE(commits.size(), 1);
    const auto afterAdd = singingClip->speakerMixData();
    QCOMPARE(afterAdd.dynamicKeyframes.size(), 2);
    QCOMPARE(afterAdd.dynamicKeyframes.first().id, anchorId);
    const auto added = afterAdd.dynamicKeyframes.last();
    QVERIFY(added.id != anchorId);
    QCOMPARE(added.weights, initial.dynamicKeyframes.first().weights);

    const auto beforeNoOp = runtime.documentVersion();
    QTest::mouseClick(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, point(added.tick, 0.9));
    QCOMPARE(runtime.documentVersion(), beforeNoOp);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(mix->workingMixData(), afterAdd);

    const auto movedPoint = point(960, 0.9);
    QTest::mousePress(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, point(added.tick, 0.9));
    dragTo(movedPoint);
    const auto timePreview = mix->workingMixData();
    QVERIFY(timePreview.dynamicKeyframes.last().tick > added.tick);
    QCOMPARE(timePreview.dynamicKeyframes.last().id, added.id);
    QCOMPARE(singingClip->speakerMixData(), afterAdd);
    QTest::mouseRelease(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, movedPoint);
    QCOMPARE(commits.size(), 2);
    const auto afterMove = singingClip->speakerMixData();
    QCOMPARE(afterMove, timePreview);
    QCOMPARE(afterMove.dynamicKeyframes.first().id, anchorId);

    const auto tick = afterMove.dynamicKeyframes.last().tick;
    const auto split = point(tick, 0.5);
    const auto changedWeight = point(tick, 0.75);
    const auto beforeCancel = runtime.documentVersion();
    const auto *undoEntry = historyManager->nextUndoEntry();
    const auto modifiers = proportionalDrag ? Qt::AltModifier : Qt::NoModifier;
    const auto releaseModifier = qScopeGuard([&] {
        if (proportionalDrag)
            QTest::keyRelease(graphics, Qt::Key_Alt);
    });
    QTest::mousePress(graphics->viewport(), Qt::LeftButton, modifiers, split);
    dragTo(changedWeight, modifiers);
    QVERIFY(mix->workingMixData().dynamicKeyframes.last().weights.first() > added.weights.first());
    QCOMPARE(singingClip->speakerMixData(), afterMove);
    QTest::keyClick(graphics, Qt::Key_Escape);
    QTest::mouseRelease(graphics->viewport(), Qt::LeftButton, modifiers, changedWeight);
    QCOMPARE(runtime.documentVersion(), beforeCancel);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);
    QCOMPARE(mix->workingMixData(), afterMove);
    QCOMPARE(commits.size(), 2);

    QTest::mousePress(graphics->viewport(), Qt::LeftButton, modifiers, split);
    dragTo(changedWeight, modifiers);
    const auto weightPreview = mix->workingMixData();
    QTest::mouseRelease(graphics->viewport(), Qt::LeftButton, modifiers, changedWeight);
    QCOMPARE(commits.size(), 3);
    QCOMPARE(singingClip->speakerMixData(), weightPreview);
    QCOMPARE(weightPreview.dynamicKeyframes.last().id, added.id);
    QCOMPARE(weightPreview.dynamicKeyframes.first().id, anchorId);
    const auto weights = weightPreview.dynamicKeyframes.last().weights;
    QVERIFY(weights.first() > added.weights.first());
    if (proportionalDrag) {
        QCOMPARE(weights.size(), 2);
        QVERIFY(qAbs(weights[0] * added.weights[1] - weights[1] * added.weights[0]) < 1e-9);
        QVERIFY(weights[0] + weights[1] > added.weights[0] + added.weights[1]);
        QCOMPARE(weightPreview.dynamicKeyframes.first(), initial.dynamicKeyframes.first());
    }

    historyManager->undo();
    QCOMPARE(singingClip->speakerMixData(), afterMove);
    QCOMPARE(mix->workingMixData(), afterMove);
    historyManager->undo();
    QCOMPARE(singingClip->speakerMixData(), afterAdd);
    historyManager->undo();
    QCOMPARE(singingClip->speakerMixData(), initial);
    QCOMPARE(mix->workingMixData(), initial);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::dynamicSpeakerMixRangeDeletionAndContextMenu() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    seedDynamicMix(runtime, commandContext(), *singingClip);
    if (QTest::currentTestFailed())
        return;
    ParamEditorView panel;
    const auto detach = qScopeGuard([&] { panel.setDataContext(nullptr); });
    showSpeakerMixPanel(panel, singingClip);
    if (QTest::currentTestFailed())
        return;
    auto *graphics = panel.graphicsView();
    auto *mix = graphics->speakerMixView();
    QVERIFY(graphics->setViewportScale(1.0, 1.0));
    graphics->setViewportStartTick(0);
    QTRY_VERIFY(mix->isVisible() && mix->height() > 200);
    const auto initial = singingClip->speakerMixData();
    const auto anchor = initial.dynamicKeyframes.first();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    QSignalSpy commits(mix, &SpeakerMixEditorView::speakerMixEdited);

    const auto selectFrom = speakerMixPoint(*graphics, 200, 0.9);
    const auto selectTo = speakerMixPoint(*graphics, 1200, 0.1);
    QVERIFY(graphics->viewport()->rect().contains(selectFrom));
    QVERIFY(graphics->viewport()->rect().contains(selectTo));
    const auto hover = [&](const QPoint &point) {
        auto *viewport = graphics->viewport();
        QMouseEvent move(QEvent::MouseMove, point, viewport->mapToGlobal(point), Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &move);
    };
    const auto captureMix = [&]() -> QImage {
        const auto frame = mix->grabToImage();
        if (!frame)
            return {};
        QSignalSpy ready(frame.get(), &QQuickItemGrabResult::ready);
        if (!QTest::qWaitFor([&] { return !ready.isEmpty(); }))
            return {};
        return frame->image();
    };
    const auto changedFrom = [&](const QImage &baseline) {
        const auto frame = captureMix();
        return !frame.isNull() && frame != baseline;
    };
    hover(selectFrom);
    const auto beforeSelection = captureMix();
    QVERIFY(!beforeSelection.isNull());
    hover(speakerMixPoint(*graphics, 480, 0.5));
    QTRY_VERIFY(changedFrom(beforeSelection));
    hover(selectFrom);
    QTest::mousePress(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, selectFrom);
    QTRY_COMPARE(captureMix(), beforeSelection);
    movePressedMouse(*graphics->viewport(), selectTo);
    QTRY_VERIFY(changedFrom(beforeSelection));
    QCOMPARE(singingClip->speakerMixData(), initial);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(commits.isEmpty());
    QVERIFY(!historyManager->canUndo());
    QTest::keyClick(graphics, Qt::Key_Escape);
    QTest::mouseRelease(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, selectTo);
    hover(selectFrom);
    QTRY_COMPARE(captureMix(), beforeSelection);
    QCOMPARE(mix->workingMixData(), initial);
    QTest::keyClick(graphics, Qt::Key_Delete);
    QCOMPARE(singingClip->speakerMixData(), initial);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(commits.isEmpty());
    QVERIFY(!historyManager->canUndo());

    QTest::mousePress(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, selectFrom);
    movePressedMouse(*graphics->viewport(), selectTo);
    QTest::mouseRelease(graphics->viewport(), Qt::LeftButton, Qt::NoModifier, selectTo);
    QCOMPARE(singingClip->speakerMixData(), initial);
    QCOMPARE(runtime.documentVersion(), before);
    QTest::keyClick(graphics, Qt::Key_Delete);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(singingClip->speakerMixData().dynamicKeyframes,
             QVector<SpeakerMixModel::SpeakerMixKeyframe>{anchor});
    QCOMPARE(mix->workingMixData(), singingClip->speakerMixData());
    historyManager->undo();
    QCOMPARE(singingClip->speakerMixData(), initial);
    QCOMPARE(mix->workingMixData(), initial);
    QVERIFY(!historyManager->canUndo());

    const auto deleteFromMenu = [&](int tick, bool enabled) {
        const auto position = speakerMixPoint(*graphics, tick, 0.5);
        QVERIFY(graphics->viewport()->rect().contains(position));
        bool opened = false;
        QTimer select;
        select.setSingleShot(true);
        QObject::connect(&select, &QTimer::timeout, graphics, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            const auto close = qScopeGuard([&] { menu->close(); });
            QAction *remove = nullptr;
            for (auto *action : menu->actions()) {
                if (action->text() == SpeakerMixEditorView::tr("Delete"))
                    remove = action;
            }
            QVERIFY(remove);
            QCOMPARE(remove->isEnabled(), enabled);
            opened = true;
            if (enabled)
                QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier,
                                  menu->actionGeometry(remove).center());
        });
        select.start(0);
        QContextMenuEvent event(QContextMenuEvent::Mouse, position,
                                graphics->viewport()->mapToGlobal(position));
        QApplication::sendEvent(graphics->viewport(), &event);
        select.stop();
        QVERIFY(opened);
    };
    deleteFromMenu(480, true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(commits.size(), 2);
    QCOMPARE(
        singingClip->speakerMixData().dynamicKeyframes,
        (QVector<SpeakerMixModel::SpeakerMixKeyframe>{anchor, initial.dynamicKeyframes.last()}));
    historyManager->undo();
    QCOMPARE(mix->workingMixData(), initial);
    const auto afterUndo = runtime.documentVersion();
    deleteFromMenu(0, false);
    if (QTest::currentTestFailed())
        return;
    QTest::mouseClick(graphics->viewport(), Qt::LeftButton, Qt::NoModifier,
                      speakerMixPoint(*graphics, 0, 0.5));
    QTest::keyClick(graphics, Qt::Key_Delete);
    QCOMPARE(runtime.documentVersion(), afterUndo);
    QCOMPARE(singingClip->speakerMixData(), initial);
    QCOMPARE(commits.size(), 2);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::dynamicSpeakerMixNavigationUsesProjectTime_data() {
    QTest::addColumn<int>("clipStart");
    QTest::newRow("project-start") << 0;
    QTest::newRow("later-clip") << 1920;
}

void ApplicationGuiTests::dynamicSpeakerMixBypassAndStopFollowToolbarInputs() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    seedDynamicMix(runtime, commandContext(), *singingClip);
    if (QTest::currentTestFailed())
        return;
    ParamEditorView panel;
    const auto detach = qScopeGuard([&] { panel.setDataContext(nullptr); });
    showSpeakerMixPanel(panel, singingClip);
    if (QTest::currentTestFailed())
        return;
    auto *toggle = ParameterInputs::find(panel, "btnDynamicMixBypassToggle");
    auto *stop = ParameterInputs::find(panel, "btnStopDynamicMix");
    auto *empty = ParameterInputs::find(panel, "speakerMixEmptyState");
    auto *mix = panel.graphicsView()->speakerMixView();
    QVERIFY(toggle && stop && empty && mix);
    QTRY_VERIFY(toggle->isVisible() && stop->isVisible());
    const auto original = singingClip->speakerMixData();
    historyManager->reset();
    ParameterInputs::click(panel, *toggle);
    QVERIFY(toggle->property("checked").toBool());
    QVERIFY(singingClip->speakerMixData().dynamicBypassed);
    QCOMPARE(singingClip->speakerMixData().dynamicKeyframes, original.dynamicKeyframes);
    QCOMPARE(mix->workingMixData(), singingClip->speakerMixData());
    ParameterInputs::click(panel, *toggle);
    QVERIFY(!toggle->property("checked").toBool());
    QCOMPARE(singingClip->speakerMixData(), original);
    historyManager->undo();
    QVERIFY(toggle->property("checked").toBool());
    QVERIFY(singingClip->speakerMixData().dynamicBypassed);
    historyManager->undo();
    QVERIFY(!toggle->property("checked").toBool());
    QCOMPARE(singingClip->speakerMixData(), original);
    QVERIFY(!historyManager->canUndo());

    for (bool accept : {false, true}) {
        const auto before = runtime.documentVersion();
        bool answered = false;
        QTimer answer;
        QObject::connect(&answer, &QTimer::timeout, &panel, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!modal)
                return;
            answer.stop();
            const auto reject = qScopeGuard([&] { modal->reject(); });
            auto *dialog = qobject_cast<MessageDialog *>(modal);
            QVERIFY(dialog);
            const auto text =
                accept ? ParamEditorView::tr("停止使用动态混合") : ParamEditorView::tr("取消");
            Button *choice = nullptr;
            for (auto *button : dialog->findChildren<Button *>()) {
                if (button->text() == text)
                    choice = button;
            }
            QVERIFY(choice);
            QTest::mouseClick(choice, Qt::LeftButton);
            answered = true;
        });
        answer.start(10);
        ParameterInputs::click(panel, *stop);
        answer.stop();
        QVERIFY(answered);
        if (!accept) {
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(singingClip->speakerMixData(), original);
            QVERIFY(!historyManager->canUndo());
            continue;
        }
        const auto stopped = singingClip->speakerMixData();
        QCOMPARE(stopped.mode, SpeakerMixModel::SingerSourceMode::FixedMix);
        QVERIFY(stopped.dynamicKeyframes.isEmpty());
        QVERIFY(!stopped.dynamicBypassed);
        QCOMPARE(stopped.sources, original.sources);
        QCOMPARE(stopped.fixedWeights, original.dynamicKeyframes.first().weights);
        QTRY_VERIFY(empty->isVisible());
        QVERIFY(!stop->isVisible());
        QVERIFY(!toggle->isVisible());
        QVERIFY(!mix->isEditable());
        historyManager->undo();
        QCOMPARE(singingClip->speakerMixData(), original);
        QCOMPARE(mix->workingMixData(), original);
        QTRY_VERIFY(!empty->isVisible() && stop->isVisible() && toggle->isVisible());
        QVERIFY(mix->isEditable());
        QVERIFY(!historyManager->canUndo());
    }
}

void ApplicationGuiTests::dynamicSpeakerMixNavigationUsesProjectTime() {
    QFETCH(int, clipStart);
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    singingClip->setStart(clipStart);
    auto &runtime = *context->m_coreRuntime;
    seedDynamicMix(runtime, commandContext(), *singingClip);
    if (QTest::currentTestFailed())
        return;
    ParamEditorView panel;
    const auto detach = qScopeGuard([&] { panel.setDataContext(nullptr); });
    showSpeakerMixPanel(panel, singingClip);
    if (QTest::currentTestFailed())
        return;
    auto *previous = ParameterInputs::find(panel, "btnPrevKeyframe");
    auto *next = ParameterInputs::find(panel, "btnNextKeyframe");
    QVERIFY(previous && next);
    QTRY_VERIFY(previous->isVisible() && next->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto mix = singingClip->speakerMixData();
    QVERIFY(runtime.playback().setPosition(commandContext(), clipStart));
    ParameterInputs::click(panel, *next);
    QCOMPARE(playbackController->position(), clipStart + 480.0);
    QTRY_VERIFY(panel.graphicsView()->startTick() <= clipStart + 480.0 &&
                panel.graphicsView()->endTick() >= clipStart + 480.0);
    ParameterInputs::click(panel, *next);
    QCOMPARE(playbackController->position(), clipStart + 960.0);
    ParameterInputs::click(panel, *next);
    QCOMPARE(playbackController->position(), clipStart + 960.0);
    ParameterInputs::click(panel, *previous);
    QCOMPARE(playbackController->position(), clipStart + 480.0);
    ParameterInputs::click(panel, *previous);
    QCOMPARE(playbackController->position(), double(clipStart));
    ParameterInputs::click(panel, *previous);
    QCOMPARE(playbackController->position(), double(clipStart));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(singingClip->speakerMixData(), mix);
    QVERIFY(!historyManager->canUndo());
}
