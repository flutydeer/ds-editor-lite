#include "tst_native_desktop.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/EditorApplication.h"
#include "Utils/ApplicationLocale.h"
#include "Model/AppStatus/AppStatus.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/ClipboardSnapshot.h"

#include <lite/PackageManager/PackageManager.h>
#include <QFileInfo>
#include "UI/Dialogs/Base/MessageDialog.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QProcess>
#include <QProcessEnvironment>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>

#include <QtTest/QTest>
#include <cstdio>

namespace {
    constexpr auto interactionStarted = "DSEL_TEST_GUI_LIFECYCLE: interaction";
    constexpr auto cleanupStarted = "DSEL_TEST_GUI_LIFECYCLE: cleanup";

    void announcePhase(const char *message) {
        std::puts(message);
        std::fflush(stdout);
    }
}

NativeDesktopTests::NativeDesktopTests() = default;
NativeDesktopTests::~NativeDesktopTests() = default;

void NativeDesktopTests::initMain() {
    ApplicationLocale::initialize();
    AppEnvironment::configureGuiPlatform();
}

QScopeGuard<void (*)()> NativeDesktopTests::beginIsolatedDesktopInteraction() {
    announcePhase(interactionStarted);
    return qScopeGuard(+[] { announcePhase(cleanupStarted); });
}

void NativeDesktopTests::runIsolatedDesktopCase(std::chrono::seconds interactionTimeout) {
    using namespace std::chrono_literals;
    constexpr auto fixtureTimeout = 30s;
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("DSEL_TEST_GUI_LIFECYCLE"), QStringLiteral("1"));
    child.setProcessEnvironment(environment);
    child.setProcessChannelMode(QProcess::MergedChannels);
    auto testCase = QString::fromLatin1(QTest::currentTestFunction());
    if (const auto *tag = QTest::currentDataTag(); tag && *tag)
        testCase += ':' + QString::fromLatin1(tag);
    QElapsedTimer elapsed;
    elapsed.start();
    qInfo() << "Starting isolated desktop case:" << testCase;
    QEventLoop wait;
    QTimer deadline;
    deadline.setSingleShot(true);
    deadline.setTimerType(Qt::PreciseTimer);
    connect(&deadline, &QTimer::timeout, &wait, &QEventLoop::quit);
    connect(&child, &QProcess::finished, &wait, &QEventLoop::quit);
    QByteArray output;
    auto phase = QStringLiteral("setup");
    const auto startPhase = [&](const QString &next, std::chrono::seconds budget) {
        qInfo() << "Isolated desktop case entered" << next << testCase
                << "elapsed ms:" << elapsed.elapsed();
        phase = next;
        deadline.start(budget);
    };
    connect(&child, &QProcess::readyRead, &wait, [&] {
        while (child.canReadLine()) {
            const auto line = child.readLine();
            output += line;
            const auto message = QByteArrayView(line).trimmed();
            if (phase == QStringLiteral("setup") && message == interactionStarted)
                startPhase(QStringLiteral("interaction"), interactionTimeout);
            else if (phase == QStringLiteral("interaction") && message == cleanupStarted)
                startPhase(QStringLiteral("cleanup"), fixtureTimeout);
        }
    });
    deadline.start(fixtureTimeout);
    child.start(QCoreApplication::applicationFilePath(), {testCase, QStringLiteral("-v1")});
    QVERIFY2(child.waitForStarted(), qPrintable(child.errorString()));
    // An X11 clipboard owner must process events while its child requests clipboard data.
    if (child.state() != QProcess::NotRunning)
        wait.exec();
    const bool completed = child.state() == QProcess::NotRunning;
    const auto finalPhase = phase;
    if (!completed) {
        child.kill();
        child.waitForFinished(5000);
    }
    output += child.readAll();
    qInfo() << "Isolated desktop case finished:" << testCase << "elapsed ms:" << elapsed.elapsed()
            << "completed:" << completed << "exit code:" << child.exitCode();
    const auto failure = output.indexOf("FAIL!");
    const auto diagnostic = failure < 0 ? output.right(3500) : output.mid(failure, 3500);
    QVERIFY2(completed, qPrintable(QStringLiteral("Timed out during %1:\n%2")
                                       .arg(finalPhase, QString::fromUtf8(diagnostic))));
    QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0,
             qPrintable(QStringLiteral("Child exit code %1:\n%2")
                            .arg(child.exitCode())
                            .arg(QString::fromUtf8(diagnostic))));
}

