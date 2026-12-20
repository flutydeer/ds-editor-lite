#include "tst_application_gui.h"
#include <QQuickItem>

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Dialogs/Timeline/EditTimeSignatureDialog.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneActions.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/WindowDialogs.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QtTest/QTest>

void ApplicationGuiTests::timelineLaneInputsEditAndRemoveMarkers_data() {
    QTest::addColumn<bool>("timeSignature");
    QTest::newRow("tempo") << false;
    QTest::newRow("time-signature") << true;
}

void ApplicationGuiTests::timelineLaneInputsEditAndRemoveMarkers() {
    QFETCH(bool, timeSignature);
    auto &runtime = *context->m_coreRuntime;
    auto *model = context->m_appModel;
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, 120));
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 0, 4, 4));
    QQuickWindow window;
    window.resize(820, 420);
    const auto kind = timeSignature ? InfoLaneItem::Kind::TimeSignature : InfoLaneItem::Kind::Tempo;
    auto *lane = new InfoLaneItem(kind, window.contentItem());
    lane->setPosition({10, 8});
    lane->setSize({800, 32});
    lane->setTimeRange(0, 9600);
    bindInfoLaneActions(*lane, kind);
    window.show();
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    historyManager->reset();
    const auto original = TestSupport::projectSnapshot(*model);
    const auto before = runtime.documentVersion();
    const QPoint blank(qRound(3840.0 / 9600 * lane->width()), lane->height() / 2);
    const QPoint marker = blank + QPoint(8, 0);

    enum class Completion { Close, Cancel, Accept };
    const auto editAt = [&](const QPoint &position, Completion completion, int value) {
        const auto scene = lane->mapToScene(position).toPoint();
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, scene);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, scene);
        QPointer<OKCancelDialog> dialog;
        QTRY_VERIFY((dialog = TestSupport::visibleDialogForWindow<OKCancelDialog>(window)));
        QVERIFY(QTest::qWaitForWindowExposed(dialog));
        QCOMPARE(dialog->modality(), Qt::WindowModal);
        QCOMPARE(WindowDialogs::blockingWindow(window), dialog.data());
        if (completion == Completion::Close) {
            QVERIFY(dialog->close());
        } else {
            auto *form = dialog->formItem();
            QVERIFY(form);
            const auto enterNumber = [&](const QString &name, const QString &expression) {
                auto *field = form->findChild<QQuickItem *>(name);
                QVERIFY(field);
                QTest::mouseClick(dialog, Qt::LeftButton, {},
                                  field->mapToScene(QPointF(12, field->height() / 2)).toPoint());
                QTRY_VERIFY(field->hasActiveFocus());
                QApplication::clipboard()->setText(expression);
                QTest::keySequence(dialog, QKeySequence::SelectAll);
                QTest::keySequence(dialog, QKeySequence::Paste);
                QCOMPARE(field->property("text").toString(), expression);
                QTest::keyClick(dialog, Qt::Key_Tab);
            };
            if (timeSignature) {
                QVERIFY(qobject_cast<EditTimeSignatureDialog *>(dialog.data()));
                auto *preset = form->findChild<QQuickItem *>(QStringLiteral("preset6_8"));
                QTRY_VERIFY(preset && form->contains(
                    preset->mapToItem(form, preset->boundingRect().center())));
                enterNumber(QStringLiteral("spinNumerator"), QStringLiteral("%1+1").arg(value - 1));
                auto *denominator =
                    form->findChild<QQuickItem *>(QStringLiteral("cbDenominator"));
                QVERIFY(denominator && denominator->hasActiveFocus());
                QTest::keyClick(dialog, Qt::Key_Home);
                for (int i = 0; i < 3; ++i)
                    QTest::keyClick(dialog, Qt::Key_Down);
                QCOMPARE(QLocale().toInt(denominator->property("displayText").toString()), 8);
            } else {
                QVERIFY(qobject_cast<EditTempoDialog *>(dialog.data()));
                // The header reports the point's musical position, not its raw tick.
                QCOMPARE(dialog->description(), QStringLiteral("003:01:000"));
                enterNumber(QStringLiteral("spinTempo"), QStringLiteral("%1*2").arg(value / 2));
            }
            auto label = completion == Completion::Accept ? OKCancelDialog::tr("&OK")
                                                         : OKCancelDialog::tr("&Cancel");
            QVERIFY(TestSupport::clickDialogButton(*dialog, label.remove(u'&')));
        }
        QTRY_VERIFY(!dialog || !dialog->isVisible());
        QVERIFY(!WindowDialogs::blocks(window));
    };
    const int createdValue = timeSignature ? 6 : 150;
    const int editedValue = timeSignature ? 5 : 90;
    const auto checkMarker = [&](int value) {
        const auto &timeline = model->timeline();
        if (timeSignature) {
            QCOMPARE(timeline.timeSignatures(), QList<TimeSignature>({
                                                    {0, 4,     4},
                                                    {2, value, 8}
            }));
            QCOMPARE(timeline.tempos(), QList<Tempo>({
                                            {0, 120}
            }));
        } else {
            QCOMPARE(timeline.tempos(), QList<Tempo>({
                                            {0,    120          },
                                            {3840, double(value)}
            }));
            QCOMPARE(timeline.timeSignatures(), QList<TimeSignature>({
                                                    {0, 4, 4}
            }));
        }
    };
    for (const auto completion : {Completion::Close, Completion::Cancel}) {
        editAt(blank, completion, createdValue);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*model), original);
        QVERIFY(!historyManager->canUndo());
    }
    editAt(blank, Completion::Accept, createdValue);
    if (QTest::currentTestFailed())
        return;
    checkMarker(createdValue);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    editAt(marker, Completion::Accept, editedValue);
    if (QTest::currentTestFailed())
        return;
    checkMarker(editedValue);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    const auto removeAt = [&](const QPoint &position, bool allowed) {
        const auto scene = lane->mapToScene(position).toPoint();
        QContextMenuEvent menu(QContextMenuEvent::Mouse, scene, window.mapToGlobal(scene));
        QApplication::sendEvent(&window, &menu);
        const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *popup = nullptr;
        QTRY_VERIFY((popup = TestSupport::editorContextMenu()));
        const auto label =
            timeSignature
                ? QCoreApplication::translate("TimeSignatureLaneView", "Remove Time Signature")
                : QCoreApplication::translate("TempoLaneView", "Remove Tempo");
        auto *remove = TestSupport::editorContextAction(*popup, label);
        QVERIFY(remove);
        QCOMPARE(remove->isEnabled(), allowed);
        if (allowed)
            TestSupport::clickEditorContextAction(remove);
        else
            TestSupport::dismissEditorContextMenu();
    };
    const auto beforeProtected = runtime.documentVersion();
    removeAt(QPoint(8, lane->height() / 2), false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), beforeProtected);
    checkMarker(editedValue);
    removeAt(marker, true);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(runtime.documentVersion().revision, before.revision + 3);
    QCOMPARE(TestSupport::projectSnapshot(*model), original);
    QVERIFY(runtime.history().undo(commandContext()));
    checkMarker(editedValue);
    QVERIFY(runtime.history().undo(commandContext()));
    checkMarker(createdValue);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*model), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::tempoDialogReportsTheBarBeatTickPosition() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 0, 4, 4));
    QVERIFY(runtime.timeline().setTimeSignature(commandContext(), 1, 3, 4));
    const auto messageOf = [](const int tick) {
        const EditTempoDialog dialog(tick, 120.0);
        return dialog.description();
    };
    // The anchor point reads 1-based, exactly like the transport timecode.
    QCOMPARE(messageOf(0), QStringLiteral("001:01:000"));
    // Bar 0 is 4/4 (1920 ticks) and bar 1 is 3/4 (1440 ticks), so this tick lands
    // on the second bar of the 3/4 section. A fixed 4/4 conversion would print
    // "003:01:096" here.
    QCOMPARE(messageOf(3936), QStringLiteral("003:02:096"));
}

