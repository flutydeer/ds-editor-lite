#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/EditorAutomationRuntimeStatus.h"
#include "Automation/Mcp/EditorMcpController.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Bootstrap/SingleInstanceCoordinator.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/AutomationPage.h"
#include "UI/Dialogs/Options/Pages/InferencePage.h"
#include "Modules/Inference/ExecutionProvider.h"
#include "Modules/AutoRecover/AutoRecoverScheduler.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "UI/Dialogs/Options/Pages/GeneralPage.h"
#include "UI/Dialogs/Options/Pages/AppearancePage.h"
#include "UI/Dialogs/Options/Pages/DeveloperPage.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Window/MainWindow.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "Utils/UiLanguageManager.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/AutomationWire/McpProtocol.h>
#include <lite/Support/JsonUtils.h>

#include <QAction>
#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSValue>
#include <QJsonObject>
#include <QKeySequence>
#include "UI/Utils/QuickMenu.h"
#include <QLocale>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QSemaphore>
#include <QThreadPool>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QScopedPointer>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTouchEvent>
#include <QUuid>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

using TestSupport::openOptionsPage;

namespace {
    RestartDialog *restartPrompt(const AppOptionsDialog &page) {
        auto *prompt = qobject_cast<RestartDialog *>(QGuiApplication::modalWindow());
        return prompt && prompt->transientParent() == &page ? prompt : nullptr;
    }

    void deferRestart(AppOptionsDialog &page) {
        QPointer<RestartDialog> prompt;
        QTRY_VERIFY((prompt = restartPrompt(page)));
        const auto closePrompt = qScopeGuard([&] {
            if (prompt)
                prompt->reject();
        });
        QVERIFY(TestSupport::clickDialogButton(*prompt, RestartDialog::tr("Restart Later")));
        QVERIFY(!prompt || !prompt->isVisible());
    }

    QStringList optionPaths(QQuickItem *control) {
        const auto paths = control->property("paths");
        return paths.metaType() == QMetaType::fromType<QJSValue>() ? paths.value<QJSValue>().toVariant().toStringList() : paths.toStringList();
    }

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

