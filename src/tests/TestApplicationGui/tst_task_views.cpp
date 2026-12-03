#include "tst_application_gui.h"
#include "../TestSupport/QuickItems.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "UI/Window/TaskWindow.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

#include <QAbstractButton>
#include <QQuickWidget>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QtTest/QTest>

namespace {
    class HeldTask final : public Task {
    public:
        explicit HeldTask(const TaskStatus &initial, const TaskStatus &running)
            : m_running(running) {
            setStatus(initial);
        }

        void allowFinish() { m_finished.release(); }

    private:
        void runTask() override {
            setStatus(m_running);
            m_finished.acquire();
        }

        TaskStatus m_running;
        QSemaphore m_finished;
    };

    bool nameProject(AppContext &project, const QString &name) {
        const SingletonRegistry::Scope scope(project.services());
        auto &runtime = *project.m_coreRuntime;
        return bool(runtime.documents().commitOpenedDocument(
            {.expected = runtime.documentVersion()},
            Automation::DocumentAutomationFacade::newDocumentDraft(true), {}, name, true));
    }

    QQuickItem *namedItem(QQuickItem *root, const QString &name) {
        return TestSupport::findQuickItem(root, [&name](QQuickItem *item) {
            return item->objectName() == name;
        });
    }

    QQuickItem *taskRow(QQuickItem *root, const QString &title) {
        return TestSupport::findQuickItem(root, [&title](QQuickItem *item) {
            if (item->objectName() != QStringLiteral("taskRow"))
                return false;
            const auto *label = namedItem(item, QStringLiteral("taskTitle"));
            return label && label->property("text").toString() == title;
        });
    }
}

void ApplicationGuiTests::taskRowsFollowProjectScopedUpdates() {
    AppContext harmony(*context);
    QVERIFY(nameProject(*context, QStringLiteral("Moonlight")));
    QVERIFY(nameProject(harmony, QStringLiteral("Harmony")));

    HeldTask render({.progress = 45,
                     .title = QStringLiteral("Render guide audio"),
                     .message = QStringLiteral("Rendering audio resources")},
                    {});
    const auto exportAudio = [&] {
        const SingletonRegistry::Scope scope(harmony.services());
        return std::make_unique<HeldTask>(
            TaskStatus{.title = QStringLiteral("Export audio"),
                       .message = QStringLiteral("Waiting to start")},
            TaskStatus{.progress = 30,
                       .maximum = 50,
                       .minimum = 10,
                       .runningStatus = TaskGlobal::Warning,
                       .title = QStringLiteral("Export stems"),
                       .message = QStringLiteral("Encoding vocals")});
    }();

    taskManager->addTask(&render);
    auto removeRender = qScopeGuard([&] { taskManager->removeTask(&render); });
    TaskWindow tasks;
    tasks.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tasks));
    auto *view = tasks.findChild<QQuickWidget *>();
    QVERIFY(view && view->rootObject());
    auto *list = view->rootObject();
    const QString rendering = QStringLiteral("Moonlight \u2014 Render guide audio");
    const QString queued = QStringLiteral("Harmony \u2014 Export audio");
    const QString exporting = QStringLiteral("Harmony \u2014 Export stems");

    QQuickItem *row = nullptr;
    QTRY_VERIFY(row = taskRow(list, rendering));
    auto *progress = namedItem(row, QStringLiteral("taskRowProgress"));
    QVERIFY(progress);
    QCOMPARE(progress->property("value").toReal(), 45.0);

    taskManager->addTask(exportAudio.get());
    auto removeExport = qScopeGuard([&] { taskManager->removeTask(exportAudio.get()); });
    QTRY_VERIFY(taskRow(list, queued));
    taskManager->removeTask(&render);
    removeRender.dismiss();
    QTRY_VERIFY(!taskRow(list, rendering));

    const auto allowExit = qScopeGuard([&] {
        exportAudio->allowFinish();
        taskManager->wait();
    });
    taskManager->startTask(exportAudio.get());
    QTRY_VERIFY(row = taskRow(list, exporting));
    QVERIFY(!taskRow(list, queued));
    const auto *message = namedItem(row, QStringLiteral("taskMessage"));
    progress = namedItem(row, QStringLiteral("taskRowProgress"));
    QVERIFY(message && progress);
    QCOMPARE(message->property("text").toString(), QStringLiteral("Encoding vocals"));
    QCOMPARE(progress->property("position").toReal(), 0.5);
    QCOMPARE(progress->property("statusColor").value<QColor>(),
             ThemeManager::instance()->semanticColor(QStringLiteral("status.warning")));

    exportAudio->allowFinish();
    QTRY_VERIFY(exportAudio->stopped());
    taskManager->removeTask(exportAudio.get());
    removeExport.dismiss();
    QTRY_VERIFY(!taskRow(list, exporting));
}

