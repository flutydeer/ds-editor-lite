#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"
#include "TransportInput.h"
#include "UI/Views/MainTitleBar/MainMenuPopupPresenter.h"
#include "UI/Views/MainTitleBar/TempoComboBox.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Views/TrackEditor/TrackEditorContextMenuController.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"

#include <QCursor>
#include <QElapsedTimer>
#include <QPlatformSurfaceEvent>
#include <QScopeGuard>
#include <atomic>

#ifdef Q_OS_WIN
#  include <dwmapi.h>
#  include <psapi.h>
#endif

namespace {
    void reportMemory(const char *stage) {
#ifdef Q_OS_WIN
        PROCESS_MEMORY_COUNTERS_EX usage{};
        if (GetProcessMemoryInfo(GetCurrentProcess(),
                                 reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&usage), sizeof(usage)))
            qInfo().nospace() << "popup_memory " << stage << " private_kib="
                              << usage.PrivateUsage / 1024;
#else
        Q_UNUSED(stage);
#endif
    }

    int isCloaked(QQuickWindow *window) {
#ifdef Q_OS_WIN
        if (window && window->handle() &&
            QGuiApplication::platformName() == QStringLiteral("windows")) {
            DWORD state = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(reinterpret_cast<HWND>(window->winId()),
                                               DWMWA_CLOAKED, &state, sizeof(state))))
                return (state & DWM_CLOAKED_APP) != 0;
        }
#endif
        return -1;
    }

    class PopupFrame final : public QObject {
    public:
        PopupFrame() {
            qGuiApp->installEventFilter(this);
            timer.start();
        }

        bool eventFilter(QObject *object, QEvent *event) override {
            if (event->type() != QEvent::Show && event->type() != QEvent::PlatformSurface &&
                event->type() != QEvent::Expose)
                return false;
            auto *window = qobject_cast<QQuickWindow *>(object);
            if (!window || window->type() != Qt::Popup)
                return false;
            if (event->type() == QEvent::Expose) {
                if (popup == window && window->isExposed() && cloaked == -1)
                    cloaked = isCloaked(window);
            } else if (event->type() == QEvent::PlatformSurface) {
                if (static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
                    QPlatformSurfaceEvent::SurfaceCreated)
                    created = true;
            } else if (!popup) {
                popup = window;
                show = timer.nsecsElapsed();
                connect(window, &QQuickWindow::beforeSynchronizing, this,
                        [clock = timer, sync = sync] {
                            qint64 unset = 0;
                            sync->compare_exchange_strong(unset, clock.nsecsElapsed());
                        }, Qt::DirectConnection);
                // Record on the render thread, independently of GUI event delivery.
                connect(window, &QQuickWindow::frameSwapped, this,
                        [clock = timer, swap = swap] {
                            qint64 unset = 0;
                            swap->compare_exchange_strong(unset, clock.nsecsElapsed());
                        }, Qt::DirectConnection);
            }
            return false;
        }

        QElapsedTimer timer;
        QPointer<QQuickWindow> popup;
        std::shared_ptr<std::atomic<qint64>> sync = std::make_shared<std::atomic<qint64>>(0);
        std::shared_ptr<std::atomic<qint64>> swap = std::make_shared<std::atomic<qint64>>(0);
        qint64 show = 0;
        int cloaked = -1;
        bool created = false;
    };
}

void ApplicationGuiTests::profilePopupFrames(int repeats) {
    QVERIFY(repeats > 0);
    QElapsedTimer startup;
    startup.start();
    TestSupport::MainWindowFixture fixture;
    auto &window = *fixture.window;
    const auto firstFrame = std::make_shared<std::atomic<qint64>>(0);
    connect(&window, &QQuickWindow::frameSwapped, &window, [startup, firstFrame] {
        firstFrame->store(startup.nsecsElapsed());
    }, Qt::ConnectionType(Qt::DirectConnection | Qt::SingleShotConnection));
    fixture.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QTest::qWaitFor([&] { return firstFrame->load() != 0; }, 5000));
    qInfo().nospace() << "main_window_us=" << firstFrame->load() / 1000;
    auto *bar = window.menuView();
    auto *presenter = bar->findChild<MainMenuPopupPresenter *>();
    auto *tracks = window.findChild<TrackEditorView *>();
    auto *project = window.findChild<TitleBarComboBox *>();
    auto *tempo = window.findChild<TempoComboBox *>();
    QVERIFY(presenter && tracks && project && tempo);
    auto *menus = tracks->findChild<TrackEditorContextMenuController *>();
    auto *canvas = tracks->canvas();
    auto *anchor = TransportInput::readout(tempo);
    QVERIFY(menus && canvas && anchor && anchor->isVisible());
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    QCursor::setPos(window.mapToGlobal(QPoint(5, window.height() - 5)));
    QCoreApplication::processEvents();
    reportMemory("start");

    const auto measure = [](const char *name, int iteration, auto open, bool close = true) {
        PopupFrame frame;
        open();
        const auto returned = frame.timer.nsecsElapsed();
        QVERIFY2(QTest::qWaitFor([&] { return frame.swap->load() != 0; }, 5000), name);
        QVERIFY(frame.popup && frame.popup->isExposed());
        if (frame.cloaked == 1)
            QVERIFY2(QTest::qWaitFor([&] { return isCloaked(frame.popup) == 0; }, 500), name);
        const auto swap = frame.swap->load();
        qInfo().nospace() << "popup " << name << " sample=" << iteration
                          << " surface=" << int(frame.created)
                          << " cloaked=" << frame.cloaked
                          << " request_us=" << returned / 1000
                          << " show_us=" << frame.show / 1000
                          << " sync_us=" << frame.sync->load() / 1000
                          << " swap_us=" << swap / 1000
                          << " show_to_swap_us=" << (swap - frame.show) / 1000;
        if (close) {
            QTest::keyClick(frame.popup, Qt::Key_Escape);
            QTRY_VERIFY(!frame.popup || !frame.popup->isVisible());
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
    };
    TrackEditorMenuContext background{
        .globalPos = canvas->mapToGlobal({40, 24}).toPoint(), .trackIndex = 0};
    for (int i = 0; i <= repeats && !QTest::currentTestFailed(); ++i) {
        measure("file", i, [&] { presenter->request(0, true); }, false);
        measure("switch", i, [&] { presenter->request(1, true); });
        measure("context", i, [&] { menus->showMenu(background, canvas, canvas); });
        measure("project", i, [&] { project->showPopup(); });
        measure("tempo", i, [&] { tempo->press(anchor, true); });
        if (!i)
            reportMemory("opened");
    }
    reportMemory("end");
}
