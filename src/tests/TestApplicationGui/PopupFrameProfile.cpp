#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "TransportInput.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Controls/SingerMenuActions.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "UI/Views/MainTitleBar/MainMenuPopupPresenter.h"
#include "UI/Views/MainTitleBar/TempoComboBox.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Views/TrackEditor/TrackEditorContextMenuController.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"

#include <QCursor>
#include <QElapsedTimer>
#include <QPlatformSurfaceEvent>
#include <QQmlComponent>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStringListModel>
#include <atomic>

#ifdef Q_OS_WIN
#  include <dwmapi.h>
#  include <psapi.h>
#endif

namespace {
    class CountedChoices final : public QStringListModel {
    public:
        QVariant data(const QModelIndex &index, int role) const override {
            ++reads;
            return QStringListModel::data(index, role);
        }

        mutable int reads = 0;
    };

    PackageInfo singerPackage() {
        PackageInfo package(QStringLiteral("profile"), QVersionNumber(1, 0));
        QList<SpeakerInfo> voices;
        for (int i = 0; i < 8; ++i)
            voices.append(SpeakerInfo(QString::number(i), QStringLiteral("Voice %1").arg(i)));
        for (int i = 0; i < 64; ++i)
            package.addSinger(SingerInfo({QString::number(i), package.id(), package.version()},
                                         QStringLiteral("Singer %1").arg(i), voices));
        return package;
    }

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

