#include "WindowChromeCapture.h"

#include "Model/AppOptions/AppOptions.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include <QQuickItem>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QTimer>
#include <QFile>
#include <QSaveFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QWindow>
#include <QCursor>
#include <QEventLoop>
#include <QPointer>
#include <QRegion>
#include <QScreen>

namespace {
    // Let the first paint and initial document settle on a cold CI runner.
    constexpr int kDefaultDelayMs = 6000;

    QJsonArray rectJson(const QRect &rect) {
        return {rect.x(), rect.y(), rect.width(), rect.height()};
    }

    QJsonArray marginsJson(const QMargins &margins) {
        return {margins.left(), margins.top(), margins.right(), margins.bottom()};
    }
} // namespace

void WindowChromeCapture::movePointerAway(QQuickWindow &window) {
    const QPointer<QQuickWindow> target(&window);
    QRegion occupied;
    for (const auto *topLevel : QGuiApplication::topLevelWindows()) {
        if (topLevel->isVisible())
            occupied += topLevel->frameGeometry().adjusted(-4, -4, 4, 4);
    }
    if (occupied.contains(QCursor::pos()) && window.screen()) {
        QRect largest;
        for (const auto *screen : QGuiApplication::screens()) {
            const auto desktop = QRegion(screen->availableGeometry()).subtracted(occupied);
            for (const auto &area : desktop) {
                if (qint64(area.width()) * area.height() >
                    qint64(largest.width()) * largest.height())
                    largest = area;
            }
        }
        const auto screen = window.screen()->availableGeometry();
        // A full-screen window can cover the desktop. Keep the native pointer off the title bar.
        QCursor::setPos(largest.isEmpty() ? QPoint(screen.right(), screen.center().y())
                                         : largest.center());
        QGuiApplication::sync();
    }
    // Synthetic test input can leave Quick's last hover position inside the window
    // even when the system pointer is already elsewhere.
    QEvent leave(QEvent::Leave);
    if (target)
        QCoreApplication::sendEvent(target, &leave);
}

bool WindowChromeCapture::prepareFrame(QQuickWindow &window) {
    const QPointer<QQuickWindow> target(&window);
    movePointerAway(window);
    if (!target || !target->isExposed())
        return false;
    QEventLoop loop;
    bool synchronized = false;
    bool presented = false;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(target, &QObject::destroyed, &loop, &QEventLoop::quit);
    // Both notifications arrive on the GUI thread in render order.
    QObject::connect(target, &QQuickWindow::afterSynchronizing, &loop, [&] { synchronized = true; },
                     Qt::QueuedConnection);
    QObject::connect(target, &QQuickWindow::frameSwapped, &loop, [&] {
        if (synchronized) {
            presented = true;
            loop.quit();
        }
    }, Qt::QueuedConnection);
    // An exposed window can skip a requested frame while its surface is changing.
    QTimer retry;
    QObject::connect(&retry, &QTimer::timeout, &loop, [&] {
        if (target && target->isExposed())
            target->update();
        else
            loop.quit();
    });
    retry.start(250);
    timeout.start(5000);
    window.update();
    loop.exec();
    if (!presented && target && target->isExposed())
        qWarning() << "Capture did not receive" << (synchronized ? "a frame swap" : "a scene sync")
                   << "for" << target->title() << target->size();
    return presented && target && target->isExposed();
}

bool WindowChromeCapture::save(QQuickWindow &window, const QString &filePath, const QString &module,
                               const QString &caption, QString &captureMethod,
                               WindowFrameUtils::CaptureBounds bounds) {
    const auto profile = qEnvironmentVariable("LITE_UI_CAPTURE_PROFILE");
    QString requiredSource;
    if (!profile.isEmpty()) {
        QFile file(profile);
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "Could not read capture profile" << profile << file.errorString();
            return false;
        }
        const auto catalog = QJsonDocument::fromJson(file.readAll()).object();
        const auto modules = catalog.value("modules").toObject();
        if (modules.isEmpty() ||
            catalog.value("theme").toString() != qEnvironmentVariable("LITE_CAPTURE_THEME")) {
            qWarning() << "Invalid capture profile for this theme:" << profile;
            return false;
        }
        const auto entry = modules.value(module).toObject().value(caption);
        if (!entry.isUndefined()) {
            requiredSource = entry.toObject().value("captureMethod").toString();
            if (requiredSource.isEmpty()) {
                qWarning() << "Missing reference capture source for" << module << caption;
                return false;
            }
        }
    }
    const QPointer<QQuickWindow> target(&window);
    if (QGuiApplication::platformName() == QStringLiteral("cocoa") &&
        requiredSource != QStringLiteral("qt-client-fallback")) {
        // Cocoa frame capture observes the marker appear and disappear in the native pixels.
        movePointerAway(window);
    } else if (!prepareFrame(window)) {
        return false;
    }
    return target && target->isExposed() &&
           WindowFrameUtils::captureWindowChrome(*target, filePath, &captureMethod, bounds,
                                                 requiredSource);
}