    void editAccessRoot(AppOptionsDialog &panel, const QString &path) {
        auto *row = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationAccessRootsRow0"));
        QVERIFY(row);
        TestSupport::clickSetting(panel, row);
        if (QTest::currentTestFailed())
            return;
        const auto position = TestSupport::visibleSettingBounds(*row).center().toPoint();
        QTest::mouseDClick(&panel, Qt::LeftButton, {}, position);
        QTest::mouseRelease(&panel, Qt::LeftButton, {}, position);
        QQuickItem *editor = nullptr;
        QTRY_VERIFY((editor = TestSupport::settingsItem(panel.bodyItem(),
                                                       QStringLiteral("automationAccessRootsEdit"))) &&
                    editor->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        TestSupport::typeSettingText(panel, path);
        QCOMPARE(editor->property("text").toString(), path);
        QTest::keyClick(&panel, Qt::Key_Return);
    }

    void readSavedOptions(QJsonObject &options) {
        QFile config(appOptions->configPath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto saved = QJsonDocument::fromJson(config.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(saved.isObject());
        options = saved.object();
    }

}

void ApplicationGuiTests::generalSettingsKeepSeparateDefaultLyricsForEachLanguage() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    const auto before = runtime.documentVersion();
    const auto chooseLanguage = [](AppOptionsDialog &panel, QQuickItem *choice, const QString &id) {
        TestSupport::chooseSetting(panel, choice, TestSupport::settingIndex(choice, id));
        QCOMPARE(choice->property("selectedValue").toString(), id);
    };
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::General);
        if (QTest::currentTestFailed())
            return;
        auto *language =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalSingingLanguage"));
        auto *lyric =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalDefaultLyric"));
        QVERIFY(language && lyric);
        chooseLanguage(panel, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        const auto retained = runtime.settings().getSettings();
        QVERIFY(retained);
        const auto retainedLyric = lyric->property("text").toString();
        const auto retainedModel = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *retainedUndo = historyManager->nextUndoEntry();
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        TestSupport::enterSettingText(panel, lyric, QStringLiteral("rejected default"));
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().general, retained.get().general);
        QCOMPARE(lyric->property("text").toString(), retainedLyric);
        QCOMPARE(language->property("selectedValue").toString(), QStringLiteral("eng"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), retainedModel);
        QCOMPARE(historyManager->nextUndoEntry(), retainedUndo);
        QVERIFY(writeFailure.restore());
        chooseLanguage(panel, language, QStringLiteral("cmn"));
        chooseLanguage(panel, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->property("text").toString(), retainedLyric);
        TestSupport::clickSetting(panel, lyric);
        QVERIFY(lyric->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        TestSupport::typeSettingText(panel, QStringLiteral("doo"));
        const auto *viewport =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsPageViewport"));
        QVERIFY(viewport);
        QTest::mouseClick(&panel, Qt::LeftButton, {}, viewport->mapToScene({8, 32}).toPoint());
        QTRY_VERIFY(!lyric->hasActiveFocus());
        QCOMPARE(appOptions->general()->defaultLyrics.value(QStringLiteral("eng")),
                 QStringLiteral("doo"));
        chooseLanguage(panel, language, QStringLiteral("cmn"));
        if (QTest::currentTestFailed())
            return;
        TestSupport::enterSettingText(panel, lyric, QStringLiteral("啦"));
        chooseLanguage(panel, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->property("text").toString(), QStringLiteral("doo"));
        QCOMPARE(appOptions->general()->defaultLyrics.value(QStringLiteral("cmn")),
                 QStringLiteral("啦"));
        QVERIFY(!lyric->hasActiveFocus());
        const auto lyricPosition = lyric->mapToScene({lyric->width() - 6, lyric->height() / 2});
        TestSupport::clickTextEditAction(
            *lyric, QCoreApplication::translate("QLineEdit", "Select All"), lyricPosition.toPoint());
        QTRY_VERIFY(lyric->hasActiveFocus());
        QCOMPARE(lyric->property("selectedText").toString(), QStringLiteral("doo"));
        panel.close();
    }
    AppOptions reopenedOptions;
    QCOMPARE(reopenedOptions.general()->defaultLyrics.value(QStringLiteral("eng")),
             QStringLiteral("doo"));
    QCOMPARE(reopenedOptions.general()->defaultLyrics.value(QStringLiteral("cmn")),
             QStringLiteral("啦"));
    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    auto *language =
        TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("generalSingingLanguage"));
    auto *lyric =
        TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("generalDefaultLyric"));
    QVERIFY(language && lyric);
    QCOMPARE(lyric->property("text").toString(), QStringLiteral("doo"));
    chooseLanguage(reopened, language, QStringLiteral("cmn"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(lyric->property("text").toString(), QStringLiteral("啦"));
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

namespace {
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
            auto *lastPath =
                TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalLibreSvipPath"));
            QVERIFY(lastPath);
            const auto pathBounds = [&] { return lastPath->mapRectToScene(lastPath->boundingRect()); };
            const auto animations = TestSupport::enableAnimationsForScope();
            panel.resize(900, 600);
            QTRY_VERIFY(viewport->mapToScene({0, viewport->height()}).y() <= panel.height());
            QTRY_VERIFY(pathBounds().top() > visibleViewport().bottom());
            QCOMPARE(offset(), 0.0);
            auto *language =
                TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalUiLanguage"));
            QVERIFY(language);
            TestSupport::clickSetting(panel, language);
            auto *popup = language->property("popup").value<QObject *>();
            QVERIFY(popup);
            QTRY_VERIFY(popup->property("opened").toBool());
            const auto position = viewport->mapToScene({8, 80}).toPoint();
            QWheelEvent burst(position, panel.mapToGlobal(position), {}, {0, -360},
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(&panel, &burst);
            QTRY_VERIFY(visibleViewport().contains(pathBounds()));
            QVERIFY(!popup->property("visible").toBool());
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
            editPath(1, {}, Qt::Key_Return);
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
            panel.resize(920, 520);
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
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    auto *viewport =
        TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsPageViewport"));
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

void ApplicationGuiTests::switchingUiLanguagePreservesSettingsAndTheOpenDocument() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    auto general = settings.get().general;
    general.uiLanguage = UiLanguageManager::English;
    general.projectWindowMode = AppOptionsGlobal::ProjectWindowMode::Ask;
    general.defaultLyrics[general.defaultSingingLanguage] = QStringLiteral("retained lyric");
    QVERIFY(runtime.settings().updateGeneral({}, general));
    UiLanguageManager languageManager;
    languageManager.setPreference(general.uiLanguage);
    MainWindow window;
    window.resize(1200, 800);
    auto *menuBar = window.menuView();
    QVERIFY(menuBar);
    menuBar->setNativeMenuBar(false);
    window.show();
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QVERIFY(runtime.project().renameTrack(
        commandContext(), Automation::TrackId(context->m_appModel->tracks().first()->id()),
        QStringLiteral("Retained track name")));
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto selected = appStatus->selectedNotes.get();
    const auto *beforeUndo = historyManager->nextUndoEntry();
    QVERIFY(beforeUndo);
    QAction *undo = nullptr;
    for (auto *entry : menuBar->actions()) {
        if (auto *menu = QuickMenu::fromAction(entry)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QStringLiteral("Ctrl+Z")))
                    undo = action;
            }
        }
    }
    QVERIFY(undo && undo->isEnabled());
    const auto englishUndo = undo->text();
    const auto englishQtCancel = QCoreApplication::translate("QPlatformTheme", "Cancel");

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&panel, Qt::Key_Down);
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Audio);
    auto *search = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsSearch"));
    QVERIFY(search);
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    TestSupport::typeSettingText(panel, QStringLiteral("MIDI"));
    QTest::keyClick(&panel, Qt::Key_Return);
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Midi);
    QVERIFY(!search->isVisible());
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    QTest::keyClick(&panel, Qt::Key_Escape);
    QVERIFY(!search->isVisible());
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Midi);
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    const auto textOf = [&panel](const QString &name) {
        auto *item = TestSupport::settingsItem(panel.bodyItem(), name);
        return item ? item->property("text").toString() : QString();
    };
    auto *projectWindow =
        TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("projectWindowMode"));
    QVERIFY(projectWindow);
    using AppOptionsGlobal::ProjectWindowMode;
    QCOMPARE(projectWindow->property("selectedValue").toInt(), int(ProjectWindowMode::Ask));
    TestSupport::chooseSetting(
        panel, projectWindow,
        TestSupport::settingIndex(projectWindow, int(ProjectWindowMode::CurrentWindow)));
    QCOMPARE(appOptions->general()->projectWindowMode, ProjectWindowMode::CurrentWindow);
    const auto selectedPage = panel.currentPage();
    for (const auto &preference :
         {UiLanguageManager::SimplifiedChinese, UiLanguageManager::English}) {
        auto *language =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalUiLanguage"));
        QVERIFY(language);
        TestSupport::chooseSetting(panel, language,
                                   TestSupport::settingIndex(language, preference));
        QTRY_VERIFY(languageManager.effectiveLanguageId() == preference &&
                    textOf(QStringLiteral("generalUiLanguageLabel")) ==
                        GeneralPage::tr("UI Language"));
        QCOMPARE(panel.currentPage(), selectedPage);
        QCOMPARE(textOf(QStringLiteral("optionsCategory%1").arg(selectedPage)),
                 AppOptionsDialog::tr("General"));
        QVERIFY(
            undo->text().startsWith(QCoreApplication::translate("MainMenuViewPrivate", "&Undo")));
        QCOMPARE(undo->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
        if (preference == UiLanguageManager::SimplifiedChinese)
            QVERIFY(undo->text() != englishUndo);
        else
            QCOMPARE(undo->text(), englishUndo);
        const auto qtCancel = QCoreApplication::translate("QPlatformTheme", "Cancel");
        QCOMPARE(qtCancel == englishQtCancel, preference == UiLanguageManager::English);
        auto *lyric =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalDefaultLyric"));
        QVERIFY(lyric);
        QCOMPARE(lyric->property("text").toString(), QStringLiteral("retained lyric"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selected);
        QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
        AppOptions reopened;
        QCOMPARE(reopened.general()->uiLanguage, preference);
        QCOMPARE(reopened.general()->projectWindowMode, ProjectWindowMode::CurrentWindow);
        QCOMPARE(reopened.general()->defaultLyricForLanguage(general.defaultSingingLanguage),
                 QStringLiteral("retained lyric"));
    }
}

void ApplicationGuiTests::appearanceInputsPersistAcrossReopening() {
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto selectedNotes = appStatus->selectedNotes.get();
    const auto activeClip = appStatus->activeClipId.get();
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto savedAppearance = snapshot.get().appearance;
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateAppearance({}, savedAppearance));
        QVERIFY(ThemeManager::instance()->applyThemePreference(savedAppearance.themeId));
    });
    QVERIFY(runtime.settings().updateTheme({}, {.themeId = ThemeIds::darkThemePreferenceId()}));
    const auto explicitThemeSettings = runtime.settings().getSettings();
    QVERIFY(explicitThemeSettings);
    const auto original = explicitThemeSettings.get().appearance;
    const bool enabled = !original.animationEnabled;
    const double scale = original.animationTimeScale == 1.75 ? 0.75 : 1.75;
    QString fontFamily;
    const auto controls = [](AppOptionsDialog &panel) {
        return qMakePair(
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceTheme")),
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceFont")));
    };
    {

        AppOptionsDialog panel({}, {.graphics = {}});
        openOptionsPage(panel, AppOptionsGlobal::Appearance);
        if (QTest::currentTestFailed())
            return;
        const auto [theme, font] = controls(panel);
        QVERIFY(theme);
        QVERIFY(font);
        const auto configPath = appOptions->configPath();
        TestSupport::FileWriteBlocker writeFailure(configPath);
        QVERIFY(writeFailure.block());
        const auto retainedTheme = ThemeManager::instance()->currentThemeId();
        const auto retainedStyle = window.color();
        const auto rejectedTheme =
            retainedTheme == ThemeIds::themeIdForPreference(ThemeIds::lightThemePreferenceId())
                ? ThemeIds::darkThemePreferenceId()
                : ThemeIds::lightThemePreferenceId();
        TestSupport::chooseSetting(panel, theme, TestSupport::settingIndex(theme, rejectedTheme));
        if (QTest::currentTestFailed())
            return;
        QPointer<MessageDialog> errorPrompt;
        QTRY_VERIFY((errorPrompt = TestSupport::visibleDialogForWindow<MessageDialog>(panel)));
        QVERIFY(!errorPrompt->title().isEmpty() && !errorPrompt->message().isEmpty());
        QCOMPARE(errorPrompt->color(), panel.color());
        QTest::keyClick(errorPrompt, Qt::Key_Escape);
        QTRY_VERIFY(!errorPrompt || !errorPrompt->isVisible());
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().appearance, original);
        QCOMPARE(theme->property("selectedValue").toString(), original.themeId);
        QCOMPARE(ThemeManager::instance()->currentThemeId(), retainedTheme);
        QCOMPARE(window.color(), retainedStyle);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(writeFailure.restore());
        QColor darkWindowColor;
        for (const auto &preference :
             {ThemeIds::darkThemePreferenceId(), ThemeIds::lightThemePreferenceId()}) {
            TestSupport::chooseSetting(panel, theme, TestSupport::settingIndex(theme, preference));
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(ThemeManager::instance()->currentThemeId(),
                     ThemeIds::themeIdForPreference(preference));
            QCOMPARE(window.color(), ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
            QVERIFY(window.color().isValid());
            if (preference == ThemeIds::darkThemePreferenceId())
                darkWindowColor = window.color();
            else
                QVERIFY(window.color() != darkWindowColor);
        }
        int fontIndex = -1;
        for (int index = 1; index < font->property("count").toInt(); ++index) {
            if (!TestSupport::settingValueAt(font, index).toString().isEmpty() &&
                TestSupport::settingValueAt(font, index).toString() !=
                    QGuiApplication::font().family()) {
                fontIndex = index;
                break;
            }
        }
        QVERIFY(fontIndex > 0);
        fontFamily = TestSupport::settingValueAt(font, fontIndex).toString();
        const auto retainedFontSettings = runtime.settings().getSettings();
        QVERIFY(retainedFontSettings);
        const auto retainedFont = QGuiApplication::font();
        QVERIFY(writeFailure.block());
        TestSupport::chooseSetting(panel, font, fontIndex);
        const auto afterFontFailure = runtime.settings().getSettings();
        QVERIFY(afterFontFailure);
        QCOMPARE(afterFontFailure.get().appearance, retainedFontSettings.get().appearance);
        QCOMPARE(font->property("selectedValue").toString(),
                 retainedFontSettings.get().appearance.uiFontFamily);
        QCOMPARE(QGuiApplication::font(), retainedFont);
        QVERIFY(writeFailure.restore());
        TestSupport::chooseSetting(panel, font, fontIndex);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(QGuiApplication::font().family(), fontFamily);
        auto *backend = TestSupport::settingsItem(panel.bodyItem(),
                                                  QStringLiteral("appearanceGraphicsBackend"));
        QVERIFY(backend);
        QVERIFY(backend->isEnabled());
        TestSupport::chooseSetting(
            panel, backend, TestSupport::settingIndex(backend, QStringLiteral("software")));
        deferRestart(panel);
        if (QTest::currentTestFailed())
            return;
        auto *animation = TestSupport::settingsItem(panel.bodyItem(),
                                                    QStringLiteral("appearanceAnimationEnabled"));
        auto *duration = TestSupport::settingsItem(panel.bodyItem(),
                                                   QStringLiteral("appearanceAnimationTimeScale"));
        QVERIFY(animation);
        QVERIFY(duration);
        QVERIFY(animation->isVisible() && duration->isVisible());
        QCOMPARE(animation->property("checked").toBool(), original.animationEnabled);

        const auto retainedAppearance = runtime.settings().getSettings();
        QVERIFY(retainedAppearance);
        const auto retainedStyleForOptions = window.color();
        QVERIFY(writeFailure.block());
        auto *nativeFrame =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceNativeFrame"));
        QVERIFY(nativeFrame);
        TestSupport::clickSetting(panel, nativeFrame);
        QCOMPARE(nativeFrame->property("checked").toBool(),
                 retainedAppearance.get().appearance.useNativeFrame);
        QVERIFY(!restartPrompt(panel));
        TestSupport::clickSetting(panel, animation);
        const auto afterOptionsFailure = runtime.settings().getSettings();
        QVERIFY(afterOptionsFailure);
        QCOMPARE(afterOptionsFailure.get().appearance, retainedAppearance.get().appearance);
        QCOMPARE(animation->property("checked").toBool(),
                 retainedAppearance.get().appearance.animationEnabled);
        QCOMPARE(window.color(), retainedStyleForOptions);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(writeFailure.restore());
        TestSupport::clickSetting(panel, animation);
        QCOMPARE(animation->property("checked").toBool(), enabled);
        TestSupport::clickSetting(panel, duration);
        QVERIFY(duration->hasActiveFocus());
        QGuiApplication::clipboard()->setText(QLocale().toString(scale));
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QTest::keySequence(&panel, QKeySequence::Paste);
        QCOMPARE(QLocale().toDouble(duration->property("text").toString()), scale);
        QVERIFY(duration->property("acceptableInput").toBool());
        auto *hints = QGuiApplication::styleHints();
        const auto tabBehavior = hints->tabFocusBehavior();
        const auto restoreTabBehavior = qScopeGuard([&] { hints->setTabFocusBehavior(tabBehavior); });
        hints->setTabFocusBehavior(Qt::TabFocusTextControls);
        QSignalSpy committed(duration, SIGNAL(editingFinished()));
        QTest::keyClick(&panel, Qt::Key_Tab);
        QCOMPARE(committed.size(), 1);
        QVERIFY(!duration->hasActiveFocus());
        QTest::keyClick(&panel, Qt::Key_Backtab);
        QVERIFY(duration->hasActiveFocus());

        const auto changed = runtime.settings().getSettings();
        QVERIFY(changed);
        QCOMPARE(changed.get().appearance.animationEnabled, enabled);
        QCOMPARE(changed.get().appearance.animationTimeScale, scale);
        QCOMPARE(changed.get().appearance.themeId, ThemeIds::lightThemePreferenceId());
        QCOMPARE(changed.get().appearance.uiFontFamily, fontFamily);
        QFile config(appOptions->configPath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto saved = QJsonDocument::fromJson(config.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        const auto appearance = saved.object().value(QStringLiteral("appearance")).toObject();
        QCOMPARE(appearance.value(QStringLiteral("animationEnabled")).toBool(), enabled);
        QCOMPARE(appearance.value(QStringLiteral("animationTimeScale")).toDouble(), scale);
        QCOMPARE(appearance.value(QStringLiteral("themeId")).toString(),
                 ThemeIds::lightThemePreferenceId());
        QCOMPARE(appearance.value(QStringLiteral("uiFontFamily")).toString(), fontFamily);
        QCOMPARE(appearance.value(QStringLiteral("graphicsBackend")).toString(),
                 QStringLiteral("software"));

        // The seconds-axis lane switch owns the same option the track-editor lane
        // menu writes, so toggling it here must persist immediately.
        auto *timeLane =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceShowTimeLane"));
        QVERIFY(timeLane);
        const auto timeLaneBefore = runtime.settings().getSettings().get().appearance.showTimeLane;
        QCOMPARE(timeLane->property("checked").toBool(), timeLaneBefore);
        TestSupport::clickSetting(panel, timeLane);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, !timeLaneBefore);
        TestSupport::clickSetting(panel, timeLane);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, timeLaneBefore);
        panel.close();
    }

    using Overrides = AppEnvironment::GraphicsBackendOverrides;
    const auto args = StartupArguments::parseArguments({QStringLiteral("--graphics-backend=auto")});
    QVERIFY(args.isValid());
    const auto forced = Overrides::fromEnvironment(args.graphicsBackend, {});
    AppOptionsDialog reopened({}, {.graphics = forced});
    openOptionsPage(reopened, AppOptionsGlobal::Appearance);
    if (QTest::currentTestFailed())
        return;
    const auto [theme, font] = controls(reopened);
    QVERIFY(theme);
    QVERIFY(font);
    QCOMPARE(theme->property("selectedValue").toString(), ThemeIds::lightThemePreferenceId());
    QCOMPARE(font->property("selectedValue").toString(), fontFamily);
    auto *backend =
        TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("appearanceGraphicsBackend"));
    QVERIFY(backend);
    QVERIFY(!backend->isEnabled());
    QCOMPARE(backend->property("selectedValue").toString(), QStringLiteral("auto"));
    const std::pair<const char *, const char *> overrides[] = {
        {"QT_QUICK_BACKEND", "software"},
        {"QMLSCENE_DEVICE", "software"},
        {"QSG_RHI_BACKEND", "opengl"},
    };
    for (const auto &[name, value] : overrides) {
        QProcessEnvironment env;
        env.insert(QString::fromLatin1(name), QString::fromLatin1(value));
        AppearancePage page(&reopened, Overrides::fromEnvironment(std::nullopt, env));
        QVERIFY2(!page.values().get(Setting::Key::GraphicsBackendEditable).toBool(), name);
        QVERIFY(!page.commit(Setting::Key::GraphicsBackend, QStringLiteral("auto")));
    }
    AppOptions saved;
    QCOMPARE(saved.appearance()->graphicsBackend, AppOptionsGlobal::GraphicsBackend::Software);
    auto *animation = TestSupport::settingsItem(reopened.bodyItem(),
                                                QStringLiteral("appearanceAnimationEnabled"));
    auto *duration = TestSupport::settingsItem(reopened.bodyItem(),
                                               QStringLiteral("appearanceAnimationTimeScale"));
    QVERIFY(animation);
    QVERIFY(duration);
    QCOMPARE(animation->property("checked").toBool(), enabled);
    QCOMPARE(QLocale().toDouble(duration->property("text").toString()), scale);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
    QCOMPARE(appStatus->activeClipId.get(), activeClip);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationAccessInputsPersistAndRejectMissingFolders() {
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto original = *appOptions->automation();
    const auto restore = qScopeGuard([&] {
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    const auto initialRoot = dataRoot.filePath(QStringLiteral("initial-access"));
    const auto selectedRoot = dataRoot.filePath(QStringLiteral("selected-access"));
    const auto missingRoot = dataRoot.filePath(QStringLiteral("missing-access"));
    QVERIFY(QDir().mkpath(initialRoot));
    QVERIFY(QDir().mkpath(selectedRoot));
    appOptions->automation()->accessRoots = {initialRoot};
    appOptions->automation()->controlLevel = AutomationOption::ControlLevel::L1;
    QVERIFY(appOptions->saveAndNotify(AppOptionsGlobal::Automation));
    const auto savedRoots = appOptions->automation()->accessRoots;

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Automation);
        if (QTest::currentTestFailed())
            return;
        auto *level = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationControlLevel"));
        auto *paths = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationAccessRoots"));
        QVERIFY(level);
        QVERIFY(paths);
        TestSupport::chooseSetting(panel, level, TestSupport::settingIndex(level, int(AutomationOption::ControlLevel::L3)));
        QCOMPARE(appOptions->automation()->controlLevel, AutomationOption::ControlLevel::L3);
        QCOMPARE(level->property("selectedValue").toInt(),
                 static_cast<int>(AutomationOption::ControlLevel::L3));

        editAccessRoot(panel, missingRoot);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appOptions->automation()->accessRoots, savedRoots);
        QCOMPARE(optionPaths(paths), QStringList{missingRoot});
        auto *warning = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationAccessRootsDescription"));
        QVERIFY(warning && warning->isVisible() && warning->property("text").toString().contains(missingRoot));

        editAccessRoot(panel, selectedRoot);
        if (QTest::currentTestFailed())
            return;
        const auto canonicalRoot = QFileInfo(selectedRoot).canonicalFilePath();
        QCOMPARE(appOptions->automation()->accessRoots, QStringList{canonicalRoot});
        QCOMPARE(optionPaths(paths), QStringList{canonicalRoot});
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        const auto automation = saved.value(QStringLiteral("automation")).toObject();
        QCOMPARE(automation.value(QStringLiteral("controlLevel")).toString(), QStringLiteral("l3"));
        QCOMPARE(automation.value(QStringLiteral("accessRoots")).toArray(),
                 QJsonArray{canonicalRoot});
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto *level = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("automationControlLevel"));
    auto *paths = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("automationAccessRoots"));
    QVERIFY(level);
    QVERIFY(paths);
    QCOMPARE(level->property("selectedValue").toInt(), static_cast<int>(AutomationOption::ControlLevel::L3));
    QCOMPARE(optionPaths(paths), QStringList{QFileInfo(selectedRoot).canonicalFilePath()});
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationCustomToolsetInputsPersistAndExportPermissions() {
    const auto original = *appOptions->automation();
    const auto restore = qScopeGuard([&] {
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    auto *option = appOptions->automation();
    option->controlLevel = AutomationOption::ControlLevel::L1;
    option->customPermissions.clear();
    QVERIFY(appOptions->saveAndNotify(AppOptionsGlobal::Automation));
    const auto before = context->m_coreRuntime->documentVersion();
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Automation);
        if (QTest::currentTestFailed())
            return;
        const auto control = [&](const QString &name) { return TestSupport::settingsItem(panel.bodyItem(), name); };
        auto *open = control("automationOpenToolsetButton");
        TestSupport::clickSetting(panel, open);
        if (QTest::currentTestFailed())
            return;
        // The intrinsic L0 layer is listed for reference only: always on, not
        // switchable, and never written to the custom permission set.
        TestSupport::clickSetting(panel, control(QStringLiteral("automationCustomToolGroupExpand_application")));
        for (const auto &intrinsicId :
             {QStringLiteral("application.get_info"), QStringLiteral("application.get_status"),
              QStringLiteral("application.request_exit"),
              QStringLiteral("application.request_restart")}) {
            auto *intrinsic = control(QStringLiteral("automationCustomTool_%1").arg(intrinsicId));
            QVERIFY(intrinsic);
            QVERIFY(intrinsic->property("checked").toBool());
            QVERIFY(!intrinsic->isEnabled());
            QVERIFY(!option->customPermissionEnabled(intrinsicId));
        }
        auto *expand = control("automationCustomToolGroupExpand_tracks");
        auto *group = control("automationCustomToolGroupSwitch_tracks");
        auto *back = control("automationCloseToolsetButton");
        QVERIFY(group && expand && back);
        QVERIFY(!group->property("checked").toBool());
        QVERIFY(!control("automationCustomTool_tracks.rename"));
        TestSupport::clickSetting(panel, expand);
        auto *rename = control("automationCustomTool_tracks.rename");
        auto *list = control("automationCustomTool_tracks.list");
        QVERIFY(rename && list);
        TestSupport::clickSetting(panel, group);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(rename->property("checked").toBool() && list->property("checked").toBool());
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        TestSupport::clickSetting(panel, rename);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(group->property("checked").toBool());
        QVERIFY(!option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.list")));

        TestSupport::clickSetting(panel, back);
        auto *importLevel = control("automationImportControlLevelButton");
        TestSupport::clickSetting(panel, importLevel);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(rename->property("checked").toBool());
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        TestSupport::clickSetting(panel, open);
        TestSupport::clickSetting(panel, group);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!rename->property("checked").toBool() && !list->property("checked").toBool());
        TestSupport::clickSetting(panel, rename);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(group->property("checked").toBool());
        QVERIFY(!list->property("checked").toBool());
        TestSupport::clickSetting(panel, expand);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!control("automationCustomTool_tracks.rename"));
        TestSupport::clickSetting(panel, back);
        auto *level = control("automationControlLevel");
        TestSupport::chooseSetting(panel, level, TestSupport::settingIndex(level, int(AutomationOption::ControlLevel::Custom)));
        QCOMPARE(option->controlLevel, AutomationOption::ControlLevel::Custom);
        QVERIFY(!importLevel->isEnabled());

        TestSupport::clickSetting(panel, control("automationStdioConfigurationCopyButton"));
        if (QTest::currentTestFailed())
            return;
        QJsonParseError error;
        const auto config =
            QJsonDocument::fromJson(QGuiApplication::clipboard()->text().toUtf8(), &error).object();
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(QFileInfo(config.value(QStringLiteral("command")).toString()).isAbsolute());
        const auto args = config.value(QStringLiteral("args")).toArray();
        QVERIFY(args.contains(QStringLiteral("--include-tool=id:tracks.rename")));
        QVERIFY(!args.contains(QStringLiteral("--include-tool=id:tracks.list")));
        const auto levelFlag = args.toVariantList().indexOf(QStringLiteral("--control-level"));
        QVERIFY(levelFlag >= 0 && levelFlag + 1 < args.size());
        QCOMPARE(args.at(levelFlag + 1).toString(), QStringLiteral("l0"));
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        AutomationOption loaded;
        loaded.load(saved.value(QStringLiteral("automation")).toObject());
        QCOMPARE(loaded.controlLevel, AutomationOption::ControlLevel::Custom);
        QVERIFY(loaded.customPermissionEnabled(QStringLiteral("tracks.rename")));
        QVERIFY(!loaded.customPermissionEnabled(QStringLiteral("tracks.list")));
    }
    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto control = [&](const QString &name) { return TestSupport::settingsItem(reopened.bodyItem(), name); };
    TestSupport::clickSetting(reopened, control(QStringLiteral("automationOpenToolsetButton")));
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickSetting(reopened, control(QStringLiteral("automationCustomToolGroupExpand_tracks")));
    auto *rename = control(QStringLiteral("automationCustomTool_tracks.rename"));
    auto *list = control(QStringLiteral("automationCustomTool_tracks.list"));
    auto *group = control(QStringLiteral("automationCustomToolGroupSwitch_tracks"));
    QVERIFY(rename && list && group);
    QVERIFY(rename->property("checked").toBool() && group->property("checked").toBool());
    QVERIFY(!list->property("checked").toBool());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationServerReconfigurationUpdatesAccessAndConnectionDetails() {
    using namespace Automation::AutomationRuntimeStatus;
    namespace Mcp = AutomationWire::Mcp;
    const auto original = *appOptions->automation();
    const auto oldState = qApp->property(StateProperty);
    const auto oldEndpoint = qApp->property(EndpointProperty);
    const auto oldError = qApp->property(ErrorProperty);
    const auto restore = qScopeGuard([&] {
        qApp->setProperty(StateProperty, oldState);
        qApp->setProperty(EndpointProperty, oldEndpoint);
        qApp->setProperty(ErrorProperty, oldError);
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer occupiedPort;
    QVERIFY(occupiedPort.listen(QHostAddress::LocalHost, 0));
    const auto port = occupiedPort.serverPort();
    auto *options = appOptions->automation();
    options->mcpEnabled = false;
    options->rpcEnabled = false;
    options->controlPort = port;
    options->accessRoots = {directory.path()};
    options->controlLevel = AutomationOption::ControlLevel::L1;
    options->customPermissions.clear();
    SingleInstanceCoordinator coordinator(directory.path(), QUuid::createUuid().toString());
    Automation::EditorMcpController controller(*context->m_coreRuntime, *appOptions, coordinator,
                                               AppHostMode::Gui, {});
    const auto before = context->m_coreRuntime->documentVersion();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto control = [&](const QString &name) { return TestSupport::settingsItem(panel.bodyItem(), name); };
    auto *endpointCopy = control(QStringLiteral("automationStreamableHttpEndpointCopyButton"));
    auto *configCopy = control(QStringLiteral("automationStreamableHttpConfigurationCopyButton"));
    auto *jsonRpcCopy = control(QStringLiteral("automationJsonRpcEndpointCopyButton"));
    auto *descriptionCopy = control(QStringLiteral("automationOpenRpcUrlCopyButton"));
    QVERIFY(jsonRpcCopy && descriptionCopy);
    auto *enabled = control(QStringLiteral("automationMcpEnabled"));
    auto *rpcEnabled = control(QStringLiteral("automationRpcEnabled"));
    auto *portEditor = control(QStringLiteral("automationControlPortEdit"));
    QVERIFY(enabled && rpcEnabled && portEditor);
    const auto configuredEndpoint = [&] {
        return QStringLiteral("http://127.0.0.1:%1/mcp").arg(options->controlPort);
    };
    const auto configuredNativeEndpoint = [&] {
        return QStringLiteral("http://127.0.0.1:%1/automation/v1").arg(options->controlPort);
    };
    const auto checkNativeCopies = [&] {
        TestSupport::clickSetting(panel, jsonRpcCopy);
        QCOMPARE(QGuiApplication::clipboard()->text(), configuredNativeEndpoint());
        TestSupport::clickSetting(panel, descriptionCopy);
        QCOMPARE(QGuiApplication::clipboard()->text(), configuredNativeEndpoint() + "/openrpc.json");
    };
    checkNativeCopies();
    TestSupport::clickSetting(panel, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QGuiApplication::clipboard()->text(), configuredEndpoint());
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerDisabled);

    TestSupport::clickSetting(panel, enabled);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::Error);
    const auto error = controller.errorString();
    QVERIFY(!error.isEmpty());
    const auto visibleText = [&](const QString &text) {
        for (const auto &id : {QStringLiteral("automationRuntimeErrorValue"), QStringLiteral("automationRuntimeStateValue")}) {
            const auto *label = control(id);
            if (label && label->isVisible() && label->property("text").toString() == text) return true;
        }
        return false;
    };
    QTRY_VERIFY(visibleText(AutomationPage::tr("Error")));
    QTRY_VERIFY(visibleText(error));
    occupiedPort.close();
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QVERIFY(!visibleText(error));
    QCOMPARE(qApp->property(EndpointProperty).toString(), configuredEndpoint());
    QVERIFY(controller.nativeEndpoint().isEmpty());

    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    const auto checkRoutes = [&](const bool mcp, const bool rpc) {
        for (const bool native : {false, true}) {
            QNetworkRequest request{
                QUrl(native ? configuredNativeEndpoint() : configuredEndpoint())};
            request.setTransferTimeout(5000);
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/json"));
            request.setRawHeader("Accept", "application/json");
            const auto method = native ? QStringLiteral("application.get_status")
                                       : QString::fromLatin1(Mcp::ToolsListMethod);
            if (!native) {
                request.setRawHeader("Accept", "application/json, text/event-stream");
                request.setRawHeader("MCP-Protocol-Version", Mcp::ProtocolVersion);
                request.setRawHeader("Mcp-Method", Mcp::ToolsListMethod);
            }
            const auto message = Mcp::makeRequest(method, {}, {}, 1);
            const QScopedPointer<QNetworkReply> reply(
                network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact)));
            QTRY_VERIFY(reply->isFinished());
            QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                     (native ? rpc : mcp) ? 200 : 404);
        }
        QNetworkRequest description{QUrl(configuredNativeEndpoint() + "/openrpc.json")};
        description.setTransferTimeout(5000);
        description.setRawHeader("Accept", "application/json");
        const QScopedPointer<QNetworkReply> reply(network.get(description));
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                 rpc ? 200 : 404);
    };
    checkRoutes(true, false);
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_COMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    checkRoutes(true, true);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    QVERIFY(qApp->property(EndpointProperty).toString().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QVERIFY(options->rpcEnabled && !options->mcpEnabled);
    checkNativeCopies();
    checkRoutes(false, true);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    checkRoutes(true, true);
    if (QTest::currentTestFailed())
        return;

    const auto checkTrackAccess = [&](const bool allowed) {
        QNetworkRequest request{QUrl(configuredEndpoint())};
        request.setTransferTimeout(5000);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        request.setRawHeader("Accept", "application/json, text/event-stream");
        request.setRawHeader("MCP-Protocol-Version", Mcp::ProtocolVersion);
        request.setRawHeader("Mcp-Method", Mcp::ToolsCallMethod);
        request.setRawHeader("Mcp-Name", "tracks.list");
        const auto message = Mcp::makeRequest(
            QString::fromLatin1(Mcp::ToolsCallMethod),
            {
                {QStringLiteral("name"),      QStringLiteral("tracks.list")                },
                {QStringLiteral("arguments"),
                 QJsonObject{{QStringLiteral("document_id"), before.documentId.toString()}}}
        },
            {}, 1);
        const QScopedPointer<QNetworkReply> reply(
            network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact)));
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->error(), QNetworkReply::NoError);
        const auto body = reply->readAll();
        const auto response = QJsonDocument::fromJson(body).object();
        QVERIFY2(response.contains(QStringLiteral("result")), body.constData());
        const auto result = response.value(QStringLiteral("result")).toObject();
        const bool succeeded = !result.value(QStringLiteral("isError")).toBool();
        QVERIFY2(succeeded == allowed, body.constData());
        if (allowed) {
            QVERIFY2(result.value(QStringLiteral("structuredContent"))
                         .toObject()
                         .value(QStringLiteral("tracks"))
                         .isArray(),
                     body.constData());
        } else {
            QCOMPARE(result.value(QStringLiteral("structuredContent"))
                         .toObject()
                         .value(QStringLiteral("code"))
                         .toString(),
                     QStringLiteral("permission_denied"));
        }
        QNetworkRequest nativeRequest{QUrl(configuredNativeEndpoint())};
        nativeRequest.setHeader(QNetworkRequest::ContentTypeHeader,
                                QStringLiteral("application/json"));
        nativeRequest.setRawHeader("Accept", "application/json");
        const QJsonObject nativeMessage{
            {"jsonrpc", "2.0"                                                     },
            {"id",      1                                                         },
            {"method",  "tracks.list"                                             },
            {"params",  QJsonObject{{"document_id", before.documentId.toString()}}},
        };
        const QScopedPointer<QNetworkReply> nativeReply(network.post(
            nativeRequest, QJsonDocument(nativeMessage).toJson(QJsonDocument::Compact)));
        QTRY_VERIFY(nativeReply->isFinished());
        QCOMPARE(nativeReply->error(), QNetworkReply::NoError);
        const auto nativeResponse = QJsonDocument::fromJson(nativeReply->readAll()).object();
        QCOMPARE(nativeResponse.contains("result"), allowed);
        if (!allowed)
            QCOMPARE(nativeResponse.value("error")
                         .toObject()
                         .value("data")
                         .toObject()
                         .value("code")
                         .toString(),
                     QStringLiteral("permission_denied"));
    };
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;

    auto *level = control(QStringLiteral("automationControlLevel"));
    QVERIFY(level);
    TestSupport::chooseSetting(panel, level, TestSupport::settingIndex(level, int(AutomationOption::ControlLevel::Custom)));
    checkTrackAccess(false);
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickSetting(panel, control(QStringLiteral("automationOpenToolsetButton")));
    TestSupport::clickSetting(panel, control(QStringLiteral("automationCustomToolGroupExpand_tracks")));
    TestSupport::clickSetting(panel, control(QStringLiteral("automationCustomTool_tracks.list")));
    if (QTest::currentTestFailed())
        return;
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickSetting(panel, control(QStringLiteral("automationCloseToolsetButton")));

    QTcpServer nextPort;
    QVERIFY(nextPort.listen(QHostAddress::LocalHost, 0));
    const auto newPort = nextPort.serverPort();
    nextPort.close();
    TestSupport::enterSettingText(panel, portEditor, QString::number(newPort));
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    QTRY_COMPARE(qApp->property(EndpointProperty).toString(), configuredEndpoint());
    QCOMPARE(options->controlPort, newPort);
    QCOMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    checkNativeCopies();
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;
    QTcpServer releasedPort;
    QVERIFY(releasedPort.listen(QHostAddress::LocalHost, port));

    TestSupport::clickSetting(panel, configCopy);
    if (QTest::currentTestFailed())
        return;
    QJsonParseError parseError;
    const auto config =
        QJsonDocument::fromJson(QGuiApplication::clipboard()->text().toUtf8(), &parseError).object();
    QCOMPARE(parseError.error, QJsonParseError::NoError);
    QCOMPARE(config.value(QStringLiteral("url")).toString(), configuredEndpoint());
    TestSupport::clickSetting(panel, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QGuiApplication::clipboard()->text(), configuredEndpoint());
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_VERIFY(controller.nativeEndpoint().isEmpty());
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    checkRoutes(true, false);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    QVERIFY(qApp->property(EndpointProperty).toString().isEmpty());
    QVERIFY(controller.nativeEndpoint().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server disabled")));
    QTcpServer stoppedPort;
    QVERIFY(stoppedPort.listen(QHostAddress::LocalHost, newPort));
    stoppedPort.close();
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_COMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerDisabled);
    checkRoutes(false, true);
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_VERIFY(controller.nativeEndpoint().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server disabled")));
    QVERIFY(stoppedPort.listen(QHostAddress::LocalHost, newPort));

    TestSupport::clickSetting(panel, control(QStringLiteral("automationRandomizePort")));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(options->controlPort != newPort);
    checkNativeCopies();
    TestSupport::clickSetting(panel, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QGuiApplication::clipboard()->text(), configuredEndpoint());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::inferenceProviderSelectionDetectsDevicesAndDefersRestart() {
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto restore = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateInference({}, snapshot.get().inference)); });
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto version = runtime.documentVersion();
    const auto effective = ExecutionProviderUtils::effective();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *provider = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceExecutionProvider"));
    auto *devices = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceDevice"));
    QVERIFY(provider && devices);
    QCOMPARE(provider->property("displayText").toString(), QStringLiteral("CPU"));
    const auto publicSettings =
        runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
    QVERIFY(publicSettings && publicSettings.get().computeDevice);
    const auto &candidates = publicSettings.get().computeDevice->providerCandidates;
    QString gpuProvider;
    for (const auto option : {ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        const auto name = ExecutionProviderUtils::toString(option);
        const auto available = ExecutionProviderUtils::availableInBuild(option);
        const auto candidate = std::find_if(candidates.cbegin(), candidates.cend(),
                                            [&](const auto &value) { return value.id == name; });
        QVERIFY(candidate != candidates.cend());
        QCOMPARE(candidate->available, available);
        QCOMPARE(TestSupport::settingIndex(provider, name) >= 0, available);
        if (available) {
            if (gpuProvider.isEmpty())
                gpuProvider = name;
        } else {
            QVERIFY(!candidate->unavailableReason.isEmpty());
            const auto rejected =
                runtime.settings().updateComputeDevice({}, {.executionProvider = name});
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::InvalidArgument);
            QCOMPARE(rejected.getError().fieldPath, QStringLiteral("execution_provider"));
            const auto unchanged = runtime.settings().getSettings();
            QVERIFY(unchanged);
            QCOMPARE(unchanged.get(), snapshot.get());
        }
    }
    const auto chooseProvider = [&](const QString &name) {
        TestSupport::chooseSetting(panel, provider, TestSupport::settingIndex(provider, name));
        deferRestart(panel);
    };
    if (!gpuProvider.isEmpty()) {
        chooseProvider(gpuProvider);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY_WITH_TIMEOUT(
            devices->isEnabled() || provider->property("displayText").toString() == QStringLiteral("CPU"), 10000);
        if (devices->isEnabled()) {
            TestSupport::chooseSetting(panel, devices, 1);
            if (QTest::currentTestFailed())
                return;
            QVERIFY(!appOptions->inference()->selectedGpuId.isEmpty());
            QVERIFY(appOptions->inference()->selectedGpuIndex >= 0);
            AppOptions persisted;
            QCOMPARE(persisted.inference()->selectedGpuId, appOptions->inference()->selectedGpuId);
            TestSupport::chooseSetting(panel, devices, 0);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(appOptions->inference()->selectedGpuIndex, -1);
            QVERIFY(appOptions->inference()->selectedGpuId.isEmpty());
            chooseProvider(QStringLiteral("CPU"));
            if (QTest::currentTestFailed())
                return;
        }
    }
    QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
    QVERIFY(!devices->isVisible() || !devices->isEnabled());
    AppOptions persisted;
    QCOMPARE(persisted.inference()->executionProvider, QStringLiteral("CPU"));
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(runtime.documentVersion(), version);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::gpuDetectionFiltersDevicesAndDiscardsStaleReplies_data() {
    QTest::addColumn<bool>("noUsableDevices");
    QTest::addColumn<bool>("switchToCpu");
    QTest::newRow("filter-and-restore-selected-id") << false << false;
    QTest::newRow("no-usable-device-falls-back-to-cpu") << true << false;
    QTest::newRow("ignore-gpu-result-after-selecting-cpu") << false << true;
}

