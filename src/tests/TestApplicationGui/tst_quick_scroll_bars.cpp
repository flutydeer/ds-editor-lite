#include "tst_application_gui.h"
#include "UI/Views/Common/EditorScrollBars.h"
#include <lite/GUI/Controls/OverlayScrollBar.h>
#include <QDir>
#include <QQuickWindow>
#include <QWidget>
#include <QtTest/QTest>
#include <QSignalSpy>
#ifdef Q_OS_WIN
#  include "PresentedClientCapture.h"
#endif
#include <algorithm>

void ApplicationGuiTests::overlayScrollBarsCompositeOnTheCanvas_data() {
    QTest::addColumn<QColor>("background");
    QTest::addColumn<QColor>("foreground");
    QTest::newRow("dark") << QColor(37, 40, 47) << QColor(238, 240, 248);
    QTest::newRow("light") << QColor(246, 247, 250) << QColor(28, 30, 34);
}

void ApplicationGuiTests::overlayScrollBarsCompositeOnTheCanvas() {
    QFETCH(QColor, background);
    QFETCH(QColor, foreground);
    const QSize windowSize(320, 176);
    const QRect canvasRect(5, 3, 311, 167);
    QWidget reference;
    reference.resize(windowSize);
    reference.setObjectName("scrollBarReference");
    reference.setStyleSheet(
        QStringLiteral("#scrollBarReference {background: %1;}").arg(background.name()));
    QWidget viewport(&reference);
    viewport.setGeometry(canvasRect);
    auto *horizontal = OverlayScrollBar::installOn(&viewport, Qt::Horizontal);
    auto *vertical = OverlayScrollBar::installOn(&viewport, Qt::Vertical);
    horizontal->setCompanion(vertical);
    vertical->setCompanion(horizontal);
    for (auto *bar : {horizontal, vertical}) {
        bar->setAnimationEnabled(false);
        bar->setPageStep(bar->orientation() == Qt::Horizontal ? canvasRect.width()
                                                              : canvasRect.height());
        bar->setRange(0, 482);
        bar->setValue(155);
        bar->setHandleColor(foreground);
    }

    QQuickWindow window;
    window.setColor(background);
    window.resize(windowSize);
    QQuickItem canvas(window.contentItem());
    canvas.setSize(canvasRect.size());
    canvas.setPosition(canvasRect.topLeft());
    EditorScrollBars bars(canvas);
    for (auto *bar : {bars.horizontalBar(), bars.verticalBar()}) {
        bar->setAnimationEnabled(false);
        bar->setHandleColor(foreground);
    }
    bars.setMetrics(QSizeF(canvasRect.size() + QSize(482, 482)), {155, 155});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    for (bool expanded : {false, true}) {
        horizontal->setHovered(expanded);
        vertical->setHovered(expanded);
        bars.horizontalBar()->setHovered(expanded);
        bars.verticalBar()->setHovered(expanded);
        QCoreApplication::processEvents();
        const auto expected = reference.grab().toImage().convertToFormat(QImage::Format_RGB32);
        const auto actual = window.grabWindow().convertToFormat(QImage::Format_RGB32);
        QCOMPARE(actual.size(), expected.size());
        int handlePixels = 0;
        QRect handleBounds;
        int maximumDifference = 0;
        for (int y = 0; y < actual.height(); ++y) {
            const auto *oldRow = reinterpret_cast<const QRgb *>(expected.constScanLine(y));
            const auto *newRow = reinterpret_cast<const QRgb *>(actual.constScanLine(y));
            for (int x = 0; x < actual.width(); ++x) {
                if (oldRow[x] != background.rgb()) {
                    ++handlePixels;
                    handleBounds |= QRect(x, y, 1, 1);
                }
                maximumDifference =
                    std::max({maximumDifference, std::abs(qRed(newRow[x]) - qRed(oldRow[x])),
                              std::abs(qGreen(newRow[x]) - qGreen(oldRow[x])),
                              std::abs(qBlue(newRow[x]) - qBlue(oldRow[x]))});
            }
        }
        QVERIFY(handlePixels > 40);
        if (const auto output = qEnvironmentVariable("LITE_SCROLLBAR_IMAGES"); !output.isEmpty()) {
            QDir directory(output);
            QVERIFY(directory.mkpath("."));
            const auto stem = QStringLiteral("%1-%2").arg(
                QString::fromLatin1(QTest::currentDataTag()), expanded ? "expanded" : "resting");
            QVERIFY(expected.save(directory.filePath(stem + "-reference.png")));
            QVERIFY(actual.save(directory.filePath(stem + "-quick.png")));
#ifdef Q_OS_WIN
            if (QGuiApplication::platformName() == QStringLiteral("windows")) {
                QSignalSpy swapped(&window, &QQuickWindow::frameSwapped);
                window.update();
                QTRY_VERIFY_WITH_TIMEOUT(!swapped.isEmpty(), 2000);
                QString reason;
                const auto presented = capturePresentedClient(window, reason);
                QVERIFY2(!presented.isNull(), qPrintable(reason));
                QVERIFY(presented.save(directory.filePath(stem + "-screen.png")));
                auto visibleHandles =
                    presented.copy(handleBounds).convertToFormat(QImage::Format_RGB32);
                visibleHandles.setDevicePixelRatio(actual.devicePixelRatio());
                QCOMPARE(visibleHandles, actual.copy(handleBounds));
            }
#endif
            qInfo().noquote() << stem << "maximum RGB difference" << maximumDifference;
        }
        QVERIFY2(maximumDifference <= 2,
                 qPrintable(QStringLiteral("expanded=%1, maximum RGB difference=%2")
                                .arg(expanded)
                                .arg(maximumDifference)));
    }
}