void WindowChromeCapture::armIfRequested(EditorWorkspaceHost &window, DocumentWindowManager &documents) {
    const auto directory = qEnvironmentVariable("LITE_CHROME_CAPTURE").trimmed();
    if (directory.isEmpty())
        return;

    bool hasDelay = false;
    const auto requestedDelay =
        qEnvironmentVariableIntValue("LITE_CHROME_CAPTURE_DELAY_MS", &hasDelay);
    const auto delay = hasDelay && requestedDelay > 0 ? requestedDelay : kDefaultDelayMs;

    const bool nativeFrame = appOptions->appearance()->effectiveUseNativeFrame();
    const auto mode = nativeFrame ? QStringLiteral("native-frame") : QStringLiteral("frameless");
    const auto basePath =
        QDir(directory).filePath(QStringLiteral("modules/01-workspace/title-bar-%1").arg(mode));

    qInfo("Chrome capture armed: %s.png in %d ms", qPrintable(basePath), delay);
    QTimer::singleShot(0, &window, [&window] {
        window.raise();
        window.requestActivate();
        movePointerAway(window);
    });
    QTimer::singleShot(delay, &window, [&window, &documents, basePath, directory, mode, nativeFrame] {
        if (!window.isActive()) {
            QEventLoop activation;
            QObject::connect(&window, &QWindow::activeChanged, &activation, [&] {
                if (window.isActive())
                    activation.quit();
            });
            QTimer::singleShot(3000, &activation, &QEventLoop::quit);
            window.raise();
            window.requestActivate();
            if (!window.isActive())
                activation.exec(QEventLoop::ExcludeUserInputEvents);
            if (!window.isActive()) {
                qCritical("Main window did not activate for the screenshot");
                QCoreApplication::exit(2);
                return;
            }
        }
        if (!QDir().mkpath(QFileInfo(basePath).absolutePath())) {
            qCritical("Cannot create chrome capture directory: %s", qPrintable(basePath));
            QCoreApplication::exit(2);
            return;
        }
        // Observe the production window without merging or relaying it out here.
        // In particular, the native-frame reference must keep its native title bar.
        const auto *titleBar = window.titlePane();
        const auto titleBarRect = titleBar->mapRectToScene(titleBar->boundingRect()).toAlignedRect();
        const QRect client(QPoint(), window.size());
        QJsonObject geometry{
            {QStringLiteral("mode"), mode},
            {QStringLiteral("themeId"), ThemeManager::instance()->currentThemeId()},
            {QStringLiteral("platform"), QGuiApplication::platformName()},
            {QStringLiteral("devicePixelRatio"), window.devicePixelRatio()},
            {QStringLiteral("fullScreen"), window.visibility() == QWindow::FullScreen},
            {QStringLiteral("maximized"), window.visibility() == QWindow::Maximized},
            {QStringLiteral("widgetRect"), rectJson(client)},
            {QStringLiteral("contentsRect"), rectJson(client)},
            {QStringLiteral("contentsMargins"), marginsJson({})},
            {QStringLiteral("respectsSafeArea"), false},
            {QStringLiteral("safeAreaMargins"), marginsJson(window.safeAreaMargins())},
            {QStringLiteral("frameMargins"), marginsJson(window.frameMargins())},
            {QStringLiteral("titleBarRect"), rectJson(titleBarRect)}
        };
        const auto imagePath = basePath + QStringLiteral(".png");
        QString captureMethod;
        const auto caption = nativeFrame ? QStringLiteral("Main window - system frame")
                                         : QStringLiteral("Main window - frameless");
        const bool captured = save(window, imagePath, QStringLiteral("01-workspace"), caption,
                                   captureMethod);
        if (!captured) {
            qCritical("Chrome capture failed: %s", qPrintable(imagePath));
            QCoreApplication::exit(2);
            return;
        }
        if (qEnvironmentVariableIntValue("LITE_CAPTURE_GALLERY_CLIENTS")) {
            const auto clientFile =
                QStringLiteral("clients/modules/01-workspace/title-bar-%1.png").arg(mode);
            const auto clientPath = QDir(directory).filePath(clientFile);
            const auto clientImage = window.grabWindow();
            if (!QDir().mkpath(QFileInfo(clientPath).absolutePath()) || !clientImage.save(clientPath)) {
                qCritical("Could not save the editor client: %s", qPrintable(clientPath));
                QCoreApplication::exit(2);
                return;
            }
            geometry.insert(QStringLiteral("clientFile"), clientFile);
            geometry.insert(QStringLiteral("clientCaptureMethod"), QStringLiteral("qt-quick-client"));
            geometry.insert(QStringLiteral("clientSize"),
                            QJsonArray{clientImage.width(), clientImage.height()});
        }
        geometry.insert(QStringLiteral("captureMethod"), captureMethod);
        const auto json = QJsonDocument(geometry).toJson();
        qInfo().noquote() << "Chrome Qt geometry:"
                          << QJsonDocument(geometry).toJson(QJsonDocument::Compact);
        QSaveFile report(basePath + QStringLiteral(".json"));
        if (!report.open(QIODevice::WriteOnly) || report.write(json) != json.size() ||
            !report.commit()) {
            qCritical("Chrome geometry report failed: %s", qPrintable(report.fileName()));
            QCoreApplication::exit(2);
            return;
        }
        qInfo("Chrome capture written: %s", qPrintable(imagePath));

        // Keep the image and report on failure so CI artifacts explain the gap.
        if (QGuiApplication::platformName() == QStringLiteral("cocoa") && !nativeFrame &&
            window.visibility() != QWindow::FullScreen &&
            (titleBarRect.top() != 0 || window.frameMargins().top() != 0)) {
            qCritical("Frameless chrome still reserves space above the custom title bar");
            QCoreApplication::exit(3);
            return;
        }
        // Subsequent captures reopen the same profile in another frame mode.
        // Closing the document window persists its normal geometry before the process exits.
        if (documents.terminate(TerminationMode::Exit, TerminationSavePolicy::RejectUnsaved) !=
            TerminationRequestResult::Accepted) {
            qCritical("Could not finish the captured document session");
            QCoreApplication::exit(2);
        }
    });
}