void ApplicationGuiTests::gpuDetectionFiltersDevicesAndDiscardsStaleReplies() {
    QFETCH(bool, noUsableDevices);
    QFETCH(bool, switchToCpu);
    QString gpuProvider;
    for (const auto provider : {ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        if (ExecutionProviderUtils::availableInBuild(provider)) {
            gpuProvider = ExecutionProviderUtils::toString(provider);
            break;
        }
    }
    if (gpuProvider.isEmpty())
        QSKIP("This build has no GPU execution provider for the device selection page");

    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto version = runtime.documentVersion();
    const auto document = TestSupport::projectSnapshot(*context->m_appModel);
    const auto effective = ExecutionProviderUtils::effective();
    const auto publicBefore =
        runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
    QVERIFY(publicBefore && publicBefore.get().computeDevice);
    const auto effectiveDevice = publicBefore.get().computeDevice->effective;
    const auto verifyDeferredDevice = [&](const GpuInfo &gpu) {
        const auto current =
            runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
        QVERIFY(current && current.get().computeDevice);
        const auto &device = *current.get().computeDevice;
        QCOMPARE(device.configured.executionProvider, gpuProvider);
        QCOMPARE(device.configured.gpuIndex, gpu.index);
        QCOMPARE(device.configured.gpuId, gpu.deviceId);
        QCOMPARE(device.effective, effectiveDevice);
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("execution_provider")));
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("gpu_index")));
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("gpu_id")));
    };
    const auto *undo = historyManager->nextUndoEntry();
    const auto low = GpuInfo{3, QStringLiteral("Low-memory test device"),
                             QStringLiteral("55556666"), 512ULL * 1024 * 1024};
    const auto selected = GpuInfo{27, QStringLiteral("Selected test device"),
                                  QStringLiteral("11112222"), 16ULL * 1024 * 1024 * 1024};
    const auto alternate = GpuInfo{12, QStringLiteral("Alternate test device"),
                                   QStringLiteral("33334444"), 8ULL * 1024 * 1024 * 1024};
    const QList<GpuInfo> listed =
        noUsableDevices ? QList<GpuInfo>{low} : QList<GpuInfo>{low, alternate, selected};
    QSemaphore entered;
    QSemaphore release;
    QString requestedProvider;
    std::unique_ptr<AppOptionsDialog> page;
    const auto cleanup = qScopeGuard([&] {
        release.release();
        QThreadPool::globalInstance()->waitForDone();
        if (page)
            page->close();
        page.reset();
        QVERIFY(runtime.settings().updateInference({}, original.get().inference));
    });
    auto configured = original.get().inference;
    configured.executionProvider = QStringLiteral("CPU");
    configured.selectedGpuId = selected.deviceId;
    configured.selectedGpuIndex = 99;
    QVERIFY(runtime.settings().updateInference({}, configured));
    const auto detect = [&](const QString &provider) {
        requestedProvider = provider;
        entered.release();
        release.acquire();
        return listed;
    };
    page = std::make_unique<AppOptionsDialog>(nullptr, OptionPageInputs{.gpuDetector = detect});
    openOptionsPage(*page, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *provider = TestSupport::settingsItem(page->bodyItem(), QStringLiteral("inferenceExecutionProvider"));
    auto *devices = TestSupport::settingsItem(page->bodyItem(), QStringLiteral("inferenceDevice"));
    QVERIFY(provider && devices);
    QFutureWatcher<QList<GpuInfo>> *watcher = nullptr;
    for (auto *candidate : page->findChildren<QFutureWatcherBase *>()) {
        if (auto *gpuWatcher = dynamic_cast<QFutureWatcher<QList<GpuInfo>> *>(candidate))
            watcher = gpuWatcher;
    }
    QVERIFY(watcher);
    QSignalSpy delivered(watcher, &QFutureWatcherBase::finished);
    QCOMPARE(provider->property("displayText").toString(), QStringLiteral("CPU"));

    TestSupport::chooseSetting(*page, provider, TestSupport::settingIndex(provider, gpuProvider));
    deferRestart(*page);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE_WITH_TIMEOUT(entered.available(), 1, 10000);
    entered.acquire();
    QCOMPARE(requestedProvider, gpuProvider);
    QCOMPARE(provider->property("displayText").toString(), gpuProvider);
    QVERIFY(!devices->isEnabled());
    if (switchToCpu) {

        TestSupport::chooseSetting(*page, provider, TestSupport::settingIndex(provider, QStringLiteral("CPU")));
        deferRestart(*page);
        if (QTest::currentTestFailed())
            return;
    }
    release.release();
    QTRY_COMPARE_WITH_TIMEOUT(delivered.size(), 1, 10000);
    if (switchToCpu || noUsableDevices) {
        QCOMPARE(provider->property("displayText").toString(), QStringLiteral("CPU"));
        QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
        QVERIFY(!devices->isEnabled());
        if (switchToCpu)
            QVERIFY(!devices->isVisible());
    } else {
        QVERIFY(devices->isEnabled());
        QCOMPARE(devices->property("selectedValue").toString(), selected.deviceId);
        QVERIFY(devices->property("displayText").toString().contains(selected.description));
        int alternateIndex = -1;
        for (int index = 0; index < devices->property("count").toInt(); ++index) {
            const auto id = TestSupport::settingValueAt(devices, index).toString();
            QVERIFY(id != low.deviceId);
            if (id == alternate.deviceId)
                alternateIndex = index;
        }
        QVERIFY(alternateIndex >= 0);

        const auto retainedDevice = runtime.settings().getSettings();
        QVERIFY(retainedDevice);
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        TestSupport::chooseSetting(*page, devices, alternateIndex);
        const auto afterDeviceFailure = runtime.settings().getSettings();
        QVERIFY(afterDeviceFailure);
        QCOMPARE(afterDeviceFailure.get().inference.selectedGpuId,
                 retainedDevice.get().inference.selectedGpuId);
        QCOMPARE(afterDeviceFailure.get().inference.selectedGpuIndex,
                 retainedDevice.get().inference.selectedGpuIndex);
        QCOMPARE(devices->property("selectedValue").toString(), selected.deviceId);
        QCOMPARE(runtime.documentVersion(), version);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        QVERIFY(writeFailure.restore());
        TestSupport::chooseSetting(*page, devices, alternateIndex);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appOptions->inference()->selectedGpuId, alternate.deviceId);
        QCOMPARE(appOptions->inference()->selectedGpuIndex, alternate.index);
        verifyDeferredDevice(alternate);
        if (QTest::currentTestFailed())
            return;
        AppOptions persisted;
        QCOMPARE(persisted.inference()->selectedGpuId, alternate.deviceId);
        QCOMPARE(persisted.inference()->selectedGpuIndex, alternate.index);
        TestSupport::chooseSetting(*page, devices, 0);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(appOptions->inference()->selectedGpuId.isEmpty());
        QCOMPARE(appOptions->inference()->selectedGpuIndex, -1);
    }
    AppOptions persisted;
    QCOMPARE(persisted.inference()->executionProvider, provider->property("displayText").toString());
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}

