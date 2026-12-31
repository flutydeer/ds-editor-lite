#include "tst_application_gui.h"
#include "SettingsPageInputs.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/GeneralPage.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFile>
#include <QFileInfo>
#include <QKeySequence>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTimer>
#include <QTemporaryDir>
#include <QTouchEvent>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

using TestSupport::openOptionsPage;
using TestSupport::optionPaths;

namespace {
    void dropSettingPaths(AppOptionsDialog &panel, const QPoint &position, const QList<QUrl> &urls,
                          bool accepted = true) {
        QMimeData mime;
        mime.setUrls(urls);
        const auto actions = Qt::CopyAction | Qt::MoveAction;
        QDragEnterEvent enter(position, actions, &mime, Qt::LeftButton, {});
        QCoreApplication::sendEvent(&panel, &enter);
        if (!accepted || !enter.isAccepted()) {
            QDragLeaveEvent leave;
            QCoreApplication::sendEvent(&panel, &leave);
        }
        QCOMPARE(enter.isAccepted(), accepted);
        if (!accepted)
            return;
        QDropEvent drop(position, actions, &mime, Qt::LeftButton, {});
        QCoreApplication::sendEvent(&panel, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
    }

    void verifyModelPathDrops(AppOptionsDialog &panel, const QTemporaryDir &root,
                              const QString &directory) {
        const auto model = root.filePath(QStringLiteral("model.ONNX"));
        const auto other = root.filePath(QStringLiteral("other.onnx"));
        const auto executable = root.filePath(QStringLiteral("converter.exe"));
        for (const auto &path : {model, other, executable}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("fixture"), qint64(7));
        }

        const QUrl remote(QStringLiteral("https://example.invalid/model.onnx"));
        const auto folder = QUrl::fromLocalFile(directory);
        const auto onnx = QUrl::fromLocalFile(model);
        const auto otherOnnx = QUrl::fromLocalFile(other);
        const auto exe = QUrl::fromLocalFile(executable);
        struct DropCase {
            QString field;
            QString GeneralOption::*storedPath;
            QList<QUrl> rejected;
            QList<QUrl> candidates;
            QString expected;
        };
        const DropCase cases[] = {
            {QStringLiteral("generalGameDirectory"), &GeneralOption::gameDir,
             {remote, onnx}, {remote, onnx, folder, QUrl::fromLocalFile(root.path())}, directory},
            {QStringLiteral("generalPitchModelPath"), &GeneralOption::rmvpePath,
             {remote, folder, exe}, {remote, folder, exe, onnx, otherOnnx}, model},
            {QStringLiteral("generalLibreSvipPath"), &GeneralOption::libreSVIPPath,
             {remote}, {remote, exe, onnx}, executable},
        };
        for (const auto &[name, storedPath, rejected, candidates, expected] : cases) {
            auto *field = TestSupport::settingsItem(panel.bodyItem(), name);
            TestSupport::revealSetting(panel, field);
            if (QTest::currentTestFailed())
                return;
            const auto position = field->mapToScene(field->boundingRect().center()).toPoint();
            QVERIFY(QRect(QPoint{}, panel.size()).contains(position));
            const auto prior = appOptions->general()->*storedPath;
            dropSettingPaths(panel, position, rejected, false);
            QCOMPARE(appOptions->general()->*storedPath, prior);
            dropSettingPaths(panel, position, candidates);
            QCOMPARE(appOptions->general()->*storedPath, expected);
            QCOMPARE(field->property("text").toString(), expected);
            QCOMPARE(AppOptions().general()->*storedPath, expected);
        }
    }

    struct PackagePathInputs {
        AppOptionsDialog &panel;
        QQuickItem *viewport;
        QQuickItem *paths;
        QQuickItem *list;
        const QStringList &initial;
        const QString &a = initial[0], &b = initial[1], &c = initial[2], &d = initial[3];

        QRectF visibleViewport() const {
            return viewport->mapRectToScene(viewport->boundingRect())
                .intersected(QRectF(QPointF{}, panel.size()));
        }

        qreal offset() const { return viewport->property("contentY").toReal(); }
        QStringList storedPaths() const { return appOptions->general()->packageSearchPaths; }

        QQuickItem *control(const QString &suffix) const {
            return TestSupport::settingsItem(paths, QStringLiteral("generalPackagePaths") + suffix);
        }

        QQuickItem *row(int index) const { return control(QStringLiteral("Row%1").arg(index)); }

        static QPoint center(const QQuickItem *item) {
            return TestSupport::visibleSettingBounds(*item).center().toPoint();
        }