void ApplicationGuiTests::taskDialogReportsProgressAndCancels_data() {
    QTest::addColumn<bool>("workflowCallback");
    QTest::newRow("registered-task") << false;
    QTest::newRow("workflow-callback") << true;
}

void ApplicationGuiTests::taskDialogReportsProgressAndCancels() {
    QFETCH(bool, workflowCallback);
    HeldTask task({.isIndetermine = true,
                   .title = QStringLiteral("Import audio"),
                   .message = QStringLiteral("Preparing tracks")},
                  {.progress = 25,
                   .maximum = 45,
                   .minimum = 5,
                   .title = QStringLiteral("Import audio"),
                   .message = QStringLiteral("Decoding vocals")});
    taskManager->addTask(&task);
    const auto release = qScopeGuard([&] {
        task.allowFinish();
        taskManager->wait();
        taskManager->removeTask(&task);
    });

    TaskDialog dialog(&task);
    int callbacks = 0;
    if (workflowCallback) {
        dialog.setCancelCallback([&] {
            ++callbacks;
            task.terminate();
        });
    }
    QSignalSpy cancellation(&dialog, &ProgressDialog::canceled);
    QSignalSpy accepted(&dialog, &QDialog::accepted);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCOMPARE(dialog.message(), QStringLiteral("Preparing tracks"));
    auto *view = dialog.body()->findChild<QQuickWidget *>();
    QVERIFY(view && view->rootObject());
    auto *bar = view->rootObject();
    QVERIFY(bar->property("indeterminate").toBool());
    const auto first = view->grabFramebuffer();
    QVERIFY(!first.isNull());
    QTRY_VERIFY(view->grabFramebuffer() != first);

    taskManager->startTask(&task);
    QTRY_COMPARE(dialog.message(), QStringLiteral("Decoding vocals"));
    QVERIFY(!bar->property("indeterminate").toBool());
    QCOMPARE(bar->property("position").toReal(), 0.5);

    auto *box = dialog.buttonBar()->buttonBox();
    QAbstractButton *cancel = nullptr;
    QAbstractButton *hide = nullptr;
    for (auto *button : box->buttons()) {
        if (box->buttonRole(button) == QDialogButtonBox::RejectRole)
            cancel = button;
        else if (box->buttonRole(button) == QDialogButtonBox::AcceptRole)
            hide = button;
    }
    QVERIFY(cancel && hide);
    const auto click = [&dialog](QAbstractButton &button) {
        QTest::mouseClick(dialog.windowHandle(), Qt::LeftButton, Qt::NoModifier,
                          button.mapTo(&dialog, button.rect().center()));
    };
    click(*hide);
    QTRY_VERIFY(!dialog.isVisible());
    QVERIFY(!task.terminated());
    QVERIFY(!task.stopped());
    QCOMPARE(cancellation.count(), 0);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    click(*cancel);
    QTRY_VERIFY(task.terminated());
    QCOMPARE(cancellation.count(), 1);
    QCOMPARE(callbacks, workflowCallback ? 1 : 0);
    QVERIFY(dialog.isVisible());
    task.allowFinish();
    QTRY_VERIFY(task.stopped() && !dialog.isVisible());
    QCOMPARE(accepted.count(), 2);
}