void ApplicationGuiTests::inferenceInputsPersistAcrossReopening() {
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().inference;
    const auto restore = qScopeGuard([&] { runtime.settings().updateInference({}, original); });
    const auto steps = original.samplingSteps == 37 ? 23 : 37;
    const auto autoStart = !original.autoStartInference;
    const auto cpuVocoder = !original.runVocoderOnCpu;
    const auto effective = ExecutionProviderUtils::effective();
    const auto publicBefore = runtime.settings().queryPublicSettings({QStringLiteral("render")});
    QVERIFY(publicBefore && publicBefore.get().render);
    const auto effectiveRender = publicBefore.get().render->effective;
    const auto verifyDeferredRender = [&] {
        const auto current = runtime.settings().queryPublicSettings({QStringLiteral("render")});
        QVERIFY(current && current.get().render);
        const auto &render = *current.get().render;
        QCOMPARE(render.configured.samplingSteps, steps);
        QCOMPARE(render.effective.samplingSteps, steps);
        QCOMPARE(render.configured.autoStartInference, autoStart);
        QCOMPARE(render.effective.autoStartInference, autoStart);
        QCOMPARE(render.configured.runVocoderOnCpu, cpuVocoder);
        QCOMPARE(render.effective.runVocoderOnCpu, effectiveRender.runVocoderOnCpu);
        QCOMPARE(render.restartRequiredFields, QStringList{QStringLiteral("run_vocoder_on_cpu")});
    };

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Inference);
        if (QTest::currentTestFailed())
            return;
        auto *sampling = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceSamplingStepsEdit"));
        auto *automatic = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceAutoStart"));
        auto *vocoder = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceRunVocoderOnCpu"));
        QVERIFY(sampling);
        QVERIFY(automatic);
        QVERIFY(vocoder);
        QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());

        TestSupport::clickSetting(panel, automatic);
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().inference.autoStartInference, original.autoStartInference);
        QCOMPARE(automatic->property("checked").toBool(), original.autoStartInference);

        TestSupport::clickSetting(panel, vocoder);
        QCOMPARE(vocoder->property("checked").toBool(), original.runVocoderOnCpu);
        QVERIFY(!restartPrompt(panel));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(writeFailure.restore());

        TestSupport::clickSetting(panel, sampling);
        QTRY_VERIFY(sampling->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QGuiApplication::clipboard()->clear();
        TestSupport::clickTextEditAction(
            *sampling, QCoreApplication::translate("QLineEdit", "&Copy").remove(u'&'));
        QCOMPARE(QGuiApplication::clipboard()->text(), QLocale().toString(original.samplingSteps));
        QTRY_VERIFY(sampling->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QTest::keyClick(&panel, Qt::Key_Backspace);
        QCOMPARE(sampling->property("text").toString(), QString{});
        const auto whileTyping = runtime.settings().getSettings();
        QVERIFY(whileTyping);
        QCOMPARE(whileTyping.get().inference.samplingSteps, original.samplingSteps);
        QGuiApplication::clipboard()->setText(QLocale().toString(steps));
        TestSupport::clickTextEditAction(
            *sampling, QCoreApplication::translate("QLineEdit", "&Paste").remove(u'&'));
        QCOMPARE(sampling->property("text").toString(), QLocale().toString(steps));
        QTest::keyClick(&panel, Qt::Key_Tab);

        TestSupport::clickSetting(panel, automatic);
        QCOMPARE(automatic->property("checked").toBool(), autoStart);

        TestSupport::clickSetting(panel, vocoder);
        deferRestart(panel);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(vocoder->property("checked").toBool(), cpuVocoder);

        const auto changed = runtime.settings().getSettings();
        QVERIFY(changed);
        QCOMPARE(changed.get().inference.samplingSteps, steps);
        QCOMPARE(changed.get().inference.autoStartInference, autoStart);
        QCOMPARE(changed.get().inference.runVocoderOnCpu, cpuVocoder);
        verifyDeferredRender();
        if (QTest::currentTestFailed())
            return;
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        const auto inference = saved.value(QStringLiteral("inference")).toObject();
        QCOMPARE(inference.value(QStringLiteral("samplingSteps")).toInt(), steps);
        QCOMPARE(inference.value(QStringLiteral("autoStartInfer")).toBool(), autoStart);
        QCOMPARE(inference.value(QStringLiteral("runVocoderOnCpu")).toBool(), cpuVocoder);
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    const auto *sampling = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("inferenceSamplingStepsEdit"));
    const auto *automatic = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("inferenceAutoStart"));
    const auto *vocoder = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("inferenceRunVocoderOnCpu"));
    QVERIFY(sampling);
    QVERIFY(automatic);
    QVERIFY(vocoder);
    QCOMPARE(QLocale().toInt(sampling->property("text").toString()), steps);
    QCOMPARE(automatic->property("checked").toBool(), autoStart);
    QCOMPARE(vocoder->property("checked").toBool(), cpuVocoder);
    verifyDeferredRender();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::cacheCleanupRequiresConfirmationAndRefreshesThePage() {
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir cacheDirectory;
    QVERIFY(cacheDirectory.isValid());
    const auto originalDirectory = appOptions->inference()->cacheDirectory;
    const auto restore =
        qScopeGuard([&] { appOptions->inference()->cacheDirectory = originalDirectory; });
    appOptions->inference()->cacheDirectory = cacheDirectory.path();
    const auto cachePath = cacheDirectory.filePath(
        QStringLiteral("infer-duration-output-%1.json").arg(QString(40, QLatin1Char('a'))));
    const auto otherPath = cacheDirectory.filePath(QStringLiteral("user-note.txt"));
    for (const auto &path : {cachePath, otherPath}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("test data"), qint64(9));
    }

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *clean = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceCleanCache"));
    auto *refresh = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceScanCache"));
    auto *stats = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceCacheStats"));
    QVERIFY(clean);
    QVERIFY(refresh);
    QVERIFY(stats);
    QTRY_VERIFY(clean->isEnabled());
    QVERIFY(refresh->isEnabled());
    const auto scannedText = stats->property("text").toString();
    QVERIFY(!scannedText.isEmpty());
    TestSupport::revealSetting(panel, clean);

    const auto respondToConfirmation = [&](const bool accept) {
        bool responded = false;
        const TestSupport::ModalDialogResponse<MessageDialog> respond([&](MessageDialog &dialog) {
            QVERIFY(QGuiApplication::modalWindow() == &dialog);
            QVERIFY(dialog.transientParent() == &panel);
            const auto label = InferencePage::tr(accept ? "Clean Up" : "Cancel");
            responded = TestSupport::clickDialogButton(dialog, label);
            QVERIFY(responded);
        });
        const auto position = clean->mapToScene(clean->boundingRect().center());
        QTest::mouseClick(&panel, Qt::LeftButton, {}, position.toPoint());
        QVERIFY(responded);
    };

    respondToConfirmation(false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFileInfo::exists(cachePath));
    QVERIFY(QFileInfo::exists(otherPath));
    QCOMPARE(stats->property("text").toString(), scannedText);
    QVERIFY(clean->isEnabled());

    respondToConfirmation(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(refresh->isEnabled());
    QVERIFY(!QFileInfo::exists(cachePath));
    QCOMPARE(stats->property("text").toString(), InferencePage::tr("No cache files"));
    QVERIFY(!clean->isEnabled());
    QVERIFY(QFileInfo::exists(otherPath));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::enablingRecoveryProtectsUnsavedWork() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    auto general = settings.get().general;
    const auto restoreOptions = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    // Snapshots have to happen inside the test instead of thirty seconds later.
    scheduler->setTimings(20, 20, 5);
    const auto restoreTimings = qScopeGuard([scheduler] { scheduler->setTimings(30000, 300000, 1000); });

    general.autoRecoveryEnabled = false;
    QVERIFY(runtime.settings().updateGeneral({}, general));

    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Unsaved work");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    QVERIFY(!historyManager->isOnSavePoint());
    // Nothing may be written while the option is off, even with the short test timings.
    QTest::qWait(200);
    QVERIFY(AutoRecover::pendingBackups().isEmpty());

    // Switching the option back on has to protect the work that is already unsaved.
    general.autoRecoveryEnabled = true;
    QVERIFY(runtime.settings().updateGeneral({}, general));
    QTRY_VERIFY_WITH_TIMEOUT(!AutoRecover::pendingBackups().isEmpty(), 5000);
}