        void clickRow(int index, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const {
            auto *item = row(index);
            QVERIFY(item && item->isVisible());
            QTest::mouseClick(&panel, Qt::LeftButton, modifiers, center(item));
        }

        void verifyWheelScroll() const {
            const auto animations = TestSupport::enableAnimationsForScope();
            panel.resize(900, 420);
            panel.selectOption(AppOptionsGlobal::General);
            QTRY_COMPARE(panel.currentOption(), AppOptionsGlobal::General);
            auto *generalViewport =
                TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsPageViewport"));
            auto *language =
                TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalUiLanguage"));
            auto *lastRow = TestSupport::settingsItem(panel.bodyItem(),
                                                      QStringLiteral("appearanceAnimationTimeScale"));
            QVERIFY(generalViewport && language && lastRow);
            const auto generalVisible = [&] {
                return generalViewport->mapRectToScene(generalViewport->boundingRect())
                    .intersected(QRectF(QPointF{}, panel.size()));
            };
            const auto rowBounds = [&] {
                return lastRow->mapRectToScene(lastRow->boundingRect());
            };
            QTRY_VERIFY(generalViewport->mapToScene({0, generalViewport->height()}).y()
                        <= panel.height());
            QTRY_VERIFY(rowBounds().top() > generalVisible().bottom());
            QCOMPARE(generalViewport->property("contentY").toReal(), 0.0);
            TestSupport::clickSetting(panel, language);
            auto *popup = language->property("popup").value<QObject *>();
            QVERIFY(popup);
            QTRY_VERIFY(popup->property("opened").toBool());
            const auto position = generalViewport->mapToScene({8, 80}).toPoint();
            for (int step = 0; step < 4; ++step) {
                QWheelEvent burst(position, panel.mapToGlobal(position), {}, {0, -360},
                                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(&panel, &burst);
            }
            QTRY_VERIFY(generalVisible().contains(rowBounds()));
            QVERIFY(!popup->property("visible").toBool());
            panel.selectOption(AppOptionsGlobal::FileData);
            QTRY_COMPARE(panel.currentOption(), AppOptionsGlobal::FileData);
            panel.resize(920, 720);
            QTRY_VERIFY(viewport->height() > 0);
        }

        void verifySparseSelectionAndRetry() const {
            TestSupport::revealSetting(panel, list);
            auto *up = control(QStringLiteral("Up"));
            auto *down = control(QStringLiteral("Down"));
            QVERIFY(up && down);
            clickRow(0);
            clickRow(2, Qt::ControlModifier);
            TestSupport::FileWriteBlocker failure(appOptions->configPath());
            QVERIFY(failure.block());
            TestSupport::clickSetting(panel, down);
            QCOMPARE(storedPaths(), initial);
            QVERIFY(failure.restore());
            TestSupport::clickSetting(panel, down);
            QCOMPARE(storedPaths(), (QStringList{b, a, d, c}));
            TestSupport::clickSetting(panel, up);
            QCOMPARE(storedPaths(), initial);
        }

        void verifySelection() const {
            auto *up = control(QStringLiteral("Up"));
            auto *down = control(QStringLiteral("Down"));
            auto *remove = control(QStringLiteral("Remove"));
            QVERIFY(up && down && remove);
            TestSupport::revealSetting(panel, list);
            if (QTest::currentTestFailed())
                return;
            clickRow(1);
            clickRow(2, Qt::ShiftModifier);
            QVERIFY(list->hasActiveFocus());
            const auto blank = viewport->mapToScene({8, 32}).toPoint();
            QTest::mouseClick(&panel, Qt::LeftButton, {}, blank);
            QTRY_VERIFY(!list->hasActiveFocus());
            QVERIFY(row(1)->property("selected").toBool());
            QVERIFY(row(2)->property("selected").toBool());
            QTest::keyClick(&panel, Qt::Key_Delete);
            QCOMPARE(storedPaths(), initial);
            TestSupport::clickSetting(panel, up);
            QCOMPARE(storedPaths(), (QStringList{b, c, a, d}));
            TestSupport::clickSetting(panel, up);
            QCOMPARE(storedPaths(), (QStringList{b, c, a, d}));
            TestSupport::clickSetting(panel, down);
            QCOMPARE(storedPaths(), initial);
            TestSupport::clickSetting(panel, remove);
            QCOMPARE(storedPaths(), (QStringList{a, d}));
            TestSupport::clickSetting(panel, remove);
            QCOMPARE(storedPaths(), (QStringList{a, d}));
            clickRow(1);
            const auto listBlank = list->mapToScene({list->width() / 2, list->height() - 10}).toPoint();
            QTest::mouseClick(&panel, Qt::LeftButton, {}, listBlank);
            QTRY_VERIFY(!list->hasActiveFocus() && !row(1)->property("selected").toBool());
        }

        void verifyEditingAndDrops(const QTemporaryDir &roots) const {
            const auto blank = viewport->mapToScene({8, 32}).toPoint();
            const auto editPath = [&](int index, const QString &value, std::optional<Qt::Key> finish) {
                TestSupport::revealSetting(panel, list);
                auto *item = index >= 0 ? row(index) : list;
                QVERIFY(item);
                const auto position = index >= 0
                                          ? center(item)
                                          : list->mapToScene({list->width() / 2, list->height() - 10})
                                                .toPoint();
                QTest::mouseDClick(&panel, Qt::LeftButton, {}, position);
                QTest::mouseRelease(&panel, Qt::LeftButton, {}, position);
                QPointer<QQuickItem> editor;
                QTRY_VERIFY((editor = control(QStringLiteral("Edit"))) && editor->hasActiveFocus());
                if (!finish) {
                    const auto selected = editor->property("selectedText").toString();
                    QVERIFY(!selected.isEmpty());
                    QGuiApplication::clipboard()->clear();
                    TestSupport::clickTextEditAction(
                        *editor, QCoreApplication::translate("QLineEdit", "&Copy").remove(u'&'));
                    if (QTest::currentTestFailed())
                        return;
                    QCOMPARE(QGuiApplication::clipboard()->text(), selected);
                    QTRY_VERIFY(editor && editor->hasActiveFocus());
                }
                QTest::keySequence(&panel, QKeySequence::SelectAll);
                if (value.isEmpty())
                    QTest::keyClick(&panel, Qt::Key_Backspace);
                else
                    TestSupport::typeSettingText(panel, value);
                QCOMPARE(editor->property("text").toString(), value);
                if (finish)
                    QTest::keyClick(&panel, *finish);
                else
                    QTest::mouseClick(&panel, Qt::LeftButton, {}, blank);
                QTRY_VERIFY(!control(QStringLiteral("Edit")));
                QVERIFY(panel.isVisible());
                QCOMPARE(list->hasActiveFocus(), finish.has_value());
            };
            editPath(1, {}, Qt::Key_Escape);
            QCOMPARE(storedPaths(), (QStringList{a, d}));
            editPath(1, c, {});
            QCOMPARE(storedPaths(), (QStringList{a, c}));
            editPath(-1, b, Qt::Key_Return);
            QCOMPARE(storedPaths(), (QStringList{a, c, b}));
            editPath(-1, {}, Qt::Key_Escape);
            QCOMPARE(storedPaths(), (QStringList{a, c, b}));
            // Deduplication removes the edited row. Delete must not act on its new neighbor.
            editPath(1, a, Qt::Key_Return);
            QCOMPARE(storedPaths(), (QStringList{a, b}));
            QTest::keyClick(&panel, Qt::Key_Delete);
            QCOMPARE(storedPaths(), (QStringList{a, b}));
            editPath(-1, c, Qt::Key_Return);
            QCOMPARE(storedPaths(), (QStringList{a, b, c}));
            editPath(2, {}, Qt::Key_Return);
            QCOMPARE(storedPaths(), (QStringList{a, b}));
            if (QTest::currentTestFailed())
                return;

            dropSettingPaths(panel, center(list),
                             {QUrl(QStringLiteral("https://example.invalid/packages")),
                              QUrl::fromLocalFile(c), QUrl::fromLocalFile(roots.filePath("missing")),
                              QUrl::fromLocalFile(d)});
            QCOMPARE(storedPaths(), initial);
        }

        void verifyTouchGestures() const {
            const auto expandedHeight = viewport->height();
            panel.resize(920, 420);
            QTRY_VERIFY(viewport->height() < expandedHeight);
            const auto revealListRows = [&] {
                TestSupport::revealSetting(panel, list);
                const auto visibleList =
                    visibleViewport().intersected(list->mapRectToScene(list->boundingRect()));
                for (int index : {0, 1, 2}) {
                    const auto *item = row(index);
                    if (!item || !visibleList.contains(center(item)))
                        return false;
                }
                return true;
            };
            QTRY_VERIFY(!viewport->property("moving").toBool() && revealListRows());
            const auto wheelPosition =
                viewport->mapToScene(viewport->boundingRect().center()).toPoint();
            QWheelEvent preScroll(wheelPosition, panel.mapToGlobal(wheelPosition), {}, {0, -240},
                                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(&panel, &preScroll);
            QTRY_VERIFY(offset() > 20);
            QTRY_VERIFY(revealListRows());
            auto *device = QTest::createTouchDevice();
            const auto selectedPoint = center(row(1));
            auto tap = QTest::touchEvent(&panel, device, false);
            tap.press(0, selectedPoint).commit();
            tap.release(0, selectedPoint).commit();
            QTRY_VERIFY(row(1) && row(1)->property("selected").toBool());

            const auto scrollStart = center(row(0));
            const int dragDistance = QGuiApplication::styleHints()->startDragDistance();
            const int endY = std::min(scrollStart.y() + std::max(64, dragDistance + 40),
                                      static_cast<int>(visibleViewport().bottom()) - 4);
            QVERIFY(endY - scrollStart.y() > dragDistance + 20);
            const auto beforeScroll = offset();
            QVERIFY(beforeScroll > 20);
            {
                auto scroll = QTest::touchEvent(&panel, device, false);
                const QPoint end(scrollStart.x(), endY);
                scroll.press(1, scrollStart).commit();
                const auto release = qScopeGuard([&] { scroll.release(1, end).commit(); });
                QVERIFY(TestSupport::moveTouchAcrossFrames(panel, scroll, 1, scrollStart, end));
                QTRY_VERIFY(offset() < beforeScroll - 15);
            }
            QTRY_VERIFY(!viewport->property("moving").toBool());
            QCOMPARE(storedPaths(), initial);
            QVERIFY(row(1) && row(1)->property("selected").toBool());

            QTRY_VERIFY(revealListRows());
            const auto dragGrip = [&](int touchId, bool cancel) {
                auto *source = control(QStringLiteral("Grip0"));
                auto *target = control(QStringLiteral("Grip2"));
                auto *indicator = control(QStringLiteral("DropIndicator2"));
                QVERIFY(source && target && indicator);
                const auto from = center(source);
                const auto to = center(target);
                QVERIFY(visibleViewport().contains(from) && visibleViewport().contains(to));
                const auto beforeDrag = offset();
                auto drag = QTest::touchEvent(&panel, device, false);
                drag.press(touchId, from).commit();
                const auto release = qScopeGuard([&] { drag.release(touchId, to).commit(); });
                drag.move(touchId, to).commit();
                QTRY_VERIFY(indicator->isVisible());
                QCOMPARE(offset(), beforeDrag);
                QCOMPARE(storedPaths(), initial);
                if (cancel) {
                    QTouchEvent event(QEvent::TouchCancel, device);
                    QCoreApplication::sendEvent(&panel, &event);
                    QTRY_VERIFY(!indicator->isVisible());
                }
            };
            dragGrip(2, true);
            QCOMPARE(storedPaths(), initial);
            dragGrip(3, false);
            QTRY_COMPARE(storedPaths(), (QStringList{b, c, a, d}));
            QCOMPARE(optionPaths(paths), storedPaths());
            const auto *indicator = control(QStringLiteral("DropIndicator2"));
            QVERIFY(!indicator || !indicator->isVisible());
            clickRow(1);
            QTest::keyClick(&panel, Qt::Key_Delete);
            QCOMPARE(storedPaths(), (QStringList{b, a, d}));
            QCOMPARE(AppOptions().general()->packageSearchPaths, storedPaths());
        }
    };
}

void ApplicationGuiTests::generalPathInputsCanBeEditedReorderedAndDropped() {
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, original.get().general)); });
    QTemporaryDir roots;
    QVERIFY(roots.isValid());
    const QStringList initial{roots.filePath("a"), roots.filePath("b"), roots.filePath("c"),
                              roots.filePath("d")};
    for (const auto &path : initial)
        QVERIFY(QDir().mkpath(path));
    QVERIFY(runtime.settings().setPackageSearchPaths({}, initial));
    const auto before = runtime.documentVersion();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::FileData);
    if (QTest::currentTestFailed())
        return;
    auto *viewport = TestSupport::settingsItem(
        TestSupport::currentSettingsContent(panel), QStringLiteral("optionsPageViewport"));
    auto *paths = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalPackagePaths"));
    QVERIFY(viewport && paths);
    auto *list = TestSupport::settingsItem(paths, QStringLiteral("generalPackagePathsList"));
    QVERIFY(list);
    const PackagePathInputs inputs{panel, viewport, paths, list, initial};
    inputs.verifyWheelScroll();
    if (QTest::currentTestFailed())
        return;
    inputs.verifySparseSelectionAndRetry();
    if (QTest::currentTestFailed())
        return;
    inputs.verifySelection();
    if (QTest::currentTestFailed())
        return;
    inputs.verifyEditingAndDrops(roots);
    if (QTest::currentTestFailed())
        return;
    inputs.verifyTouchGestures();
    if (QTest::currentTestFailed())
        return;
    verifyModelPathDrops(panel, roots, initial.front());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