    const auto measure = [](const char *name, int iteration, auto open, bool close = true,
                            QObject *dropdown = nullptr) {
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
            if (dropdown) {
                auto *list = dropdown->property("contentItem").value<QQuickItem *>();
                QVERIFY(list && list->window() == frame.popup && list->isVisible());
                QVERIFY(QMetaObject::invokeMethod(dropdown, "close"));
            } else {
                QTest::keyClick(frame.popup, Qt::Key_Escape);
            }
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
    if (QTest::currentTestFailed())
        return;

    const auto profileChoice = [&](const char *name, QQuickItem *choice,
                                   CountedChoices *model = nullptr) {
        QVERIFY2(choice && choice->isVisible() && choice->window(), name);
        auto *dropdown = choice->property("popup").value<QObject *>();
        auto *delegates = choice->property("delegateModel").value<QObject *>();
        QVERIFY(dropdown && delegates);
        QVERIFY(dropdown->setProperty("popupType", QStringLiteral("Window")));
        QSignalSpy created(delegates, SIGNAL(createdItem(int, QObject *)));
        QVERIFY(created.isValid());
        choice->forceActiveFocus();
        QCoreApplication::processEvents();
        for (int i = 0; i <= repeats && !QTest::currentTestFailed(); ++i) {
            created.clear();
            if (model)
                model->reads = 0;
            measure(name, i, [&] { QVERIFY(QMetaObject::invokeMethod(dropdown, "open")); },
                    true, dropdown);
            qInfo().nospace() << "choice " << name << " sample=" << i
                              << " rows=" << choice->property("count").toInt()
                              << " created=" << created.size()
                              << " reads=" << (model ? model->reads : -1);
        }
    };
    createPianoRollProject();
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QCoreApplication::processEvents();
    auto *quantize =
        TestSupport::settingsItem(window.contentItem(), QStringLiteral("cbPianoRollQuantize"));
    profileChoice("quantize", TestSupport::findQuickItem(quantize, [](const QQuickItem *item) {
                      return item->property("popup").value<QObject *>() != nullptr;
                  }));
    profileChoice("parameter", TestSupport::settingsItem(window.contentItem(),
                                                        QStringLiteral("cbForegroundParam")));

    CountedChoices model;
    QStringList labels;
    for (int row = 0; row < 512; ++row)
        labels.append(QStringLiteral("Option %1").arg(row));
    labels[490] = QStringLiteral("A long label outside the viewport");
    model.setStringList(labels);
    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/ThemedChoice.qml")));
    std::unique_ptr<QObject> control(component.createWithInitialProperties(
        {{"model", QVariant::fromValue(&model)}, {"textRole", QStringLiteral("display")},
         {"currentIndex", 420}, {"width", 120}}));
    auto *choice = qobject_cast<QQuickItem *>(control.get());
    QVERIFY2(choice, qPrintable(component.errorString()));
    choice->setParentItem(window.contentItem());
    choice->setPosition({40, 80});
    profileChoice("long", choice, &model);
    {
        AppOptionsDialog panel({}, {.graphics = {}});
        TestSupport::openOptionsPage(panel, AppOptionsGlobal::General);
        auto *font = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceFont"));
        TestSupport::revealSetting(panel, font);
        profileChoice("font", font);
        reportMemory("choices");
    }
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    const auto package = singerPackage();
    const auto singers = package.singers();
    QStringList saved;
    const auto cleanup = qScopeGuard([&] {
        for (const auto &id : std::as_const(saved))
            QVERIFY(SpeakerMixPresetStore::deletePreset(id));
    });
    for (int i = 0; i < singers.size(); i += 4) {
        const auto voices = singers[i].speakers();
        SpeakerMixPreset preset{.name = QStringLiteral("Blend %1").arg(i),
                                .packageId = package.id(),
                                .singerId = singers[i].singerId(),
                                .packageVersion = package.version(),
                                .sources = {{voices.first()}, {voices.last()}},
                                .fixedWeights = {0.3}};
        auto result = SpeakerMixPresetStore::savePreset(preset);
        QVERIFY(result);
        saved.append(result->id);
    }

    auto *clipField = TestSupport::settingsItem(window.contentItem(), QStringLiteral("cbClipSinger"));
    auto *sidebar = tracks->trackList();
    auto *trackField = TestSupport::sidebarControl(sidebar, 0, QStringLiteral("cbSinger"));
    QVERIFY(clipField && clipField->isVisible() && trackField && trackField->isVisible());
    auto *clipCommands = window.editor()->clipEditorView()->toolbarView()->singerActions();
    auto *trackCommands = sidebar->trackAt(0)->singerActions();
    const auto prepare = [&](const char *name, SingerMenuActions *commands) {
        QElapsedTimer timer;
        timer.start();
        commands->setItems({package});
        qInfo().nospace() << "singers " << name << " populate_us=" << timer.nsecsElapsed() / 1000;
    };
    prepare("clip", clipCommands);
    prepare("track", trackCommands);
    QCoreApplication::processEvents();
    const auto voices = singers.first().speakers();
    for (int i = 0; i <= repeats && !QTest::currentTestFailed(); ++i) {
        QElapsedTimer timer;
        timer.start();
        clipCommands->setCurrentVoice(singers.first(), voices.at(i % voices.size()), {});
        qInfo().nospace() << "singers clip sample=" << i
                          << " refresh_us=" << timer.nsecsElapsed() / 1000;
        measure("clip_singers", i, [&] {
            QVERIFY(QMetaObject::invokeMethod(clipField, "openSinger"));
        }, false);
        auto *branch = TestSupport::popupControl({}, singers.first().name(), true);
        QVERIFY(branch);
        QPointer<QQuickWindow> root = branch->window();
        measure("voices", i, [&] { QVERIFY(QMetaObject::invokeMethod(branch, "click")); });
        QVERIFY(root && root->isVisible());
        QTest::keyClick(root, Qt::Key_Escape);
        QTRY_VERIFY(!root || !root->isVisible());
        measure("track_singers", i, [&] {
            QVERIFY(QMetaObject::invokeMethod(trackField, "click"));
        });
    }
    reportMemory("singers");

    // Keep the parent open while visiting distinct branches to expose per-window retention.
    const int sweeps = qEnvironmentVariableIntValue("LITE_POPUP_SINGER_SWEEPS");
    for (int pass = 0; pass < sweeps && !QTest::currentTestFailed(); ++pass) {
        QVERIFY(QMetaObject::invokeMethod(clipField, "openSinger"));
        QQuickItem *top = nullptr;
        QTRY_VERIFY((top = TestSupport::popupControl({}, {}, true)));
        const QPointer<QObject> menu = top->property("menu").value<QObject *>();
        QVERIFY(menu);
        QPointer<QQuickWindow> root = top->window();
        const int first = menu->property("count").toInt() - int(singers.size());
        for (int row = 0; row < singers.size(); ++row) {
            QVERIFY(menu && menu->setProperty("currentIndex", first + row));
            QQuickItem *branch = nullptr;
            const auto label = singers[row].name();
            QTRY_VERIFY(root && (branch = TestSupport::popupControl({}, label, true)) &&
                        QRect(QPoint(), root->size()).contains(TestSupport::quickCenter(branch)));
            measure("sweep", pass * int(singers.size()) + row, [&] {
                QVERIFY(QMetaObject::invokeMethod(branch, "click"));
            });
            if (QTest::currentTestFailed())
                return;
            QVERIFY(root && root->isVisible());
        }
        QTest::keyClick(root, Qt::Key_Escape);
        QTRY_VERIFY(!root || !root->isVisible());
        reportMemory("sweep");
    }
}