void ApplicationGuiTests::timeAxisLaneStepKeepsLabelsApartAcrossTempos() {
    // A slow run, then a faster stretch whose first division lands 40px after the
    // last slow label: that division keeps its tick line and gives up its label,
    // because two labels that close would overlap.
    Timeline timeline;
    timeline.setTempos({
        {0,    60.0 },
        {1680, 200.0}
    });
    InfoLaneItem lane(InfoLaneItem::Kind::Seconds);
    lane.setTimeline(timeline);
    lane.setSize({800, 28});
    lane.setTimeRange(0, 4800);

    const auto divisions = lane.divisionsInView(lane.width());
    QVERIFY(!divisions.isEmpty());

    auto labels = 0;
    auto dropped = 0;
    auto lastLabelX = 0.0;
    for (const auto &division : divisions) {
        if (!division.labeled) {
            ++dropped;
            continue;
        }
        if (labels++ > 0) {
            // 64px is the documented minimum spacing between two labels.
            QVERIFY2(division.x - lastLabelX >= 64.0 - 0.5,
                     qPrintable(QStringLiteral("labels %1px apart at %2ms")
                                    .arg(division.x - lastLabelX)
                                    .arg(division.milliseconds)));
        }
        lastLabelX = division.x;
    }
    QVERIFY(labels > 3);
    QCOMPARE(dropped, 1);
}

