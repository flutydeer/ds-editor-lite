#include "tst_application_gui.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/Common/TimelineItem.h"
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest/QTest>

void ApplicationGuiTests::timelineGesturesSeekAndCommitLoopEdits_data() {
    QTest::addColumn<bool>("leftEdge");
    QTest::newRow("resize-left") << true;
    QTest::newRow("resize-right") << false;
}

void ApplicationGuiTests::timelineGesturesSeekAndCommitLoopEdits() {
    QFETCH(bool, leftEdge);
    auto &runtime = *context->m_coreRuntime;
    const LoopSettings original(true, 480, 960);
    QVERIFY(runtime.playback().setLoop(commandContext(), original));
    historyManager->reset();
    QQuickWindow window;
    window.resize(960, 40);
    TimelineItem ruler(window.contentItem());
    ruler.setSize(window.size());
    ruler.setTimeRange(0, 3840);
    ruler.setQuantize(16);
    ruler.setCanEditLoop(true);
    window.show();
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto finishPendingEdit =
        qScopeGuard([&] { playbackController->commitLoopSettingsEdit(original); });
    const auto point = [&](const int tick, const int y) {
        return QPoint(qRound(tick * ruler.width() / 3840.0), y);
    };
    const auto moveWithLeftButton = [&](const QPoint &position) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position), QPointF(ruler.mapToGlobal(position)),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &move);
    };
    const auto enabledImage = window.grabWindow();
    QVERIFY(!enabledImage.isNull());
    QVERIFY(runtime.playback().setLoop(commandContext(), LoopSettings(false, 480, 960)));
    const auto disabledImage = window.grabWindow();
    QVERIFY(!disabledImage.isNull());
    const auto colorAt = [&](const QImage &image, const int y) {
        const auto logical = point(960, y);
        return image.pixelColor(qRound(qreal(logical.x()) * image.width() / ruler.width()),
                                qRound(qreal(logical.y()) * image.height() / ruler.height()));
    };
    QVERIFY(colorAt(enabledImage, 1) != colorAt(disabledImage, 1));
    QVERIFY(colorAt(enabledImage, 6) != colorAt(disabledImage, 6));
    QVERIFY(colorAt(disabledImage, 1) != colorAt(disabledImage, 6));
    QVERIFY(runtime.playback().setLoop(commandContext(), original));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point(960, qRound(ruler.height()) - 6));
    QCOMPARE(playbackController->position(), 960.0);
    QCOMPARE(playbackController->lastPosition(), 960.0);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    const auto seekY = qRound(ruler.height()) - 6;
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, point(960, seekY));
    moveWithLeftButton(point(1200, seekY));
    QCOMPARE(playbackController->position(), 1200.0);
    QCOMPARE(playbackController->lastPosition(), 1200.0);
    QCOMPARE(appStatus->loopSettings.get(), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    moveWithLeftButton(point(1440, seekY));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, point(1440, seekY));
    QCOMPARE(playbackController->position(), 1440.0);
    QCOMPARE(playbackController->lastPosition(), 1440.0);
    QCOMPARE(appStatus->loopSettings.get(), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(!editSessionManager->hasActiveTransaction());

    const LoopSettings moved(true, 960, 960);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, point(960, 5));
    moveWithLeftButton(point(1440, 5));
    QTRY_COMPARE(appStatus->loopSettings.get(), moved);
    ruler.setVisible(false);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, point(1440, 5));
    QCOMPARE(appStatus->loopSettings.get(), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    ruler.setVisible(true);

    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, point(960, 5));
    moveWithLeftButton(point(1440, 5));
    QCOMPARE(appStatus->loopSettings.get(), moved);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, point(1440, 5));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(appStatus->loopSettings.get(), moved);
    QVERIFY(historyManager->canUndo());

    const auto afterMove = runtime.documentVersion();
    const auto *undoEntry = historyManager->nextUndoEntry();
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point(1440, 5));
    QCOMPARE(runtime.documentVersion(), afterMove);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);

    const LoopSettings resized(true, leftEdge ? 480 : 960, 1440);
    const auto resizeStart = point(leftEdge ? moved.start : moved.end(), 5);
    const auto resizeEnd = point(leftEdge ? resized.start : resized.end(), 5);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, resizeStart);
    moveWithLeftButton(resizeEnd);
    QCOMPARE(appStatus->loopSettings.get(), resized);
    QCOMPARE(runtime.documentVersion(), afterMove);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, resizeEnd);
    QCOMPARE(runtime.documentVersion().revision, afterMove.revision + 1);
    const auto playback = runtime.playback().getPlayback(runtime.documentVersion().documentId);
    QVERIFY(playback);
    QCOMPARE(playback.get().loop, resized);
    historyManager->undo();
    QCOMPARE(appStatus->loopSettings.get(), moved);
    historyManager->undo();
    QCOMPARE(appStatus->loopSettings.get(), original);
    QVERIFY(!historyManager->canUndo());

    if (leftEdge) {
        const QPointF origin(6.25, 0.5);
        ruler.setPosition(origin);
        ruler.setSize({window.width() - 14.0, ruler.height()});
        ruler.setPlaybackPosition(-480);
        const auto backdrop = window.grabWindow().convertToFormat(QImage::Format_RGB32);
        QVERIFY(!backdrop.isNull());
        const auto dpr = window.effectiveDevicePixelRatio();
        const auto physical = [dpr](QRectF rect) {
            return QRectF(rect.topLeft() * dpr, rect.size() * dpr).toAlignedRect();
        };
        const auto rulerPixels = physical({origin, ruler.size()});
        const double centerX = ruler.width() / 2 + 0.25;
        QImage centeredPlayhead;
        for (const double x : {-0.25, centerX, ruler.width() - 0.25}) {
            ruler.setPlaybackPosition(x * 3840 / ruler.width());
            const auto frame = window.grabWindow().convertToFormat(QImage::Format_RGB32);
            QCOMPARE(frame.size(), backdrop.size());
            QRect changed;
            for (int y = 0; y < frame.height(); ++y) {
                for (int column = 0; column < frame.width(); ++column) {
                    if (frame.pixel(column, y) != backdrop.pixel(column, y))
                        changed |= QRect(column, y, 1, 1);
                }
            }
            QVERIFY(!changed.isEmpty());
            QVERIFY(rulerPixels.contains(changed));
            const auto markerArea = physical(
                {origin + QPointF(x - 8, ruler.height() - 16), QSizeF(16, 16)});
            QVERIFY(markerArea.contains(changed));
            const auto anchor = qRound((origin.x() + x) * dpr);
            QVERIFY(changed.left() <= anchor + 1 && changed.right() >= anchor - 1);
            if (x == centerX)
                centeredPlayhead = frame;
        }
        ruler.setVisible(false);
        ruler.setTimeRange(480, 480);
        ruler.setPlaybackPosition(centerX * 3840 / ruler.width());
        ruler.setTimeRange(0, 3840);
        ruler.setVisible(true);
        QCOMPARE(window.grabWindow().convertToFormat(QImage::Format_RGB32), centeredPlayhead);
    }
}