bool NativeDesktopTests::eventFilter(QObject *object, QEvent *event) {
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride ||
        event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease ||
        event->type() == QEvent::MouseButtonDblClick || event->type() == QEvent::MouseMove ||
        event->type() == QEvent::Shortcut || event->type() == QEvent::TouchBegin ||
        event->type() == QEvent::TouchUpdate || event->type() == QEvent::TouchEnd ||
        event->type() == QEvent::TouchCancel) {
        auto detail =
            QStringLiteral("%1/%2 [%3] event=%4 spontaneous=%5")
                .arg(object->parent()
                         ? QString::fromLatin1(object->parent()->metaObject()->className())
                         : QString{},
                     QString::fromLatin1(object->metaObject()->className()), object->objectName())
                .arg(event->type())
                .arg(event->spontaneous());
        if (auto *key = dynamic_cast<QKeyEvent *>(event))
            detail += QStringLiteral(" key=%1 modifiers=%2 native=%3 scan=%4 repeat=%5")
                          .arg(key->key())
                          .arg(key->modifiers().toInt())
                          .arg(key->nativeVirtualKey())
                          .arg(key->nativeScanCode())
                          .arg(key->isAutoRepeat());
        if (auto *shortcut = dynamic_cast<QShortcutEvent *>(event))
            detail += QStringLiteral(" sequence=%1").arg(shortcut->key().toString());
        if (auto *mouse = dynamic_cast<QMouseEvent *>(event))
            detail += QStringLiteral(" button=%1 local=%2,%3 global=%4,%5 buttons=%6")
                          .arg(mouse->button())
                          .arg(mouse->position().x())
                          .arg(mouse->position().y())
                          .arg(mouse->globalPosition().x())
                          .arg(mouse->globalPosition().y())
                          .arg(mouse->buttons().toInt());
        recentInput.append(detail);
        if (recentInput.size() > 12)
            recentInput.removeFirst();
    }
    if (event->type() == QEvent::Show) {
        if (auto *message = qobject_cast<MessageDialog *>(object);
            message && message->statusIcon() == MessageDialog::StatusIcon::Critical) {
            const auto diagnostic = QStringLiteral("Unexpected error: %1: %2")
                                        .arg(message->title(), message->message()) +
                                    '\n' + recentInput.join('\n');
            QTest::qFail(qPrintable(diagnostic), __FILE__, __LINE__);
            // Close after exec() enters its event loop so unattended runs can finish.
            QTimer::singleShot(0, message, [message] { message->reject(); });
        }
    }
    return QObject::eventFilter(object, event);
}

void NativeDesktopTests::initTestCase() {
    qApp->installEventFilter(this);
    AppEnvironment::postInit(AppHostMode::Gui);
    if (qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE"))
        return;
    const auto root = TestSupport::voicebankRoot();
    QVERIFY2(QFileInfo(root).isAbsolute() && QFileInfo(root).isDir(), qPrintable(root));
    application = std::make_unique<GuiAppFixture>();
    QVERIFY2(application->initialize(true, {root}), qPrintable(application->error));
    packageManager->initialize({root});
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
    savedClipboard = std::make_unique<TestSupport::ClipboardSnapshot>();
}

void NativeDesktopTests::cleanupTestCase() {
    savedClipboard.reset();
    application.reset();
    qApp->removeEventFilter(this);
}

QTEST_MAIN_WRAPPER(NativeDesktopTests,
                   QTEST_QAPP_SETUP(EditorApplication) QTEST_DISABLE_KEYPAD_NAVIGATION)