void ApplicationGuiTests::timeAxisLaneDividesEachTempoSegmentAtItsOwnStep() {
    // A slow run followed by a long fast stretch. Dividing the whole window at the
    // slow region's step would leave the fast labels 320px apart, so each
    // constant-tempo run picks the step its own density allows.
    Timeline timeline;
    timeline.setTempos({
        {0,    60.0 },
        {1920, 240.0}
    });
    InfoLaneItem lane(InfoLaneItem::Kind::Seconds);
    lane.setTimeline(timeline);
    lane.setSize({800, 28});
    lane.setTimeRange(0, 9600);

    const auto seamMs = timeline.tickToMs(1920.0);
    auto slowStep = 0.0;
    auto fastStep = 0.0;
    const auto divisions = lane.divisionsInView(lane.width());
    for (qsizetype index = 1; index < divisions.size(); ++index) {
        const auto &previous = divisions.at(index - 1);
        const auto &current = divisions.at(index);
        if (!previous.labeled || !current.labeled)
            continue;
        if (current.milliseconds <= seamMs)
            slowStep = current.milliseconds - previous.milliseconds;
        else if (previous.milliseconds >= seamMs)
            fastStep = current.milliseconds - previous.milliseconds;
    }
    QVERIFY2(slowStep > 0, "the slow region has no labeled pair");
    QVERIFY2(fastStep > 0, "the fast region has no labeled pair");
    // The step follows the local tempo, so the fast region divides finer than the
    // slow one instead of inheriting its step.
    QVERIFY2(fastStep < slowStep,
             qPrintable(QStringLiteral("fast step %1ms is not finer than slow step %2ms")
                            .arg(fastStep)
                            .arg(slowStep)));

    // Pixel densities derived from the geometry alone: each region maps linearly
    // onto its share of the row width.
    const auto slowPixelsPerMs =
        lane.width() * 1920.0 / 9600.0 / (seamMs - timeline.tickToMs(0.0));
    const auto fastPixelsPerMs = lane.width() * (9600.0 - 1920.0) / 9600.0 /
                                 (timeline.tickToMs(9600.0) - seamMs);
    QVERIFY2(slowStep * slowPixelsPerMs >= 64.0 - 0.5,
             qPrintable(QStringLiteral("slow step %1ms leaves %2px between labels")
                            .arg(slowStep)
                            .arg(slowStep * slowPixelsPerMs)));
    QVERIFY2(fastStep * fastPixelsPerMs >= 64.0 - 0.5,
             qPrintable(QStringLiteral("fast step %1ms leaves %2px between labels")
                            .arg(fastStep)
                            .arg(fastStep * fastPixelsPerMs)));
    // The finest step that fits, not merely a finer one: the fast labels stay
    // within twice the minimum spacing instead of drifting far apart.
    QVERIFY2(fastStep * fastPixelsPerMs <= 128.0,
             qPrintable(QStringLiteral("fast step %1ms leaves %2px between labels")
                            .arg(fastStep)
                            .arg(fastStep * fastPixelsPerMs)));
}