// Returning to the save point must not adopt changes another program made to the project file: the
// baseline belongs to the last load or save, so a later crash still detaches from that file.
void ApplicationGuiTests::undoToSavePointKeepsTheSavedFileBaseline() {
    auto &runtime = *context->m_coreRuntime;
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    scheduler->setTimings(20, 20, 5);
    const auto restoreTimings =
        qScopeGuard([scheduler] { scheduler->setTimings(30000, 300000, 1000); });

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto projectPath = directory.filePath(QStringLiteral("Baseline.dspx"));
    QVERIFY(runtime.documents().saveDocument(commandContext(), projectPath));
    QVERIFY(historyManager->isOnSavePoint());
    const auto savedSize = QFileInfo(projectPath).size();
    QVERIFY(savedSize > 0);

    Automation::TrackDraftDto firstEdit;
    firstEdit.name = QStringLiteral("First edit");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, firstEdit));
    QVERIFY(!historyManager->isOnSavePoint());

    // Another program rewrites the project file while this document stays open.
    {
        QFile file(projectPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(file.write(QByteArrayLiteral("{}")) == 2);
    }
    QVERIFY(QFileInfo(projectPath).size() != savedSize);

    historyManager->undo();
    QVERIFY(historyManager->isOnSavePoint());
    // The transition back to the save point is where the file used to be read again.
    QTest::qWait(100);

    Automation::TrackDraftDto secondEdit;
    secondEdit.name = QStringLiteral("Second edit");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, secondEdit));
    QTRY_VERIFY_WITH_TIMEOUT(!AutoRecover::pendingBackups().isEmpty(), 5000);
    const auto backups = AutoRecover::pendingBackups();
    const auto written = std::find_if(backups.cbegin(), backups.cend(), [&](const auto &metadata) {
        return QFileInfo(metadata.originalPath).fileName() == QFileInfo(projectPath).fileName();
    });
    QVERIFY(written != backups.cend());
    QVERIFY(written->hasBaseline);
    QCOMPARE(written->baselineSize, savedSize);
}
