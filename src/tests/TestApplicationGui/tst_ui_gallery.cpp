#include "tst_application_gui.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/PointerInput.h"
#include "TransportInput.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include <QStyleHints>
#ifdef Q_OS_WIN
#  include "PresentedClientCapture.h"
#endif
#include "QuickParameterInputs.h"
#include "EditorFrameProfile.h"

#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "Controller/AudioDecodingController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/Utils/ParamUtils.h"
#include "Modules/Audio/AudioExporter.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/ProjectConverters/MidiBatchImportDialog.h"
#include "Modules/ProjectConverters/MidiConfigPage.h"
#include "Modules/ProjectConverters/MidiConverterDialog.h"
#include "Modules/ProjectFormats/ProjectImportConfigDialog.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Audio/AudioExportProgressDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "LyricInput.h"
#include "Modules/FillLyric/Widgets/RuleTestTab.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include <QStackedWidget>
#include "UI/Dialogs/Help/AboutDialog.h"
#include "UI/Dialogs/Note/PhonemeEditorDialog.h"
#include "UI/Dialogs/Note/QuantizeDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include "UI/Dialogs/ResourceCheck/ResourceCheckDialog.h"
#include "UI/Dialogs/Search/SearchDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "../TestSupport/SpeakerMixInput.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Views/MainTitleBar/TempoComboBox.h"
#include "UI/Views/MainTitleBar/TimeSignatureComboBox.h"
#include "UI/Views/Common/TimelineMarkerView.h"
#include "UI/Dialogs/Timeline/EditTimeSignatureDialog.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/CommonParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorGraphicsView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollContextMenuController.h"
#include "UI/Controls/HorizontalPianoKeyboardView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsScene.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"
#include "UI/Views/ClipEditor/AudioView/AudioCanvasItem.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/EditorContextMenus.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/TimeComboBox.h"
#include "UI/Views/MainTitleBar/TimePopupWidget.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/LogWindow.h"
#include "UI/Window/TaskWindow.h"

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Controls/ToolTip.h>
#include "UI/Views/Common/EditorScrollBars.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QImage>
#include <QFile>
#include <QSaveFile>
#include <QScreen>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QLineEdit>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QPainter>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QScopedValueRollback>
#include <QTabWidget>
#include <QTimer>
#include <QTemporaryDir>
#include <QLayout>
#include <QRegularExpression>
#include <QQuickPaintedItem>
#include <QQuickWidget>
#include <QGraphicsOpacityEffect>
#include <QStringList>
#include <QtMath>
#include <rhi/qrhi.h>

#include <numbers>
#include <memory>
#include <utility>
#include <algorithm>
#include <stdexcept>
#include <exception>

namespace {
    void captureTransport(MainWindow &window, const QDir &output) {
        auto *playback = window.titleBar()->playbackView();
        QVERIFY(playback);
        window.raise();
        window.requestActivate();
        QTRY_VERIFY(window.isActive());
        auto *chrome = window.titleBar();
        QVERIFY(chrome && chrome->quickTitleBarItem());
        QTRY_COMPARE(chrome->quickTitleBarItem()->opacity(), 1.0);
        auto *time = playback->findChild<TimeComboBox *>(QStringLiteral("elTime"));
        QVERIFY(time);
        auto *readout = TransportInput::readout(time);
        const auto *bar = playback->quickTransportItem();
        auto *input = bar->window();
        QVERIFY(readout && readout->isVisible());
        QCOMPARE(input, &window);
        const auto timePos = readout->mapToItem(bar, QPointF());
        const auto start = bar->mapToScene(QPointF(0, timePos.y()));
        const QRectF controls(start, QSizeF(timePos.x() - 1, readout->height()));
        QVERIFY(!controls.isEmpty());
        QVERIFY(output.mkpath(QStringLiteral("transport")));
        const auto *rhi = input->rhi();
        qInfo() << "Transport scene graph" << (rhi ? rhi->backendName() : "software") << "DPR"
                << input->effectiveDevicePixelRatio();
        const auto save = [&](const QString &state) {
            QCoreApplication::processEvents();
            const auto path = output.filePath("transport/" + state + ".png");
            QVERIFY(TestSupport::grabQuickRect(*input, controls).save(path));
        };
        const auto loop = appStatus->loopSettings.get();
        const bool autoPage = appStatus->trackAutoPageTurnEnabled;
        const bool available = appStatus->trackAutoPageTurnAvailable;
        const auto restore = qScopeGuard([&] {
            playback->onPlaybackStatusChanged(playbackController->playbackStatus());
            appStatus->loopSettings = loop;
            appStatus->trackAutoPageTurnEnabled = autoPage;
            appStatus->trackAutoPageTurnAvailable = available;
        });
        QTest::mouseMove(&window, QPoint(2, 2));
        appStatus->loopSettings = LoopSettings{};
        appStatus->trackAutoPageTurnEnabled = false;
        appStatus->trackAutoPageTurnAvailable = true;
        playback->onPlaybackStatusChanged(PlaybackGlobal::Stopped);
        save(QStringLiteral("stopped"));
        playback->onPlaybackStatusChanged(PlaybackGlobal::Playing);
        save(QStringLiteral("playing"));
        playback->onPlaybackStatusChanged(PlaybackGlobal::Paused);
        save(QStringLiteral("paused"));
        playback->onPlaybackStatusChanged(PlaybackGlobal::Stopped);
        appStatus->loopSettings = LoopSettings(true, 480, 1920);
        appStatus->trackAutoPageTurnEnabled = true;
        save(QStringLiteral("loop-and-auto-page"));
        appStatus->trackAutoPageTurnAvailable = false;
        save(QStringLiteral("short-page"));
        appStatus->loopSettings = LoopSettings{};
        appStatus->trackAutoPageTurnEnabled = false;
        appStatus->trackAutoPageTurnAvailable = true;
        auto *button = bar->findChild<QQuickItem *>(QStringLiteral("btnStop"));
        QVERIFY(button && button->isVisible());
        auto *native = &window;
        const auto global = button->mapToGlobal(button->boundingRect().center());
        const auto stopCenter = native->mapFromGlobal(global).toPoint();
        QCursor::setPos(global.toPoint());
        QTest::mouseMove(native, stopCenter);
        QTRY_VERIFY(button->property("hovered").toBool());
        save(QStringLiteral("hover"));
        QTest::mousePress(native, Qt::LeftButton, {}, stopCenter);
        QTRY_VERIFY(button->property("down").toBool());
        save(QStringLiteral("pressed"));
        const QPoint outside(2, chrome->height() + 45);
        QCursor::setPos(native->mapToGlobal(outside));
        QTest::mouseRelease(native, Qt::LeftButton, {}, outside);
        QTest::mouseMove(native, outside);
        button->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(native, Qt::Key_Tab);
        save(QStringLiteral("keyboard-focus"));
    }

    void exerciseNoteToolTip(ClipEditorToolBarView &toolbar, const QQuickItem &piano,
                             QQuickWindow &window, QImage *capture = nullptr) {
        window.raise();
        window.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
        auto *tool = TestSupport::ClipBar::control(toolbar, QStringLiteral("btnNotePencil"));
        QVERIFY(tool && tool->isVisible() && tool->isEnabled());
        auto *button = TestSupport::findQuickItem(tool, [](const QQuickItem *item) {
            return item->metaObject()->indexOfProperty("hovered") >= 0;
        });
        QVERIFY(button && button->isVisible() && button->isEnabled());
        QCOMPARE(button->window(), &window);
        QCOMPARE(piano.window(), &window);
        QVERIFY(piano.isVisible());

        const auto global = button->mapToGlobal(button->boundingRect().center()).toPoint();
        const auto available = window.screen()->availableGeometry();
        QVERIFY(available.contains(global) &&
                window.contentItem()->contains(window.mapFromGlobal(global)));
        const QRect canvas(piano.mapToGlobal(QPointF()).toPoint(), piano.size().toSize());
        const auto visible = canvas.intersected(window.geometry()).intersected(available);
        QVERIFY(!visible.isEmpty());

        const auto saved = QCursor::pos();
        const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(saved); });
        const auto hoverAt = [&](const QPoint &point) {
            if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
                TestSupport::hoverWindowAtGlobal(window, point);
                return;
            }
            // The offscreen cursor picks the first exposed window under the point without stacking.
            QCursor::setPos(point);
            QCoreApplication::processEvents();
            const auto local = window.mapFromGlobal(point);
            QMouseEvent move(QEvent::MouseMove, local, local, point, Qt::NoButton, Qt::NoButton,
                             Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &move);
        };
        const auto currentTip = [&]() -> ToolTip * {
            for (auto *tip : toolbar.findChildren<ToolTip *>())
                if (tip->isVisible())
                    return tip;
            return nullptr;
        };

        // Move through the canvas so the second move enters the tool even after a previous capture.
        hoverAt(visible.center());
        QTRY_VERIFY(piano.contains(piano.mapFromGlobal(QCursor::pos())));
        QTRY_VERIFY(!currentTip());
        hoverAt(global);
        QTRY_VERIFY(button->contains(button->mapFromGlobal(QCursor::pos())));
        QTRY_VERIFY(button->property("hovered").toBool());
        QPointer<ToolTip> tip;
        QTRY_VERIFY((tip = currentTip()));
        QCOMPARE(tip->title(), tool->property("spec").toMap().value("title").toString());
        QVERIFY(!tip->message().isEmpty());
        QCOMPARE(tip->transientParent(), &window);
        QCOMPARE(tip->screen(), window.screen());
        QTRY_VERIFY(tip->isExposed());
        QTRY_COMPARE(tip->windowOpacity(), 1.0);
        if (capture) {
            QSignalSpy frames(tip, &QQuickWindow::frameSwapped);
            tip->update();
            QTRY_VERIFY(!frames.isEmpty());
            *capture = tip->grabWindow();
            QVERIFY(!capture->isNull());
        }
        hoverAt(visible.center());
        QTRY_VERIFY(!currentTip());
    }

    void comparePixels(const QImage &before, const QImage &after, QJsonObject &details,
                       QImage *difference = nullptr) {
        const auto size = before.size().expandedTo(after.size());
        int different = 0, overEight = 0, maximum = 0;
        for (int y = 0; y < size.height(); ++y) {
            const auto *a = y < before.height()
                                ? reinterpret_cast<const QRgb *>(before.constScanLine(y)) : nullptr;
            const auto *b = y < after.height()
                                ? reinterpret_cast<const QRgb *>(after.constScanLine(y)) : nullptr;
            auto *out = difference ? reinterpret_cast<QRgb *>(difference->scanLine(y)) : nullptr;
            for (int x = 0; x < size.width(); ++x) {
                const bool inA = a && x < before.width(), inB = b && x < after.width();
                int delta = inA == inB ? 0 : 255;
                if (inA && inB)
                    delta = std::max({std::abs(qRed(a[x]) - qRed(b[x])),
                                      std::abs(qGreen(a[x]) - qGreen(b[x])),
                                      std::abs(qBlue(a[x]) - qBlue(b[x]))});
                different += delta > 0;
                overEight += delta > 8;
                maximum = std::max(maximum, delta);
                if (out) {
                    const auto shade = std::min(255, 4 * delta);
                    out[x] = qRgb(shade, shade, shade);
                }
            }
        }
        details.insert("differingPixels", different);
        details.insert("pixelsOver8", overEight);
        details.insert("maximumChannelDelta", maximum);
        details.insert("referenceWidth", before.width());
        details.insert("referenceHeight", before.height());
    }

    void compareCanvas(const QImage &candidate, const QString &referencePath,
                       const QString &differencePath, QJsonObject &details) {
        const auto before = QImage(referencePath).convertToFormat(QImage::Format_RGB32);
        QVERIFY2(!before.isNull(), qPrintable(referencePath));
        const auto after = candidate.convertToFormat(QImage::Format_RGB32);
        QImage difference(before.size().expandedTo(after.size()), QImage::Format_RGB32);
        comparePixels(before, after, details, &difference);
        QVERIFY(difference.save(differencePath));
    }

    void saveCanvas(const QImage &frame, const QDir &output, const QString &name,
                    QJsonObject details, QJsonObject &report, const QString &reference) {
        QVERIFY(!frame.isNull());
        QVERIFY(frame.save(output.filePath(name + QStringLiteral(".png"))));
        if (!reference.isEmpty())
            compareCanvas(frame, QDir(reference).filePath(name + QStringLiteral(".png")),
                          output.filePath(name + QStringLiteral("-difference.png")), details);
        details.insert("width", frame.width());
        details.insert("height", frame.height());
        report.insert(name, details);
    }

    using TestSupport::pianoPoint;

    QRect scenePixels(const QRectF &bounds, qreal dpr) {
        const auto topLeft = (bounds.topLeft() * dpr).toPoint();
        const auto bottomRight = (bounds.bottomRight() * dpr).toPoint();
        return {topLeft, QSize(bottomRight.x() - topLeft.x(), bottomRight.y() - topLeft.y())};
    }

    QImage captureQuickViewport(QQuickWindow &surface, const QQuickItem &viewport) {
        return TestSupport::grabQuickItem(surface, viewport);
    }

    void openClipTitle(TrackCanvasItem &canvas, const Clip &clip) {
        auto *item = &canvas;
        auto *surface = canvas.window();
        QVERIFY(surface);
        QTRY_VERIFY(item->clipPresentation(clip.id()).has_value());
        const auto title =
            item->clipPresentation(clip.id())->titleViewportRect.intersected(item->boundingRect());
        QVERIFY(!title.isEmpty());
        const auto point = item->mapToScene(title.center()).toPoint();
        QTest::mouseDClick(surface, Qt::LeftButton, {}, point);
        QTest::mouseRelease(surface, Qt::LeftButton, {}, point);
    }

    void captureClipTitle(TrackEditorView &owner, const Clip &clip,
                          const QDir &directory, QJsonObject &report) {
        auto *hints = QGuiApplication::styleHints();
        const int blink = hints->cursorFlashTime();
        hints->setCursorFlashTime(0);
        const auto restore = qScopeGuard([&] { hints->setCursorFlashTime(blink); });
        auto *canvas = owner.canvas();
        auto *surface = canvas->window();
        QVERIFY(canvas && surface);
        auto *viewport = canvas;
        QVERIFY(viewport && viewport->isVisible());
        const auto dpr = surface->effectiveDevicePixelRatio();
        const auto canvasBounds = viewport->mapRectToScene(viewport->boundingRect());
        const auto canvasArea = scenePixels(canvasBounds, dpr);
        QImage frame;
        QImage presented;
        QJsonObject details;
        std::function<void(bool, QImage &)> captureState;
        const auto recordField = [&](const QQuickItem &input) {
            const auto field = input.mapRectToItem(viewport, input.boundingRect());
            const auto bounds = input.mapRectToScene(input.boundingRect());
            details.insert("fieldX", field.x());
            details.insert("fieldY", field.y());
            details.insert("windowX", bounds.x());
            details.insert("windowY", bounds.y());
#ifdef Q_OS_WIN
            if (QGuiApplication::platformName() != QStringLiteral("windows"))
                return;
            const QRect area((bounds.topLeft() * dpr).toPoint(), frame.size());
            const auto selectionColor =
                ThemeManager::instance()->semanticColor(QStringLiteral("selection.textFill"));
            const auto hasSelection = [selectionColor](const QImage &image, int row) {
                int matches = 0;
                for (int n = 2; n <= 6; ++n) {
                    const auto color = image.pixelColor(n * image.width() / 8, row);
                    const int delta = std::max({qAbs(color.red() - selectionColor.red()),
                                                qAbs(color.green() - selectionColor.green()),
                                                qAbs(color.blue() - selectionColor.blue())});
                    matches += delta <= 4;
                }
                return matches >= 4;
            };
            // Use the selected text inside the field, away from the rasterized top edge.
            int selectionRow = qCeil(dpr);
            while (selectionRow < frame.height() && !hasSelection(frame, selectionRow))
                ++selectionRow;
            QVERIFY2(selectionRow < frame.height(), "The clip title selection was not rendered");
            captureState = [surface, area, canvasArea, hasSelection, selectionRow, &directory,
                            &details](bool editing, QImage &result) {
                surface->update();
                QGuiApplication::sync();
                const auto sample = [&] {
                    QString reason;
                    const auto screen = capturePresentedClient(*surface, reason);
                    if (screen.isNull()) {
                        details.insert("presentationCapture", reason);
                        return true;
                    }
                    if (!screen.rect().contains(area))
                        return false;
                    result = screen.copy(area);
                    // The desktop may still be showing the frame before the edit changed.
                    if (hasSelection(result, selectionRow) != editing)
                        return false;
                    if (!editing && screen.rect().contains(canvasArea)) {
                        const auto path = directory.filePath(QStringLiteral("tracks-presented.png"));
                        return screen.copy(canvasArea).save(path);
                    }
                    return true;
                };
                QTRY_VERIFY2_WITH_TIMEOUT(sample(), "The expected clip title state was not presented", 3000);
            };
            captureState(true, presented);
#endif
        };
        {
            openClipTitle(*canvas, clip);
            if (QTest::currentTestFailed())
                return;
            auto *input = viewport->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
            QVERIFY(input && input->isVisible() && input->property("text").toString() == clip.name());
            const auto close = qScopeGuard([&] { canvas->cancelClipTitleEditing(); });
            QCOMPARE(input->property("selectedText").toString(), clip.name());
            QSignalSpy drawn(canvas, &EditorCanvasItem::frameSubmitted);
            canvas->requestFrame();
            QTRY_VERIFY(!drawn.isEmpty());
            frame = captureQuickViewport(*surface, *input);
            QVERIFY(!frame.isNull());
            details.insert("cursorWidth", QApplication::style()->pixelMetric(QStyle::PM_TextCursorWidth));
            recordField(*input);
            if (QTest::currentTestFailed())
                return;
        }
        details.insert("dpr", dpr);
        const QString reference = qEnvironmentVariable("LITE_EDITOR_CANVAS_REFERENCE");
        saveCanvas(frame, directory, QStringLiteral("clip-title"), details, report, reference);
        QTest::mouseMove(surface, QPoint(1, 1));
        const auto bars = canvas->findChildren<EditorScrollBar *>();
        QTRY_VERIFY_WITH_TIMEOUT(std::all_of(bars.cbegin(), bars.cend(), [](const auto *bar) {
            return !bar->isVisible() || bar->handleHasFaded();
        }), 6000);
        QSignalSpy submitted(canvas, &EditorCanvasItem::frameSubmitted);
        canvas->requestFrame();
        QTRY_VERIFY(!submitted.isEmpty());
        const auto client = surface->grabWindow();
        QVERIFY(client.rect().contains(canvasArea));
        saveCanvas(client.copy(canvasArea), directory, QStringLiteral("tracks-client"),
                   {{"dpr", dpr}, {"windowX", canvasBounds.x()}, {"windowY", canvasBounds.y()}},
                   report,
                   QFileInfo::exists(QDir(reference).filePath(QStringLiteral("tracks-client.png")))
                       ? reference : QString());
        if (!presented.isNull()) {
            saveCanvas(presented, directory, QStringLiteral("clip-title-presented"), details, report,
                       QFileInfo::exists(QDir(reference).filePath(QStringLiteral("clip-title-presented.png")))
                           ? reference : QString());
            QImage underlay;
            captureState(false, underlay);
            if (!underlay.isNull())
                QVERIFY(underlay.save(directory.filePath(QStringLiteral("clip-title-backdrop.png"))));
        }
    }

    template <typename Window>
    QImage presentedClientFrame(Window &window, QJsonObject &report);

    void capturePianoInlineText(ClipEditorView &editor, const Note &note,
                                const QDir &directory, QJsonObject &report) {
        auto *viewport = editor.findChild<PianoRollCanvasItem *>();
        QVERIFY(viewport);
        auto *surface = viewport->window();
        QVERIFY(viewport && viewport->isVisible() && surface && surface->isVisible());
        const auto tick = note.localStart() + note.length() / 2.0;
        const auto noteHeight = ClipEditorGlobal::noteHeight * viewport->scaleY();
        const auto noteCenter = [&] { return pianoPoint(*viewport, tick, note.keyIndex()); };
        const QPoint pronunciationOffset(0, qRound(noteHeight / 2) + 7);
        const auto previous = editor.viewState();
        const bool needsCenter = !viewport->contains(noteCenter()) ||
                                 !viewport->contains(noteCenter() + pronunciationOffset);
        const auto restoreViewport = qScopeGuard([&] {
            if (needsCenter)
                editor.centerAt(previous.centerTick, previous.centerKeyIndex);
        });
        if (needsCenter) {
            QVERIFY(editor.centerAt(tick, note.keyIndex()));
            QTRY_VERIFY(viewport->contains(noteCenter() + pronunciationOffset));
        }
        const auto dpr = surface->effectiveDevicePixelRatio();
        auto *hints = QGuiApplication::styleHints();
        const auto blink = hints->cursorFlashTime();
        hints->setCursorFlashTime(0);
        const auto restore = qScopeGuard([&] { hints->setCursorFlashTime(blink); });
        for (const bool pronunciation : {false, true}) {
            const auto point = noteCenter() + (pronunciation ? pronunciationOffset : QPoint{});
            QVERIFY(viewport->contains(point));
            const auto scenePoint = viewport->mapToScene(point).toPoint();
            QTest::mouseDClick(surface, Qt::LeftButton, {}, scenePoint);
            QTest::mouseRelease(surface, Qt::LeftButton, {}, scenePoint);
            auto *field =
                viewport->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
            QTRY_VERIFY(field && field->isVisible() && field->hasActiveFocus());
            const auto expected = pronunciation ? note.pronunciation().result() : note.lyric();
            QVERIFY(!expected.isEmpty());
            QCOMPARE(field->property("text").toString(), expected);
            const auto logical = field->mapRectToScene(field->boundingRect());
            const auto pixels = scenePixels(logical, dpr);
            const auto close = qScopeGuard([&] { QTest::keyClick(surface, Qt::Key_Escape); });
            const QString name = pronunciation ? QStringLiteral("pronunciation-edit")
                                               : QStringLiteral("lyric-edit");
            for (const bool selected : {true, false}) {
                if (!selected)
                    QTest::keyClick(surface, Qt::Key_End);
                QCoreApplication::processEvents();
                QSignalSpy drawn(viewport, &EditorCanvasItem::frameSubmitted);
                viewport->requestFrame();
                QTRY_VERIFY(!drawn.isEmpty());
                // Use the client's raster origin for both captures at fractional display scales.
                const auto frame = surface->grabWindow();
                QVERIFY(frame.rect().contains(pixels));
                const auto state = selected ? name + "-selected" : name;
                const auto reference = qEnvironmentVariable("LITE_EDITOR_CANVAS_REFERENCE");
                const auto crop = frame.copy(pixels).convertToFormat(QImage::Format_RGB32);
                QJsonObject details{{"dpr", dpr}, {"windowX", logical.x()}, {"windowY", logical.y()}};
                surface->update();
                QGuiApplication::sync();
                QImage presented;
                const auto ready = [&] {
                    const auto client = presentedClientFrame(*surface, details);
                    if (client.isNull())
                        return true;
                    if (!client.rect().contains(pixels))
                        return false;
                    presented = client.copy(pixels).convertToFormat(QImage::Format_RGB32);
                    // Wait for both the field fill and the active selection state to be displayed.
                    const auto matches = [&](int x) {
                        const auto mid = crop.height() / 2;
                        const auto expected = crop.pixelColor(x, mid);
                        const auto actual = presented.pixelColor(x, mid);
                        return std::max({qAbs(actual.red() - expected.red()),
                                         qAbs(actual.green() - expected.green()),
                                         qAbs(actual.blue() - expected.blue())}) <= 4;
                    };
                    return matches(crop.width() / 2) && matches(qRound(6 * dpr));
                };
                QTRY_VERIFY2_WITH_TIMEOUT(ready(), "The piano roll text field was not presented", 3000);
                saveCanvas(crop, directory, state, details, report, reference);
                if (!presented.isNull())
                    saveCanvas(presented, directory, state + "-presented", details, report, reference);
            }
        }
    }

    template <class Canvas>
    void captureCanvas(QObject &owner, const QDir &output, const QString &name,
                       QJsonObject &report, bool includeClient = false) {
        auto *viewport = owner.findChild<Canvas *>();
        QVERIFY(viewport);
        auto *item = viewport;
        auto *surface = item->window();
        QSignalSpy submitted(viewport, &Canvas::frameSubmitted);
        QVERIFY(item && item->isVisible() && surface && surface->isVisible());
        viewport->requestFrame();
        QTRY_VERIFY(!submitted.isEmpty());
        const auto *device = surface->rhi();
        if (!device)
            QCOMPARE(surface->rendererInterface()->graphicsApi(),
                     QSGRendererInterface::Software);
        const auto frame = captureQuickViewport(*surface, *item);
        QJsonObject details{{"startTick", viewport->startTick()}, {"endTick", viewport->endTick()},
                            {"dpr", surface->effectiveDevicePixelRatio()},
                            {"api", device ? QString::fromLatin1(device->backendName())
                                           : QStringLiteral("Qt Quick software")}};
        if constexpr (requires { viewport->topKeyIndex(); viewport->bottomKeyIndex(); }) {
            details.insert("topKey", viewport->topKeyIndex());
            details.insert("bottomKey", viewport->bottomKeyIndex());
        }
        const auto reference = qEnvironmentVariable("LITE_EDITOR_CANVAS_REFERENCE");
        saveCanvas(frame, output, name, details, report, reference);
        if (includeClient) {
            const auto dpr = surface->effectiveDevicePixelRatio();
            const auto pixels = scenePixels(item->mapRectToScene(item->boundingRect()), dpr);
            const auto client = surface->grabWindow();
            QVERIFY(client.rect().contains(pixels));
            const auto clientName = name + QStringLiteral("-client");
            saveCanvas(client.copy(pixels), output, clientName, details, report,
                       QFileInfo::exists(QDir(reference).filePath(clientName + ".png"))
                           ? reference : QString());
        }
    }

    void captureKeyboard(PianoKeyboardItem &item, const QDir &output, const QString &name,
                         QJsonObject &report, const QString &reference,
                         PianoKeyboardBase *preview = nullptr) {
        auto *surface = item.window();
        QVERIFY(item.isVisible() && surface);
        QSignalSpy rendered(surface, &QQuickWindow::afterRendering);
        item.update();
        QTRY_VERIFY(!rendered.isEmpty());
        const auto frame = preview ? preview->grab().toImage() : captureQuickViewport(*surface, item);
        const auto dpr = preview ? preview->devicePixelRatioF() : surface->effectiveDevicePixelRatio();
        if (!reference.isEmpty()) {
            QCOMPARE(dpr, 1.0);
            const QImage original(QDir(reference).filePath(name + ".png"));
            QVERIFY(!original.isNull());
            QCOMPARE(frame.size(), original.size());
        }
        saveCanvas(frame, output, name, {{"dpr", dpr}}, report, reference);
    }

    void captureEditorKeyboards(ClipEditorView &editor, const QDir &directory,
                                QJsonObject &report, const QString &reference = {}) {
        auto *keyboard = editor.findChild<PianoKeyboardItem *>();
        QVERIFY(keyboard);
        keyboard->setHoveredKeyIndex(60);
        captureKeyboard(*keyboard, directory, QStringLiteral("piano-keyboard"), report, reference);
        if (QTest::currentTestFailed())
            return;

        HorizontalPianoKeyboardView preview;
        preview.setWindowFlag(Qt::FramelessWindowHint);
        preview.setAttribute(Qt::WA_ShowWithoutActivating);
        auto *theme = ThemeManager::instance();
        theme->addStyleRoot(&preview);
        const auto removeStyle = qScopeGuard([&] { theme->removeStyleRoot(&preview); });
        preview.show();
        QVERIFY(QTest::qWaitForWindowExposed(&preview));
        preview.setHeldKey(60, true);
        preview.setHeldKey(61, true);
        auto *previewKeys = qobject_cast<PianoKeyboardItem *>(preview.rootObject());
        QVERIFY(previewKeys);
        captureKeyboard(*previewKeys, directory, QStringLiteral("midi-keyboard"), report, reference,
                        &preview);
    }

    void writeCanvasViewports(const QDir &directory, const QJsonObject &report) {
        QFile manifest(directory.filePath(QStringLiteral("viewports.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        const auto bytes = QJsonDocument(report).toJson();
        QCOMPARE(manifest.write(bytes), bytes.size());
    }

    template <typename Window>
    QImage presentedClientFrame(Window &window, QJsonObject &report) {
        QString reason, method;
        const auto desktopClient = [&] {
            if constexpr (std::is_base_of_v<QWidget, Window>)
                return WindowFrameUtils::capturePresentedClient(&window, reason);
            else
                return WindowFrameUtils::capturePresentedClient(window, reason);
        };
#ifdef Q_OS_WIN
        QImage frame = capturePresentedClient(window, reason);
        method = QStringLiteral("windows-graphics-capture");
        if (frame.isNull() && qEnvironmentVariable("LITE_SCREENSHOT_DESKTOP_CAPTURE") == "1") {
            report.insert("graphicsCaptureFailure", reason);
            frame = desktopClient();
            method = QStringLiteral("windows-desktop-client");
        }
#else
        const QImage frame = desktopClient();
#  ifdef Q_OS_MACOS
        method = QStringLiteral("screencapturekit-client");
#  else
        method = QStringLiteral("x11-client-without-compositor");
#  endif
#endif
        report.insert("available", !frame.isNull());
        if (!frame.isNull())
            report.insert("method", method);
        else
            report.insert("reason", reason);
        return frame;
    }

    // Observing this marker appear and disappear orders captures after the page change.
    // The measured frame contains only application content, even when a canvas failed to draw.
    class PresentationMarker final : public QQuickPaintedItem {
    public:
        explicit PresentationMarker(QQuickWindow &owner) : QQuickPaintedItem(owner.contentItem()) {
            setPosition(QPointF(owner.width() / 2, owner.height() / 2));
            setSize({12, 6});
            setZ(1000);
            setVisible(false);
        }

        bool presentIn(const QImage &frame) const {
            const auto matches = [&](const QPoint &local, const QColor &mark) {
                const auto at = (mapToScene(local) * window()->effectiveDevicePixelRatio()).toPoint();
                if (!frame.rect().contains(at))
                    return false;
                const auto observed = frame.pixelColor(at);
                return std::max({qAbs(observed.red() - mark.red()),
                                 qAbs(observed.green() - mark.green()),
                                 qAbs(observed.blue() - mark.blue())}) <= 8;
            };
            return matches({3, 3}, first) && matches({9, 3}, second);
        }

        void paint(QPainter *painter) override {
            painter->fillRect(0, 0, 6, 6, first);
            painter->fillRect(6, 0, 6, 6, second);
        }

    private:
        const QColor first{247, 9, 129}, second{11, 235, 69};
    };

    void capturePresentedEditor(EditorWorkspaceHost &window, const QDir &output) {
        const QString folder = QStringLiteral("presented-client");
        QVERIFY(output.mkpath(folder));
        const QDir files(output.filePath(folder));
        QJsonObject report;
        QCoreApplication::processEvents();
        window.update();
        QGuiApplication::sync();
        QImage frame = presentedClientFrame(window, report);
        bool synchronized = true;
        if (!frame.isNull()) {
            PresentationMarker marker(window);
            marker.setVisible(true);
            const auto awaitMarker = [&](bool visible) {
                window.update();
                QGuiApplication::sync();
                return QTest::qWaitFor([&] {
                    frame = presentedClientFrame(window, report);
                    return !frame.isNull() && marker.presentIn(frame) == visible;
                }, 3000);
            };
            const auto appeared = awaitMarker(true);
            marker.setVisible(false);
            const auto disappeared = awaitMarker(false);
            synchronized = appeared && disappeared;
            report.insert("presentationSynchronized", synchronized);
        }
        if (!frame.isNull()) {
            const auto reference = window.grabWindow().convertToFormat(QImage::Format_RGB32);
            const auto presented = frame.convertToFormat(QImage::Format_RGB32);
            QCOMPARE(presented.size(), reference.size());
            QVERIFY(reference.save(files.filePath(QStringLiteral("qt-client.png"))));
            QVERIFY(frame.save(files.filePath(report.value("method").toString() + ".png")));
            QImage difference(reference.size(), QImage::Format_RGB32);
            comparePixels(reference, presented, report, &difference);
            QVERIFY(difference.save(files.filePath(QStringLiteral("difference.png"))));
            QJsonArray regions;
            const auto scale = window.effectiveDevicePixelRatio();
            const auto recordRegion = [&](const QQuickItem *item) {
                if (!item->isVisible() || item->window() != &window)
                    return;
                const auto physical = scenePixels(item->mapRectToScene(item->boundingRect()), scale);
                const auto bounds = reference.rect().intersected(physical);
                if (bounds.isEmpty())
                    return;
                QJsonObject region{
                    {"class",  item->metaObject()->className()},
                    {"name",   item->objectName()             },
                    {"x",      bounds.x()                     },
                    {"y",      bounds.y()                     },
                    {"width",  bounds.width()                 },
                    {"height", bounds.height()                }
                };
                comparePixels(reference.copy(bounds), presented.copy(bounds), region);
                regions.append(region);
            };
            const auto visit = [&](auto &&self, const QQuickItem *item) -> void {
                if (!item->isVisible())
                    return;
                if (!item->objectName().isEmpty() || qobject_cast<const EditorCanvasItem *>(item))
                    recordRegion(item);
                for (auto *child : item->childItems())
                    self(self, child);
            };
            visit(visit, window.contentItem());
            report.insert("regions", regions);
        }
        QSaveFile manifest(files.filePath(QStringLiteral("capture.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        const auto bytes = QJsonDocument(report).toJson();
        QCOMPARE(manifest.write(bytes), bytes.size());
        QVERIFY(manifest.commit());
        QVERIFY2(synchronized, "The display did not present the current editor page");
    }

    // Keep the real task widget at a reproducible progress point during capture.
    class GalleryTask final : public Task {
    protected:
        void runTask() override {
            while (!isTerminateRequested())
                QThread::msleep(20);
        }
    };

    enum class Module {
        Workspace,
        Tracks,
        Notes,
        Lyrics,
        Mixing,
        Audio,
        Packages,
        Settings,
        Diagnostics
    };

    QString moduleTitle(const Module module) {
        switch (module) {
            case Module::Workspace:
                return QStringLiteral("Project & workspace");
            case Module::Tracks:
                return QStringLiteral("Tracks & timeline");
            case Module::Notes:
                return QStringLiteral("Notes & pitch editing");
            case Module::Lyrics:
                return QStringLiteral("Lyrics & pronunciation");
            case Module::Mixing:
                return QStringLiteral("Voice & mixing");
            case Module::Audio:
                return QStringLiteral("Audio & project I/O");
            case Module::Packages:
                return QStringLiteral("Packages & resources");
            case Module::Settings:
                return QStringLiteral("Preferences");
            case Module::Diagnostics:
                return QStringLiteral("Tasks & diagnostics");
        }
        Q_UNREACHABLE();
    }

    QString moduleId(const Module module) {
        static const QStringList ids{"01-workspace", "02-tracks",   "03-notes",
                                     "04-lyrics",    "05-mixing",   "06-audio",
                                     "07-packages",  "08-settings", "09-diagnostics"};
        return ids.at(static_cast<int>(module));
    }

    QString captureTheme() {
        return qEnvironmentVariable("LITE_CAPTURE_THEME", "light");
    }

    QJsonArray rectJson(const QRect &rect) {
        return {rect.x(), rect.y(), rect.width(), rect.height()};
    }

    void requireCapture(bool success, const QString &message) {
        if (!success)
            throw std::runtime_error(message.toStdString());
    }

    class Gallery {
    public:
        enum class Capture { NativeWindow, WindowsVisibleFrame, WidgetContent };

        explicit Gallery(const QString &outputDirectory) : m_output(outputDirectory) {
        }

        void addReference(const Module module, const QString &title, const QString &name) {
            const QFileInfo sourceInfo(m_output.filePath(name));
            QFile report(sourceInfo.dir().filePath(sourceInfo.completeBaseName() + ".json"));
            QString method = QStringLiteral("reference-image");
            QJsonObject client;
            if (report.open(QIODevice::ReadOnly)) {
                const auto metadata = QJsonDocument::fromJson(report.readAll()).object();
                method = metadata.value(QStringLiteral("captureMethod")).toString(method);
                for (const auto key : {"clientFile", "clientCaptureMethod", "clientSize"})
                    client.insert(key, metadata.value(key));
            }
            const auto moduleDirectory = QStringLiteral("modules/%1").arg(moduleId(module));
            if (QDir::cleanPath(sourceInfo.absolutePath()) ==
                QDir::cleanPath(QDir(m_output.filePath(moduleDirectory)).absolutePath())) {
                addImage(module, title, sourceInfo.filePath(), method, client);
                return;
            }
            const auto path = imagePath(module, title);
            requireCapture(
                m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            // References belong beside the module's other original captures too.
            QFile source(m_output.filePath(name));
            requireCapture(source.open(QIODevice::ReadOnly), source.errorString());
            QSaveFile destination(path);
            requireCapture(destination.open(QIODevice::WriteOnly), destination.errorString());
            const auto bytes = source.readAll();
            requireCapture(source.error() == QFileDevice::NoError, source.errorString());
            requireCapture(destination.write(bytes) == bytes.size(), destination.errorString());
            requireCapture(destination.commit(), destination.errorString());
            addImage(module, title, path, method, client);
        }

        void take(QWidget &widget, const Module module, const QString &title,
                  const Capture capture = Capture::NativeWindow) {
            // QWidget::grab renders the panel directly, even when its native host
            // is occluded. Only compositor captures require an exposed window.
            if (capture != Capture::WidgetContent)
                requireCapture(QTest::qWaitForWindowExposed(widget.window()),
                               QStringLiteral("Screenshot operation failed: %1").arg(title));
            requireCapture(QTest::qWaitFor([&] { return widget.isVisible(); }),
                           QStringLiteral("Widget was not visible: %1").arg(title));
            // Tab/preview switches can resize a native window. Complete Qt layout
            // and repaint before allowing the compositor to capture its next frame.
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            if (widget.layout())
                widget.layout()->activate();
            widget.repaint();
            QTest::qWait(300);
            requireCapture(
                m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            const auto path = imagePath(module, title);
            QString method;
            if (capture == Capture::WidgetContent) {
                // Custom editor panels and popups do not need a repeated host window.
                // Keep exactly their rendered contents, without adding decorative chrome.
                requireCapture(widget.grab().save(path),
                               QStringLiteral("Screenshot operation failed: %1").arg(title));
                method = QStringLiteral("qt-widget-content");
            } else {
                requireCapture(widget.isWindow(),
                               QStringLiteral("Screenshot operation failed: %1").arg(title));
                const auto bounds = capture == Capture::WindowsVisibleFrame
                                        ? WindowFrameUtils::CaptureBounds::WindowsVisibleFrame
                                        : WindowFrameUtils::CaptureBounds::Default;
                requireCapture(
                    WindowFrameUtils::captureWindowChrome(&widget, path, &method, bounds),
                    QStringLiteral("Screenshot operation failed: %1").arg(title));
            }
            qInfo().noquote() << "Captured" << title << "using" << method << "to" << path;
            const auto client = capture == Capture::WidgetContent ? QJsonObject{} : captureClient(widget, path);
            addImage(module, title, path, method, client);
        }

        void show(QWidget &window, const Module module, const QString &title) {
            window.show();
            window.activateWindow();
            take(window, module, title);
            window.hide();
        }

        void show(QQuickWindow &window, Module module, const QString &title) {
            window.show();
            const auto hide = qScopeGuard([&] { window.hide(); });
            window.requestActivate();
            take(window, module, title);
        }

        void take(QQuickWindow &window, Module module, const QString &title,
                  Capture capture = Capture::NativeWindow) {
            QSignalSpy frames(&window, &QQuickWindow::frameSwapped);
            window.update();
            requireCapture(QTest::qWaitForWindowExposed(&window) &&
                               QTest::qWaitFor([&] { return !frames.isEmpty(); }),
                           QStringLiteral("Window did not present a frame: %1").arg(title));
            if (capture == Capture::WidgetContent) {
                addQuickFrame(window.grabWindow(), module, title);
                return;
            }
            requireCapture(m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                           QStringLiteral("Screenshot directory creation failed"));
            const auto path = imagePath(module, title);
            QString method;
            const auto bounds = capture == Capture::WindowsVisibleFrame
                                    ? WindowFrameUtils::CaptureBounds::WindowsVisibleFrame
                                    : WindowFrameUtils::CaptureBounds::Default;
            requireCapture(WindowFrameUtils::captureWindowChrome(window, path, &method, bounds),
                           QStringLiteral("Screenshot operation failed: %1").arg(title));
            addImage(module, title, path, method, captureClient(window, path));
        }

        void addQuickFrame(const QImage &frame, Module module, const QString &title) {
            requireCapture(m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                           QStringLiteral("Screenshot directory creation failed"));
            const auto path = imagePath(module, title);
            requireCapture(!frame.isNull() && frame.save(path),
                           QStringLiteral("Screenshot operation failed: %1").arg(title));
            addImage(module, title, path, QStringLiteral("qt-quick-window"));
        }

        void writeSheet() const {
            requireCapture(!m_entries.isEmpty(), QStringLiteral("No screenshots were requested"));
            QList<Module> modules;
            for (const auto &entry : m_entries) {
                if (!modules.contains(entry.module))
                    modules.append(entry.module);
            }
            std::sort(modules.begin(), modules.end());
            constexpr int margin = 64;
            constexpr int columnGap = 48;
            constexpr int rowGap = 44;
            constexpr int sectionGap = 64;
            constexpr int headingHeight = 52;
            constexpr int headingGap = 24;
            constexpr int captionGap = 12;
            constexpr int minimumCaptionWidth = 320;
            QFont headingFont = QApplication::font();
            headingFont.setPixelSize(40);
            headingFont.setBold(true);
            QFont captionFont = headingFont;
            captionFont.setPixelSize(22);
            captionFont.setBold(false);
            const QFontMetrics captionMetrics(captionFont);

            struct Placement {
                const Entry *entry;
                QRect image;
                QRect caption;
                int row;
            };

            struct Section {
                Module module;
                QRect heading;
                QRect bounds;
                QList<Placement> images;
            };

            // Measure every module at a candidate width using the same flow as painting.
            // Narrow dialogs consume only their own width (or a readable caption width).
            const auto layout = [&](const int width, QList<Section> *result = nullptr) {
                int y = margin;
                for (const auto module : modules) {
                    QList<const Entry *> entries;
                    for (const auto &entry : m_entries) {
                        if (entry.module == module)
                            entries.append(&entry);
                    }
                    if (entries.isEmpty())
                        continue;
                    const int sectionTop = y;
                    Section section{
                        module, QRect(margin, y, width - 2 * margin, headingHeight), {}, {}};
                    y += headingHeight + headingGap;
                    int x = margin;
                    int rowImageHeight = 0;
                    int row = 0;
                    qsizetype rowStart = 0;
                    const auto finishRow = [&] {
                        int bottom = y;
                        for (qsizetype i = rowStart; i < section.images.size(); ++i) {
                            auto &placement = section.images[i];
                            placement.image.moveTop(
                                y + (rowImageHeight - placement.image.height()) / 2);
                            placement.caption.moveTop(placement.image.bottom() + 1 + captionGap);
                            bottom = qMax(bottom, placement.caption.bottom() + 1);
                        }
                        y = bottom;
                    };
                    for (const auto *entry : entries) {
                        const int itemWidth = qMax(minimumCaptionWidth, entry->image.width());
                        if (x > margin && x + itemWidth > width - margin) {
                            finishRow();
                            y += rowGap;
                            x = margin;
                            rowImageHeight = 0;
                            ++row;
                            rowStart = section.images.size();
                        }
                        const int captionHeight =
                            captionMetrics
                                .boundingRect(QRect(0, 0, itemWidth, 10000),
                                              Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                                              entry->title)
                                .height();
                        const int imageX = x + (itemWidth - entry->image.width()) / 2;
                        section.images.append({entry, QRect(QPoint(imageX, y), entry->image.size()),
                                               QRect(x, y + entry->image.height() + captionGap,
                                                     itemWidth, captionHeight),
                                               row});
                        rowImageHeight = qMax(rowImageHeight, entry->image.height());
                        x += itemWidth + columnGap;
                    }
                    finishRow();
                    section.bounds = QRect(0, sectionTop - 24, width, y - sectionTop + 48);
                    if (result)
                        result->append(std::move(section));
                    y += sectionGap;
                }
                return y - sectionGap + margin;
            };
            int minimumWidth = minimumCaptionWidth + 2 * margin;
            for (const auto &entry : m_entries)
                minimumWidth = qMax(minimumWidth, entry.image.width() + 2 * margin);
            const QFontMetrics headingMetrics(headingFont);
            for (const auto module : modules)
                minimumWidth =
                    qMax(minimumWidth,
                         headingMetrics.horizontalAdvance(moduleTitle(module)) + 2 * margin);
            // Each module wraps independently at this maximum, with no aspect
            // target or column count. Stacking more modules only adds height.
            constexpr int maximumRowWidth = 5120;
            requireCapture(
                minimumWidth <= maximumRowWidth,
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            const auto contentWidth = [&](const QList<Section> &sections) {
                int right = minimumWidth - margin;
                for (const auto &section : sections) {
                    for (const auto &placement : section.images)
                        right = qMax(right, placement.caption.right() + 1);
                }
                return right + margin;
            };
            QList<Section> sections;
            const int sheetHeight = layout(maximumRowWidth, &sections);
            const int sheetWidth = contentWidth(sections);
            for (auto &section : sections) {
                section.heading.setWidth(sheetWidth - 2 * margin);
                section.bounds.setWidth(sheetWidth);
            }
            QImage sheet(sheetWidth, sheetHeight, QImage::Format_RGB32);
            requireCapture(
                !sheet.isNull(),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            const bool dark = captureTheme() == QStringLiteral("dark");
            sheet.fill(QColor(dark ? "#353f50" : "#c4cdd9"));
            QPainter painter(&sheet);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.setPen(QColor(dark ? "#e6eaf0" : "#182433"));
            QJsonArray sectionReports;
            for (const auto &section : sections) {
                painter.setFont(headingFont);
                // A section has only a full-width heading. No rule or explanatory subtitle.
                painter.drawText(section.heading, Qt::AlignLeft | Qt::AlignVCenter,
                                 moduleTitle(section.module));
                painter.setFont(captionFont);
                QJsonArray imageReports;
                for (const auto &placement : section.images) {
                    const auto &entry = *placement.entry;
                    painter.drawImage(placement.image.topLeft(), entry.image);
                    painter.drawText(placement.caption,
                                     Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                                     entry.title);
                    QJsonObject shot{
                        {"caption",       entry.title                                   },
                        {"file",          m_output.relativeFilePath(entry.path)         },
                        {"captureMethod", entry.captureMethod                           },
                        {"sourceSize",
                         QJsonArray{entry.sourceSize.width(), entry.sourceSize.height()}},
                        {"imageRect",     rectJson(placement.image)                     },
                        {"captionRect",   rectJson(placement.caption)                   },
                        {"row",           placement.row                                 }
                    };
                    for (auto it = entry.client.begin(); it != entry.client.end(); ++it)
                        shot.insert(it.key(), it.value());
                    imageReports.append(shot);
                }
                sectionReports.append(QJsonObject{
                    {"id",          moduleId(section.module)                                             },
                    {"title",       moduleTitle(section.module)                                          },
                    {"file",        QStringLiteral("modules/%1/review.png").arg(moduleId(section.module))},
                    {"headingRect", rectJson(section.heading)                                            },
                    {"images",      imageReports                                                         }
                });
            }
            painter.end();
            requireCapture(
                sheet.save(m_output.filePath(QStringLiteral("ui-review.png"))),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            for (qsizetype i = 0; i < sections.size(); ++i) {
                const auto path = m_output.filePath(
                    QStringLiteral("modules/%1/review.png").arg(moduleId(sections.at(i).module)));
                requireCapture(
                    sheet.copy(sections.at(i).bounds).save(path),
                    QStringLiteral(
                        "Screenshot directory, image allocation or summary write failed"));
            }
            const QJsonObject report{
                {"complete", true                                      },
                {"theme",    captureTheme()                            },
                {"themeId",  ThemeManager::instance()->currentThemeId()},
                {"size",     QJsonArray{sheet.width(), sheet.height()} },
                {"layout",   QStringLiteral("flow")                    },
                {"sections", sectionReports                            }
            };
            QSaveFile manifest(m_output.filePath(QStringLiteral("ui-review.json")));
            requireCapture(manifest.open(QIODevice::WriteOnly), manifest.errorString());
            const auto json = QJsonDocument(report).toJson();
            requireCapture(manifest.write(json) == json.size(), manifest.errorString());
            requireCapture(manifest.commit(), manifest.errorString());
            const auto reference = qEnvironmentVariable("LITE_UI_GALLERY_REFERENCE");
            if (!reference.isEmpty())
                compareReference(QDir(reference));
            qInfo("Wrote %lld screenshots in %lld UI modules to ui-review.png",
                  static_cast<long long>(m_entries.size()),
                  static_cast<long long>(sections.size()));
        }

    private:
        void compareReference(const QDir &reference) const {
            QFile source(reference.filePath(QStringLiteral("catalog.json")));
            requireCapture(source.open(QIODevice::ReadOnly), source.errorString());
            const auto catalog = QJsonDocument::fromJson(source.readAll()).object();
            auto remaining = catalog.value("modules").toObject();
            requireCapture(!remaining.isEmpty() && catalog.value("theme").toString() == captureTheme(),
                           QStringLiteral("Missing or mismatched gallery reference: %1").arg(source.fileName()));
            QJsonArray compared, added;
            for (const auto &entry : m_entries) {
                const auto module = moduleId(entry.module);
                auto originals = remaining.value(module).toObject();
                const auto original = originals.take(entry.title).toObject();
                const auto relative = m_output.relativeFilePath(entry.path);
                QJsonObject details{{"module", module}, {"caption", entry.title}, {"file", relative}};
                if (original.isEmpty()) {
                    added.append(details);
                    continue;
                }
                remaining.insert(module, originals);
                const auto originalPath = reference.filePath(original.value("file").toString());
                const auto before = QImage(originalPath).convertToFormat(QImage::Format_RGB32);
                const auto after = QImage(entry.path).convertToFormat(QImage::Format_RGB32);
                requireCapture(!before.isNull() && !after.isNull(),
                               QStringLiteral("Cannot compare gallery images for %1").arg(entry.title));
                QImage difference(before.size().expandedTo(after.size()), QImage::Format_RGB32);
                comparePixels(before, after, details, &difference);
                const auto diff = QStringLiteral("differences/") + relative;
                requireCapture(m_output.mkpath(QFileInfo(diff).path()) &&
                                   difference.save(m_output.filePath(diff)),
                               QStringLiteral("Cannot save difference for %1").arg(entry.title));
                details.insert("difference", diff);
                details.insert("reference", m_output.relativeFilePath(originalPath));
                details.insert("referenceMethod", original.value("captureMethod"));
                details.insert("captureMethod", entry.captureMethod);
                details.insert("width", after.width());
                details.insert("height", after.height());
                compared.append(details);
            }
            for (auto it = remaining.begin(); it != remaining.end();) {
                if (it.value().toObject().isEmpty())
                    it = remaining.erase(it);
                else
                    ++it;
            }
            const QJsonObject report{{"referenceRevision", catalog.value("revision")},
                                     {"compared", compared}, {"added", added}, {"missing", remaining}};
            QSaveFile file(m_output.filePath(QStringLiteral("comparison.json")));
            requireCapture(file.open(QIODevice::WriteOnly), file.errorString());
            const auto json = QJsonDocument(report).toJson();
            requireCapture(file.write(json) == json.size() && file.commit(), file.errorString());
        }

        template <typename Window>
        QJsonObject captureClient(Window &window, const QString &path) const {
            QJsonObject details;
            auto frame = presentedClientFrame(window, details);
            auto method = details.value(QStringLiteral("method")).toString();
            if (frame.isNull()) {
                if constexpr (std::is_base_of_v<QWidget, Window>) {
                    frame = window.grab().toImage();
                    method = QStringLiteral("qt-widget-client");
                } else {
                    frame = window.grabWindow();
                    method = QStringLiteral("qt-quick-client");
                }
            }
            const auto relative = QStringLiteral("clients/") + m_output.relativeFilePath(path);
            requireCapture(!frame.isNull() && m_output.mkpath(QFileInfo(relative).path()) &&
                               frame.save(m_output.filePath(relative)),
                           QStringLiteral("Could not save window client for %1").arg(path));
            return {{"clientFile", relative}, {"clientCaptureMethod", method},
                    {"clientSize", QJsonArray{frame.width(), frame.height()}}};
        }

        QString imagePath(const Module module, const QString &title) const {
            auto slug = title.toLower();
            slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), "-");
            slug.remove(QRegularExpression(QStringLiteral("^-|-$")));
            int number = 1;
            for (const auto &entry : m_entries) {
                if (entry.module == module)
                    ++number;
            }
            return m_output.filePath(QStringLiteral("modules/%1/%2-%3.png")
                                         .arg(moduleId(module))
                                         .arg(number, 2, 10, QLatin1Char('0'))
                                         .arg(slug));
        }

        void addImage(const Module module, const QString &title, const QString &path,
                      const QString &captureMethod, QJsonObject client = {}) {
            QImage image(path);
            requireCapture(!image.isNull(),
                           QStringLiteral("Screenshot operation failed: %1").arg(path));
            const auto sourceSize = image.size();
            // Preserve readable panel sizes without stretching small dialogs.
            constexpr QSize maximumSize(1168, 850);
            if (image.width() > maximumSize.width() || image.height() > maximumSize.height())
                image = image.scaled(maximumSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            image.setDevicePixelRatio(1);
            m_entries.append({module, title, path, captureMethod, sourceSize, std::move(image),
                              std::move(client)});
        }

        struct Entry {
            Module module;
            QString title;
            QString path;
            QString captureMethod;
            QSize sourceSize;
            QImage image;
            QJsonObject client;
        };

        QDir m_output;
        QList<Entry> m_entries;
    };

    template <typename OpenDialog>
    void captureProjectPrompt(Gallery &gallery, MainWindow &owner, const QString &caption,
                              OpenDialog openDialog, bool rememberChoice = false) {
        bool captured = false;
        std::exception_ptr failure;
        QTimer capture;
        QObject::connect(&capture, &QTimer::timeout, &owner, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            capture.stop();
            const auto dismiss = qScopeGuard([dialog] { dialog->reject(); });
            try {
                requireCapture(dialog->windowHandle() &&
                                   dialog->windowHandle()->transientParent() == &owner,
                               QStringLiteral("Unexpected dialog owner for %1").arg(caption));
                if (rememberChoice) {
                    auto *check = dialog->findChild<QCheckBox *>();
                    requireCapture(check && check->isVisible(),
                                   QStringLiteral("Missing choice checkbox for %1").arg(caption));
                    check->click();
                }
                gallery.take(*dialog, Module::Workspace, caption);
                captured = true;
            } catch (...) {
                failure = std::current_exception();
            }
        });
        capture.start(10);
        openDialog();
        if (failure)
            std::rethrow_exception(failure);
        requireCapture(captured, QStringLiteral("No dialog was shown for %1").arg(caption));
    }

    void captureApplicationMenus(Gallery &gallery, MainWindow &window) {
        auto *bar = window.menuView();
        QVERIFY(bar);
        if (!bar->isInWindowMenu())
            return;
        const auto take = [&](const char *label, const QString &caption) {
            const auto title = QCoreApplication::translate("MainMenuViewPrivate", label);
            const auto actions = bar->topLevelMenuActions();
            const auto match = std::find_if(actions.cbegin(), actions.cend(), [&](QAction *action) {
                return action->text() == title;
            });
            QVERIFY(match != actions.cend());
            auto *menu = QuickMenu::fromAction(*match);
            QVERIFY(menu);
            const bool collapsed = bar->overflowedMenuActions().contains(*match);
            if (collapsed) {
                TestSupport::openMainMenu(*bar, *bar->overflowMenu());
                TestSupport::clickMenuRow(*bar, *bar->overflowMenu(), **match);
            } else {
                TestSupport::openMainMenu(*bar, *menu);
            }
            auto *surface = bar->menuSurface(menu);
            QVERIFY(surface && surface->window());
            auto *popup = surface->window();
            QVERIFY(popup != &window && QTest::qWaitForWindowExposed(popup));
            gallery.addQuickFrame(popup->grabWindow(), Module::Workspace, caption);
            QTest::keyClick(popup, Qt::Key_Escape);
            QTRY_VERIFY(!bar->menuSurface(menu));
            if (auto *more = bar->menuSurface(bar->overflowMenu())) {
                QTest::keyClick(more->window(), Qt::Key_Escape);
                QTRY_VERIFY(!bar->menuSurface(bar->overflowMenu()));
            }
        };
        take("&File", QStringLiteral("File menu"));
        if (QTest::currentTestFailed())
            return;
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        QVERIFY(runtime && runtime->windowId());
        const Automation::GuiDocumentCommandContext commandContext{
            .documentId = runtime->documentVersion().documentId, .windowId = *runtime->windowId()};
        const auto activeClip = appStatus->activeClipId.get();
        const auto *clip = qobject_cast<SingingClip *>(appModel->findClipById(activeClip));
        QVERIFY(clip && clip->notes().begin() != clip->notes().end());
        const auto selectedNote = Automation::NoteId((*clip->notes().begin())->id());
        const QPointer<QQuickItem> previousFocus(window.activeFocusItem());
        QList<Automation::NoteId> previousSelection;
        for (const int id : appStatus->selectedNotes.get())
            previousSelection.append(Automation::NoteId(id));
        const auto restore = qScopeGuard([&] {
            runtime->facade().setSelectedNotes(commandContext, Automation::ClipId(activeClip),
                                               previousSelection);
            if (previousFocus)
                previousFocus->forceActiveFocus(Qt::OtherFocusReason);
        });
        QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
        QVERIFY(runtime->facade().setSelectedNotes(commandContext, Automation::ClipId(activeClip),
                                                   {selectedNote}));
        take("&Edit", QStringLiteral("Edit menu"));
    }

    void captureMarkerEditors(Gallery &gallery, MainWindow &window) {
        EditTempoDialog tempoDialog(480, 120.0, &window);
        gallery.show(tempoDialog, Module::Tracks, QStringLiteral("Edit tempo"));
        EditTimeSignatureDialog signatureDialog(1, 4, 4, &window);
        gallery.show(signatureDialog, Module::Tracks, QStringLiteral("Edit time signature"));
        const auto capturePopup = [&](auto *anchor, const QString &title) {
            requireCapture(anchor, QStringLiteral("Missing transport control: %1").arg(title));
            window.raise();
            window.requestActivate();
            requireCapture(QTest::qWaitFor([&] {
                               return QGuiApplication::focusWindow() == &window;
                           }),
                           QStringLiteral("Transport window was not active for %1").arg(title));
            TransportInput::click(anchor, Qt::RightButton);
            auto *popup = anchor->template findChild<TimelineMarkerPopup *>();
            requireCapture(popup && QTest::qWaitForWindowExposed(popup),
                           QStringLiteral("Transport popup did not open: %1").arg(title));
            gallery.addQuickFrame(popup->grabWindow(), Module::Tracks, title);
            popup->close();
        };
        capturePopup(window.findChild<TempoComboBox *>(), QStringLiteral("Tempo popup"));
        capturePopup(window.findChild<TimeSignatureComboBox *>(),
                     QStringLiteral("Time signature popup"));
    }

    void captureTransportReadouts(Gallery &gallery, MainWindow &window) {
        auto *view = window.titleBar()->playbackView();
        auto *time = window.findChild<TimeComboBox *>(QStringLiteral("elTime"));
        auto *tempo = window.findChild<TempoComboBox *>(QStringLiteral("elTempo"));
        auto *meter = window.findChild<TimeSignatureComboBox *>(QStringLiteral("elTimeSignature"));
        requireCapture(view && time && tempo && meter,
                       QStringLiteral("Missing transport readouts"));
        auto *strip = view->quickTransportItem();
        requireCapture(strip && strip->window() == &window && strip->isVisible(),
                       QStringLiteral("Transport controls were not shown in the editor window"));
#ifdef Q_OS_WIN
        const auto nativeCapture = [&](auto &host, const QString &name, const QRect &region = {}) {
            QString reason;
            const auto frame = capturePresentedClient(host, reason);
            requireCapture(!frame.isNull(), reason);
            const QDir output(qEnvironmentVariable("LITE_UI_GALLERY"));
            requireCapture(output.mkpath(QStringLiteral("native")),
                           QStringLiteral("Cannot create native capture directory"));
            const auto shot = region.isEmpty() ? frame : frame.copy(region);
            requireCapture(shot.save(output.filePath("native/" + name + ".png")),
                           QStringLiteral("Cannot save native transport capture"));
        };
        const auto bounds =
            scenePixels(strip->mapRectToScene(strip->boundingRect()), window.effectiveDevicePixelRatio());
#endif
        playbackController->setPosition(1200);
        window.requestActivate();
        requireCapture(QTest::qWaitFor(
                           [&] { return QGuiApplication::focusWindow() == &window; }),
                       QStringLiteral("Transport window was not active"));
        gallery.addQuickFrame(captureQuickViewport(window, *strip), Module::Workspace,
                              QStringLiteral("Transport fields"));
#ifdef Q_OS_WIN
        nativeCapture(window, QStringLiteral("fields"), bounds);
#endif
        const auto captureEdit = [&](auto *field, const QString &title) {
            TransportInput::click(field, Qt::LeftButton, true);
            requireCapture(QTest::qWaitFor([&] {
                               auto *input = TransportInput::editor(field);
                               return input && input->hasActiveFocus();
                           }),
                           QStringLiteral("Field was not editable: %1").arg(title));
            gallery.addQuickFrame(captureQuickViewport(window, *strip), Module::Workspace, title);
#ifdef Q_OS_WIN
            nativeCapture(window, field->objectName(), bounds);
#endif
            QTest::keyClick(&window, Qt::Key_Escape);
        };
        captureEdit(time, QStringLiteral("Editing transport time"));
        captureEdit(tempo, QStringLiteral("Editing transport tempo"));
        captureEdit(meter, QStringLiteral("Editing transport meter"));
        TransportInput::click(time, Qt::RightButton);
        auto *popup = time->findChild<TimePopupWidget *>();
        requireCapture(popup && QTest::qWaitForWindowExposed(popup),
                       QStringLiteral("Timecode popup did not open"));
        gallery.addQuickFrame(popup->grabWindow(), Module::Workspace,
                              QStringLiteral("Timecode popup"));
#ifdef Q_OS_WIN
        nativeCapture(*popup, QStringLiteral("timecode-popup"));
#endif
        QTest::keyClick(popup, Qt::Key_Escape);
        requireCapture(QTest::qWaitFor([&] { return !popup->isVisible() && !popup->isExposed(); }),
                       QStringLiteral("Escape did not dismiss the timecode popup"));
    }
    void captureProjectWindows(Gallery &gallery, AppContext &process) {
        using AppOptionsGlobal::ProjectWindowMode;
        const QScopedValueRollback choice(process.m_appOptions->general()->projectWindowMode,
                                          ProjectWindowMode::Ask);
        DocumentWindowManager windows(process);
        const auto createProject = [&](const QString &name) -> DocumentWindowManager::Document & {
            auto &entry = windows.createDocument();
            requireCapture(QTest::qWaitForWindowExposed(entry.window.get()),
                           QStringLiteral("Project window was not exposed: %1").arg(name));
            const SingletonRegistry::Scope scope(entry.context->services());
            auto &runtime = *entry.context->m_coreRuntime;
            const auto draft = Automation::DocumentAutomationFacade::newDocumentDraft(true);
            requireCapture(bool(runtime.documents().commitOpenedDocument(
                               {.expected = runtime.documentVersion()}, draft, {}, name, true)),
                           QStringLiteral("Could not prepare project %1").arg(name));
            requireCapture(entry.window->title() == name,
                           QStringLiteral("Project window did not show %1").arg(name));
            return entry;
        };
        auto &lead = createProject(QStringLiteral("Moonlight"));
        auto &window = *lead.window;
        auto *menuBar = window.menuView();
        requireCapture(menuBar, QStringLiteral("Project menu bar is missing"));

        captureProjectPrompt(gallery, window, QStringLiteral("New project - choose a window"),
                             [&] { menuBar->actionNew()->trigger(); });
        const QString score = QStringLiteral("Evening Sketch.dspx");
        captureProjectPrompt(gallery, window, QStringLiteral("Open project - choose a window"),
                             [&] { window.newOrOpenProject(&window, {score}); });
        captureProjectPrompt(
            gallery, window, QStringLiteral("Open multiple projects"),
            [&] {
                window.newOrOpenProject(&window, {score, QStringLiteral("Chorus.dspx")});
            }, true);

        const auto editProject = [](DocumentWindowManager::Document &entry) {
            const SingletonRegistry::Scope scope(entry.context->services());
            auto &runtime = *entry.context->m_coreRuntime;
            const Automation::TrackId track(entry.context->m_appModel->tracks().first()->id());
            requireCapture(
                bool(runtime.project().renameTrack({.expected = runtime.documentVersion()}, track,
                                                   QStringLiteral("Vocals"))),
                QStringLiteral("Could not edit the gallery project"));
        };
        editProject(lead);
        captureProjectPrompt(gallery, window, QStringLiteral("Unsaved project confirmation"),
                             [&] { windows.close(lead, TerminationSavePolicy::Prompt); });
        auto &harmony = createProject(QStringLiteral("Harmony"));
        editProject(harmony);
        captureProjectPrompt(gallery, window, QStringLiteral("Quit with multiple unsaved projects"),
                             [&] {
                                 windows.terminate(TerminationMode::Exit,
                                                   TerminationSavePolicy::Prompt);
                             });

        const auto taskFor = [](const AppContext &context, const QString &title,
                                const QString &message, int progress) {
            const SingletonRegistry::Scope scope(context.services());
            auto task = std::make_unique<GalleryTask>();
            TaskStatus status;
            status.id = task->id();
            status.title = title;
            status.message = message;
            status.progress = progress;
            task->setStatus(status);
            return task;
        };
        const auto rendering = taskFor(*lead.context, QStringLiteral("Render guide audio"),
                                      QStringLiteral("Rendering audio resources"), 45);
        const auto queued = taskFor(*harmony.context, QStringLiteral("Export audio"),
                                    QStringLiteral("Waiting to start"), 0);
        taskManager->addAndStartTask(rendering.get());
        taskManager->addTask(queued.get());
        const auto finish = qScopeGuard([&] {
            rendering->terminate();
            taskManager->wait();
            QCoreApplication::sendPostedEvents(rendering.get(), QEvent::MetaCall);
            taskManager->removeTask(rendering.get());
            taskManager->removeTask(queued.get());
        });
        requireCapture(QTest::qWaitFor([&] { return rendering->started(); }),
                       QStringLiteral("The sample rendering task did not start"));
        TaskWindow tasks;
        tasks.resize(660, 220);
        gallery.show(tasks, Module::Diagnostics, QStringLiteral("Tasks from two projects"));
    }
} // namespace

void ApplicationGuiTests::uiGalleryLayoutGroupsModules() try {
    QTemporaryDir output;
    QVERIFY(output.isValid());

    struct Sample {
        Module module;
        QString title;
        QSize size;
    };

    // Synthetic inputs exercise grouping, wrapping and different aspect ratios;
    // they are not a checklist of production screenshots.
    const QList<Sample> samples{
        {Module::Workspace, QStringLiteral("Wide sample"),    {1500, 700}},
        {Module::Tracks,    QStringLiteral("Another module"), {700, 400} },
        {Module::Workspace, QStringLiteral("Tall sample"),    {600, 1000}},
        {Module::Workspace, QStringLiteral("Small sample"),   {180, 90}  },
        {Module::Workspace, QStringLiteral("Wrap sample A"),  {1500, 700}},
        {Module::Workspace, QStringLiteral("Wrap sample B"),  {1500, 700}},
        {Module::Workspace, QStringLiteral("Wrap sample C"),  {1500, 700}},
    };
    Gallery gallery(output.path());
    for (const auto &sample : samples) {
        const auto path = sample.title + QStringLiteral(".png");
        QImage image(sample.size, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(output.filePath(path)));
        gallery.addReference(sample.module, sample.title, path);
    }
    gallery.writeSheet();
    QFile file(output.filePath("ui-review.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto report = QJsonDocument::fromJson(file.readAll()).object();
    QVERIFY(report.value("complete").toBool());
    QCOMPARE(report.value("theme").toString(), captureTheme());
    const int sheetWidth = report.value("size").toArray()[0].toInt();
    const int sheetHeight = report.value("size").toArray()[1].toInt();
    QVERIFY(sheetWidth <= 5120);
    const auto rect = [](const QJsonValue &value) {
        const auto a = value.toArray();
        return QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt());
    };
    QList<QString> remaining;
    for (const auto &sample : samples)
        remaining.append(sample.title);
    int previousBottom = -1;
    int contentRight = 0;
    bool wrapped = false;
    for (const auto &sectionValue : report.value("sections").toArray()) {
        const auto section = sectionValue.toObject();
        const auto heading = rect(section.value("headingRect"));
        QVERIFY(heading.top() > previousBottom);
        const auto images = section.value("images").toArray();
        QVERIFY(!images.isEmpty());
        QList<QRect> occupied;
        for (const auto &imageValue : images) {
            const auto image = imageValue.toObject();
            const auto title = image.value("caption").toString();
            const auto sample = std::find_if(samples.begin(), samples.end(),
                                             [&](const Sample &s) { return s.title == title; });
            QVERIFY(sample != samples.end());
            QVERIFY(remaining.removeOne(title));
            QCOMPARE(section.value("id").toString(), moduleId(sample->module));
            QCOMPARE(section.value("title").toString(), moduleTitle(sample->module));
            const auto path = image.value("file").toString();
            QVERIFY(path.startsWith(QStringLiteral("modules/%1/").arg(moduleId(sample->module))));
            QCOMPARE(QImage(output.filePath(path)).size(), sample->size);
            const auto pixels = rect(image.value("imageRect"));
            const auto caption = rect(image.value("captionRect"));
            const auto expectedSize = sample->size.width() > 1168 || sample->size.height() > 850
                                          ? sample->size.scaled({1168, 850}, Qt::KeepAspectRatio)
                                          : sample->size;
            QCOMPARE(pixels.size(), expectedSize);
            QCOMPARE(caption.width(), qMax(320, expectedSize.width()));
            QVERIFY(pixels.top() > heading.bottom());
            int rowTop = pixels.top();
            int rowImageHeight = pixels.height();
            for (const auto &peerValue : images) {
                const auto peer = peerValue.toObject();
                if (peer.value("row").toInt() != image.value("row").toInt())
                    continue;
                const auto peerPixels = rect(peer.value("imageRect"));
                rowTop = qMin(rowTop, peerPixels.top());
                rowImageHeight = qMax(rowImageHeight, peerPixels.height());
            }
            QCOMPARE(pixels.top(), rowTop + (rowImageHeight - pixels.height()) / 2);
            QCOMPARE(caption.top(), pixels.bottom() + 1 + 12);
            const auto bounds = pixels.united(caption);
            contentRight = qMax(contentRight, bounds.right() + 1);
            QVERIFY(QRect(64, 0, sheetWidth - 128, sheetHeight).contains(bounds));
            for (const auto &other : occupied)
                QVERIFY(!bounds.intersects(other));
            occupied.append(bounds);
            previousBottom = qMax(previousBottom, bounds.bottom());
            wrapped |= image.value("row").toInt() > 0;
        }
        QVERIFY(!QImage(output.filePath(section.value("file").toString())).isNull());
    }
    QVERIFY(remaining.isEmpty());
    QVERIFY(wrapped);
    QCOMPARE(sheetWidth, contentRight + 64);
    QCOMPARE(QImage(output.filePath("ui-review.png")).pixelColor(0, 0),
             QColor(captureTheme() == "dark" ? "#353f50" : "#c4cdd9"));
} catch (const std::exception &error) {

    QFAIL(error.what());
}

void ApplicationGuiTests::uiGalleryCaptureFailuresStopImmediately() {
    QTemporaryDir output;
    QVERIFY(output.isValid());
    Gallery gallery(output.path());
    bool continued = false;
    const auto sequence = [&] {
        gallery.addReference(Module::Workspace, QStringLiteral("Missing"), "missing.png");
        continued = true;
        gallery.writeSheet();
    };
    QVERIFY_EXCEPTION_THROWN(sequence(), std::runtime_error);
    QVERIFY(!continued);
    QVERIFY(!QFileInfo::exists(output.filePath("ui-review.json")));

    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::white);
    QVERIFY(image.save(output.filePath("sample.png")));
    gallery.addReference(Module::Workspace, QStringLiteral("Sample"), "sample.png");
    QVERIFY(QDir(output.path()).mkpath("ui-review.png"));
    QVERIFY_EXCEPTION_THROWN(gallery.writeSheet(), std::runtime_error);
    QVERIFY(!QFileInfo::exists(output.filePath("ui-review.json")));

    QTemporaryDir blocked;
    QVERIFY(blocked.isValid());
    QFile file(blocked.filePath("modules"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    Gallery failedCapture(blocked.path());
    QWidget widget;
    widget.resize(50, 50);
    widget.show();
    QVERIFY_EXCEPTION_THROWN(failedCapture.take(widget, Module::Workspace,
                                                QStringLiteral("Cannot save"),
                                                Gallery::Capture::WidgetContent),
                             std::runtime_error);
    QVERIFY(!QFileInfo::exists(blocked.filePath("ui-review.json")));
}

void ApplicationGuiTests::captureTitleBarTransportStates() {
    const auto output = qEnvironmentVariable("LITE_UI_GALLERY");
    if (output.isEmpty())
        QSKIP("Set LITE_UI_GALLERY to capture the transport control states");
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    host.show();
    if (QTest::currentTestFailed())
        return;
    captureTransport(*host.window, QDir(output));
    const auto baseline = qEnvironmentVariable("LITE_TRANSPORT_REFERENCE");
    if (baseline.isEmpty() || QTest::currentTestFailed())
        return;
    const QDir reference(baseline);
    const QDir images(QDir(output).filePath("transport"));
    const auto names = reference.entryList({"*.png"}, QDir::Files);
    QVERIFY(!names.isEmpty());
    QJsonObject states;
    for (const auto &name : names) {
        const auto frame = QImage(images.filePath(name));
        QVERIFY2(!frame.isNull(), qPrintable(name));
        const auto state = QFileInfo(name).completeBaseName();
        QJsonObject metrics;
        compareCanvas(frame, reference.filePath(name), images.filePath(state + "-difference.png"),
                      metrics);
        states.insert(state, metrics);
    }
    QSaveFile manifest(images.filePath("comparison.json"));
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    const auto data = QJsonDocument(states).toJson();
    QCOMPARE(manifest.write(data), data.size());
    QVERIFY(manifest.commit());
}

void ApplicationGuiTests::captureProjectTitleStates() {
    const auto output = qEnvironmentVariable("LITE_UI_GALLERY");
    if (output.isEmpty())
        QSKIP("Set LITE_UI_GALLERY to capture the project title");
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *title = window.titleBar()->titleComboBox();
    auto *surface = title->rootObject()->window();
    QVERIFY(surface && title->rootObject()->isVisible());
    auto *chrome = window.titleBar();
    QVERIFY(chrome);
    window.raise();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTRY_COMPARE(chrome->quickTitleBarItem()->opacity(), 1.0);
    const QDir dir(QDir(output).filePath(QStringLiteral("project-title")));
    QVERIFY(dir.mkpath("."));
    QJsonObject states;
    const auto capture = [&](const QString &state) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCoreApplication::processEvents();
        const auto quickFrame = window.grabWindow();
        QVERIFY(!quickFrame.isNull());
        window.update();
        QGuiApplication::sync();
        const auto *selector = title->rootObject();
        const auto crop = scenePixels(selector->mapRectToScene(selector->boundingRect()),
                                      window.effectiveDevicePixelRatio());
        QVERIFY(quickFrame.rect().contains(crop));
        const auto quickCrop = quickFrame.copy(crop).convertToFormat(QImage::Format_RGB32);
        QVERIFY(quickCrop.save(dir.filePath(state + ".png")));
        QJsonObject details;
        const auto actual = presentedClientFrame(window, details);
        if (!actual.isNull()) {
            QCOMPARE(actual.size(), quickFrame.size());
            const auto pixels = actual.copy(crop).convertToFormat(QImage::Format_RGB32);
            QVERIFY(pixels.save(dir.filePath(state + "-presented.png")));
            comparePixels(quickCrop, pixels, details);
        }
        states.insert(state, details);
    };
    window.setTitle(QStringLiteral("Nocturne & Piano"));
    QTest::mouseMove(&window, QPoint(2, qRound(title->rootObject()->height()) + 45));
    capture(QStringLiteral("idle"));
    const auto center = title->rootObject()->boundingRect().center();
    const auto hoverPosition = title->rootObject()->mapToScene(center).toPoint();
    QTest::mouseMove(&window, hoverPosition);
    capture(QStringLiteral("hover"));
    title->showPopup();
    QTRY_VERIFY(title->popupWindow()->isVisible());
    capture(QStringLiteral("expanded"));
    title->hidePopup();
    QTest::mouseMove(&window, QPoint(2, qRound(title->rootObject()->height()) + 45));
    title->rootObject()->setEnabled(false);
    capture(QStringLiteral("disabled"));
    title->rootObject()->setEnabled(true);
    window.setTitle(QStringLiteral("Nocturne - %1").arg(QStringLiteral("Piano ").repeated(24)));
    QTRY_VERIFY(title->visibleTitle() != window.title());
    capture(QStringLiteral("elided"));
    QSaveFile manifest(dir.filePath("capture.json"));
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    const auto bytes = QJsonDocument(states).toJson();
    QCOMPARE(manifest.write(bytes), bytes.size());
    QVERIFY(manifest.commit());

    QTemporaryDir projectDirectory;
    QVERIFY(projectDirectory.isValid());
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restoreSettings = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateGeneral({}, settings.get().general));
    });
    QVERIFY(runtime.settings().clearRecentProjectFiles({}));
    const auto path = projectDirectory.filePath(QStringLiteral("Duet.dspx"));
    QVERIFY(runtime.documents().saveDocument(commandContext(), path));
    QVERIFY(runtime.settings().addRecentProjectFile({}, path));
    title->showPopup();
    auto *popup = title->popupWindow();
    QVERIFY(QTest::qWaitForWindowExposed(popup));
    QVERIFY(popup->grabWindow().save(dir.filePath("project-switcher.png")));
    auto *list = popup->rootObject()->findChild<QQuickItem *>("filePopupRecentList");
    QVERIFY(list);
    const auto rows = list->childItems();
    const auto current = std::ranges::find_if(rows, [&](const QQuickItem *row) {
        return row->property("fullPath").toString() == path;
    });
    QVERIFY(current != rows.end());
    auto *more = (*current)->findChild<QQuickItem *>("filePopupMoreButton");
    QVERIFY(more && more->isVisible());
    const auto global = more->mapToGlobal(more->boundingRect().center());
    QTest::mouseClick(popup, Qt::LeftButton, Qt::NoModifier, popup->mapFromGlobal(global).toPoint());
    auto *menu = popup->rootObject()->findChild<QObject *>("filePopupMoreMenu");
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("visible").toBool());
    auto *remove = menu->findChild<QQuickItem *>("removeRecentProject");
    QVERIFY(remove && !remove->isEnabled());
    auto *menuWindow = remove->window();
    QVERIFY(menuWindow && menuWindow->transientParent() == popup);
    QVERIFY(QTest::qWaitForWindowExposed(menuWindow));
    QVERIFY(menuWindow->grabWindow().save(dir.filePath("recent-project-more.png")));
    QTest::keyClick(menuWindow, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());
    title->hidePopup();
}

void ApplicationGuiTests::captureUiGallery() try {
    const auto output = qEnvironmentVariable("LITE_UI_GALLERY");
    if (output.isEmpty())
        QSKIP("Set LITE_UI_GALLERY to generate the UI review artifact");
    QVERIFY(QDir().mkpath(output));
    Gallery gallery(output);

    const auto capturePackages = [&gallery](WindowDialogs::Owner owner) {
        PackageManagerDialog packages(owner);
        auto *theme = ThemeManager::instance();
        theme->addStyleRoot(&packages);
        const auto removeStyle = qScopeGuard([&] { theme->removeStyleRoot(&packages); });
        packages.show();
        packages.activateWindow();
        QCursor::setPos(packages.mapToGlobal(QPoint(10, 10)));
        gallery.take(packages, Module::Packages, QStringLiteral("Installed packages"));
        QTRY_VERIFY(packages.packages()->rowCount() > 0);
        packages.selectPackage(0);
        QTRY_COMPARE(packages.currentPackageRow(), 0);
        gallery.take(packages, Module::Packages, QStringLiteral("Package details"));
    };
    if (qEnvironmentVariableIsSet("LITE_CAPTURE_PACKAGE_MANAGER")) {
        QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
        QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
        capturePackages(nullptr);
        if (!QTest::currentTestFailed())
            gallery.writeSheet();
        return;
    }

    if (qEnvironmentVariableIsSet("LITE_CAPTURE_AUDIO_RESOURCES")) {
        auto draft = Automation::DocumentAutomationFacade::newDocumentDraft(false);
        Automation::TrackDraftDto track;
        track.name = QStringLiteral("Guide audio");
        for (const auto &name : {QStringLiteral("Guide waveform"), QStringLiteral("Room sound")}) {
            Automation::ClipDraftDto clip;
            clip.type = Automation::ClipDraftDto::Type::Audio;
            clip.properties.name = name;
            clip.properties.start = track.clips.size() * 480;
            clip.properties.length = clip.properties.clipLen = 480;
            clip.audioPath = QStringLiteral("/Projects/Duet/Recordings/%1.wav").arg(name);
            track.clips.append(clip);
        }
        draft.tracks = {track};
        auto &runtime = *context->m_coreRuntime;
        QVERIFY(runtime.documents().commitNewDocument(commandContext(), draft));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        const auto &clips = appModel->tracks().first()->clips();
        QCOMPARE(clips.count(), 2);
        auto clip = clips.begin();
        auto *matched = qobject_cast<AudioClip *>(*clip++);
        QVERIFY(matched);
        QTRY_COMPARE(matched->pathStatus(), AudioClip::PathStatus::Missing);
        matched->setPathStatus(AudioClip::PathStatus::Unconfirmed);
        const int missing = (*clip)->id();
        ResourceCheckDialog resources({missing}, {matched->id()});
        auto *theme = ThemeManager::instance();
        theme->addStyleRoot(&resources);
        const auto removeStyle = qScopeGuard([&] { theme->removeStyleRoot(&resources); });
        resources.resize(1000, 560);
        resources.show();
        resources.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&resources));
        auto *body = resources.body();
        const auto take = [&](const QString &title) {
            gallery.take(*body, Module::Packages, title, Gallery::Capture::WidgetContent);
            if (QGuiApplication::platformName() != QStringLiteral("offscreen"))
                gallery.take(resources, Module::Packages, title + QStringLiteral(" - window"));
        };
        take(QStringLiteral("Audio resources"));
        auto *window = resources.windowHandle();
        const auto firstRow = body->contentsRect().topLeft() + QPoint(14, 44);
        QTest::mouseClick(window, Qt::LeftButton, {},
                          window->mapFromGlobal(body->mapToGlobal(firstRow)));
        take(QStringLiteral("Missing audio selected"));
        QTest::keyClick(window, Qt::Key_Down);
        take(QStringLiteral("Matched audio selected"));
        gallery.writeSheet();
        return;
    }

    const bool captureLyricRulePages = qEnvironmentVariableIsSet("LITE_CAPTURE_LYRIC_RULE_PAGES");
    if (captureLyricRulePages || qEnvironmentVariableIsSet("LITE_CAPTURE_FILL_LYRIC")) {
        createLyricSelection(480, true);
        if (QTest::currentTestFailed())
            return;
        QList<Note *> notes;
        for (auto *note : singingClip->notes())
            notes.append(note);
        for (bool expanded : {false, true}) {
            if (captureLyricRulePages && !expanded)
                continue;
            const QScopedValueRollback showText(appOptions->fillLyric()->baseVisible, true);
            const QScopedValueRollback showPreview(appOptions->fillLyric()->extVisible, expanded);
            LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(),
                               std::make_shared<FillLyric::LyricLanguageContext>(
                                   QStringList{TestSupport::fixtureLanguage()},
                                   TestSupport::fixtureLanguage(), QString{}));
            auto *theme = ThemeManager::instance();
            theme->addStyleRoot(&dialog);
            const auto removeStyle = qScopeGuard([&] { theme->removeStyleRoot(&dialog); });
            dialog.resize(960, 640);
            dialog.show();
            dialog.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&dialog));
            if (captureLyricRulePages) {
                auto *tabs = dialog.findChild<SegmentedTabBar *>(QStringLiteral("lyricTabs"));
                auto *pages = dialog.findChild<QStackedWidget *>(QStringLiteral("lyricPages"));
                QVERIFY(tabs && pages);
                for (int index : {1, 2}) {
                    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(index).center());
                    QCOMPARE(tabs->currentIndex(), index);
                    dialog.resize(960, 640);
                    QCursor::setPos(dialog.mapToGlobal(QPoint(10, 10)));
                    const auto title = QStringLiteral("Fill lyrics - %1").arg(tabs->tabText(index));
                    gallery.take(dialog, Module::Lyrics, title);
                    auto *view = pages->currentWidget()->findChild<QQuickWidget *>();
                    auto *list = LyricInput::item(view, QStringLiteral("lyricRuleList"));
                    QVERIFY(view && list);
                    view->setFocus();
                    list->forceActiveFocus();
                    QTest::keyClick(view, Qt::Key_Home);
                    QTRY_COMPARE(list->property("currentIndex").toInt(), 0);
                    gallery.take(dialog, Module::Lyrics, title + QStringLiteral(" - Built-in"));
                    LyricInput::click(view, LyricInput::item(view, QStringLiteral("addLyricRule")));
                    if (tabs->tabText(index) == LyricDialog::tr("Tagger"))
                        LyricInput::click(view, LyricInput::item(view, QStringLiteral("addTaggerEntry")));
                    QCursor::setPos(dialog.mapToGlobal(QPoint(10, 10)));
                    gallery.take(dialog, Module::Lyrics, title + QStringLiteral(" - Custom"));
                }
                continue;
            }
            auto *input = dialog.findChild<FillLyric::LyricBaseWidget *>();
            QVERIFY(input);
            input->setLyricText(QStringLiteral("la la la"));
            dialog.setLangNotes();
            QCursor::setPos(dialog.mapToGlobal(QPoint(10, 10)));
            const auto name =
                expanded ? QStringLiteral("Lyric preview") : QStringLiteral("Lyric input");
            gallery.take(*dialog.body(), Module::Lyrics, name, Gallery::Capture::WidgetContent);
#ifdef Q_OS_WIN
            QString reason;
            const auto image = capturePresentedClient(dialog, reason);
            QVERIFY2(!image.isNull(), qPrintable(reason));
            const auto origin = dialog.body()->mapTo(&dialog, QPointF());
            const auto dpr = dialog.devicePixelRatioF();
            const QPoint start = (origin * dpr).toPoint();
            const QPoint end =
                ((origin + QPointF(dialog.body()->width(), dialog.body()->height())) * dpr)
                    .toPoint();
            QDir path(output);
            QVERIFY(path.mkpath(QStringLiteral("native")));
            QVERIFY(image.copy(QRect(start, QSize(end.x() - start.x(), end.y() - start.y())))
                        .save(path.filePath(QStringLiteral("native/%1.png").arg(name))));
#endif
        }
        gallery.writeSheet();
        return;
    }
    if (qEnvironmentVariableIsSet("LITE_CAPTURE_SPEAKER_MIX")) {
        const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
        const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
        const SpeakerInfo air(QStringLiteral("air"), QStringLiteral("Air"));
        const SingerInfo singer(
            {QStringLiteral("fixture"), QStringLiteral("gallery"), QVersionNumber(1)},
            QStringLiteral("Gallery"), {bright, warm, air});
        SpeakerMixModel::SpeakerMixData partial;
        partial.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
        partial.sources = {{air}, {bright}};
        partial.fixedWeights = {0.37};
        const auto capture = [&](const QString &name, const SpeakerMixModel::SpeakerMixData &mix) {
            SpeakerMixDialog dialog(singer, mix);
            auto *theme = ThemeManager::instance();
            theme->addStyleRoot(&dialog);
            const auto removeStyle = qScopeGuard([&] { theme->removeStyleRoot(&dialog); });
            dialog.resize(552, 436);
            dialog.show();
            dialog.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&dialog));
            QCursor::setPos(dialog.mapToGlobal(QPoint(10, 10)));
            gallery.take(*dialog.body(), Module::Mixing, name, Gallery::Capture::WidgetContent);
#ifdef Q_OS_WIN
            QString reason;
            const auto image = capturePresentedClient(dialog, reason);
            QVERIFY2(!image.isNull(), qPrintable(reason));
            const auto origin = dialog.body()->mapTo(&dialog, QPointF());
            const auto dpr = dialog.devicePixelRatioF();
            const QPoint start = (origin * dpr).toPoint();
            const QPoint end =
                ((origin + QPointF(dialog.body()->width(), dialog.body()->height())) * dpr)
                    .toPoint();
            const QDir dir(output);
            QVERIFY(dir.mkpath(QStringLiteral("native")));
            QVERIFY(image.copy(QRect(start, QSize(end.x() - start.x(), end.y() - start.y())))
                        .save(dir.filePath(QStringLiteral("native/%1.png").arg(name))));
            if (name == QStringLiteral("All voices") &&
                qEnvironmentVariableIsSet("LITE_CAPTURE_SPEAKER_PROMPTS")) {
                for (const auto &kind : {QStringLiteral("name"), QStringLiteral("confirm")}) {
                    if (kind == QStringLiteral("name"))
                        SpeakerMixInput::click(dialog, QStringLiteral("mixSave"));
                    else {
                        SpeakerMixInput::click(dialog, QStringLiteral("mixMore"));
                        SpeakerMixInput::click(dialog, QStringLiteral("mixInitialize"));
                    }
                    QPointer<QQuickWindow> prompt;
                    QTRY_VERIFY((prompt = SpeakerMixInput::prompt(dialog)) &&
                                QGuiApplication::focusWindow() == prompt);
                    const auto frame = capturePresentedClient(*prompt, reason);
                    QVERIFY2(!frame.isNull(), qPrintable(reason));
                    QVERIFY(
                        frame.save(dir.filePath(QStringLiteral("native/prompt-%1.png").arg(kind))));
                    QTest::keyClick(prompt, Qt::Key_Escape);
                    QTRY_VERIFY(!prompt || !prompt->isVisible());
                }
            }
#endif
        };
        capture(QStringLiteral("All voices"), {});
        capture(QStringLiteral("Custom mix"), partial);
        gallery.writeSheet();
        return;
    }
    if (qEnvironmentVariableIsSet("LITE_CAPTURE_TRANSPORT_FIELDS")) {
        TestSupport::MainWindowFixture host(
            TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
        host.show();
        if (QTest::currentTestFailed())
            return;
        captureTransportReadouts(gallery, *host.window);
        gallery.writeSheet();
        return;
    }
    if (qEnvironmentVariableIsSet("LITE_CAPTURE_TIMELINE_MARKERS")) {
        TestSupport::MainWindowFixture host(
            TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
        host.show();
        if (QTest::currentTestFailed())
            return;
        captureMarkerEditors(gallery, *host.window);
        gallery.writeSheet();
        return;
    }
    const auto canvasMode = qEnvironmentVariable("LITE_CAPTURE_EDITOR_CANVASES");
    const bool keyboardReferenceMode = canvasMode == QStringLiteral("keyboard-reference");
    QVERIFY(canvasMode.isEmpty() || canvasMode == QStringLiteral("quick") || keyboardReferenceMode);
    const auto nativeReference = QStringLiteral("modules/01-workspace/title-bar-native-frame.png");
    const auto framelessReference = QStringLiteral("modules/01-workspace/title-bar-frameless.png");
    if (canvasMode.isEmpty() && (qEnvironmentVariableIsSet("LITE_SCREENSHOT_DESKTOP_CAPTURE") ||
                                 QFileInfo::exists(QDir(output).filePath(nativeReference)))) {
        gallery.addReference(Module::Workspace, QStringLiteral("Main window - system frame"),
                             nativeReference);
        gallery.addReference(Module::Workspace, QStringLiteral("Main window - frameless"),
                             framelessReference);
    }

    if (canvasMode.isEmpty())
        captureProjectWindows(gallery, *context);
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    createLyricSelection(480, true);
    if (QTest::currentTestFailed())
        return;
    view->setDataContext(nullptr);
    view.reset();
    scene.reset();
    QSize clientSize;
    if (keyboardReferenceMode) {
        const auto extent = qEnvironmentVariable("LITE_KEYBOARD_REFERENCE_CLIENT_SIZE").split('x');
        QCOMPARE(extent.size(), 2);
        clientSize = {extent.front().toInt(), extent.back().toInt()};
        QVERIFY(!clientSize.isEmpty());
    }
    host.show(clientSize);
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *trackEditor = window.findChild<TrackEditorView *>();
    QVERIFY(trackEditor);
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *editor = bottom->clipEditorView();

    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().saveDocument(commandContext(),
                                              dataRoot.filePath(QStringLiteral("Duet.dspx"))));
    Automation::TrackDraftDto audioTrack;
    audioTrack.name = QStringLiteral("Guide audio");
    const auto track = runtime.project().insertTrack(commandContext(), 1, audioTrack);
    QVERIFY(track);
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.properties.name = QStringLiteral("Guide waveform");
    audio.properties.start = 960;
    audio.properties.length = 1920;
    audio.properties.clipLen = 1920;
    audio.audioPath = dataRoot.filePath(QStringLiteral("gallery.wav"));
    constexpr int sampleRate = 8000;
    QVector<float> wave(4 * sampleRate);
    for (qsizetype i = 0; i < wave.size(); ++i) {
        const double time = static_cast<double>(i) / sampleRate;
        const double envelope = 0.25 + 0.2 * std::sin(2 * std::numbers::pi * 2 * time);
        wave[i] = static_cast<float>(envelope * std::sin(2 * std::numbers::pi * 220 * time));
    }
    QVERIFY(TestSupport::writeWave(audio.audioPath, wave, 1, sampleRate));
    const auto inserted = runtime.project().insertClips(
        commandContext(),
        {
            {.trackId = Automation::TrackId(track.get().affectedObjects.first().value),
             .clip = audio}
    });
    QVERIFY(inserted);
    auto *audioClip = dynamic_cast<AudioClip *>(
        context->m_appModel->findClipById(inserted.get().affectedObjects.first().value));
    QVERIFY(audioClip);

    const auto audioTrackId = Automation::TrackId(track.get().affectedObjects.first().value);
    QVERIFY(runtime.project().setTrackSolo(commandContext(), trackId, true));
    QVERIFY(runtime.project().setTrackMute(commandContext(), audioTrackId, true));
    QVERIFY(runtime.project().setTrackGain(commandContext(), audioTrackId, -6.0));
    QVERIFY(runtime.project().setTrackPan(commandContext(), audioTrackId, -0.3));
    QVERIFY(runtime.project().setTrackPan(commandContext(), trackId, 0.3));
    QVERIFY(context->m_appModel->tracks().at(0)->control().solo());
    QVERIFY(context->m_appModel->tracks().at(1)->control().mute());

    // The fixture already contains a third track. Give it useful reference
    // notes and resolve every track's color in its final visual order.
    QCOMPARE(context->m_appModel->tracks().size(), 3);
    for (qsizetype index = 0; index < context->m_appModel->tracks().size(); ++index) {
        auto *item = context->m_appModel->tracks().at(index);
        QVERIFY(runtime.project().setTrackColor(commandContext(), Automation::TrackId(item->id()),
                                                static_cast<int>(index)));
    }
    const auto harmonyTrackId = Automation::TrackId(context->m_appModel->tracks().last()->id());
    QVERIFY(runtime.project().renameTrack(commandContext(), harmonyTrackId,
                                          QStringLiteral("Harmony reference")));
    Automation::ClipDraftDto harmony;
    harmony.properties.name = QStringLiteral("Harmony reference");
    harmony.properties.length = harmony.properties.clipLen = 3840;
    for (int index = 0; index < 4; ++index) {
        Automation::NoteDraftDto note;
        note.localStart = 240 + index * 720;
        note.length = 480;
        note.keyIndex = index % 2 == 0 ? 62 : 64;
        note.lyric = QStringLiteral("la");
        note.language = QStringLiteral("eng");
        harmony.notes.append(note);
    }
    QVERIFY(runtime.project().insertClips(commandContext(),
                                          {
                                              {.trackId = harmonyTrackId, .clip = harmony}
    }));
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto originalAppearance = settings.get().appearance;
    const auto restoreAppearance =
        qScopeGuard([&] { runtime.settings().updateAppearance({}, originalAppearance); });
    auto appearance = originalAppearance;
    appearance.showGhostNotes = true;
    appearance.showTimeLane = true;
    QVERIFY(runtime.settings().updateAppearance({}, appearance));

    // Seed the same model layers used by generated, hand-drawn and anchor data.
    // These deterministic fixture values do not require a live inference service.
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 15000);
    Automation::CurveDraftDto generated;
    Automation::CurveDraftDto handDrawn;
    Automation::CurveDraftDto background;
    generated.localStart = background.localStart = 0;
    handDrawn.localStart = 240;
    for (int tick = 0; tick < 3840; tick += generated.step) {
        const double phase = 2 * std::numbers::pi * tick / 1440.0;
        generated.values.append(static_cast<int>(-36000 + 18000 * std::sin(phase)));
        background.values.append(static_cast<int>(2500 * std::cos(phase * 0.7)));
        if (tick >= 240 && tick < 1200)
            handDrawn.values.append(static_cast<int>(-20000 + 10000 * std::sin(phase * 1.7)));
    }
    Automation::CurveDraftDto anchors;
    anchors.type = Automation::CurveDraftDto::Type::Anchor;
    anchors.nodes = {
        {1440, -52000, AnchorNode::Linear },
        {1980, -14000, AnchorNode::Hermite},
        {2520, -44000, AnchorNode::Hermite},
        {3060, -18000, AnchorNode::None   },
        {3600, -60000, AnchorNode::Linear }
    };
    const auto clipId = Automation::ClipId(singingClip->id());
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Breathiness,
                                                  Param::Edited, {handDrawn, anchors}));
    QCOMPARE(singingClip->params.breathiness.curves(Param::Edited).size(), 2);

    Automation::CurveDraftDto generatedPitch;
    Automation::CurveDraftDto drawnPitch;
    drawnPitch.localStart = 240;
    for (int tick = 0; tick < 3840; tick += generatedPitch.step) {
        const double phase = 2 * std::numbers::pi * tick / 1440.0;
        generatedPitch.values.append(static_cast<int>(6000 + 80 * std::sin(phase)));
        if (tick >= 240 && tick < 1200)
            drawnPitch.values.append(static_cast<int>(6120 + 110 * std::sin(phase * 1.7)));
    }
    Automation::CurveDraftDto pitchAnchors;
    pitchAnchors.type = Automation::CurveDraftDto::Type::Anchor;
    pitchAnchors.nodes = {
        {1440, 5980, AnchorNode::Linear },
        {1980, 6250, AnchorNode::Hermite},
        {2520, 6070, AnchorNode::Hermite},
        {3060, 6400, AnchorNode::None   },
        {3600, 5900, AnchorNode::Linear }
    };
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Pitch,
                                                  Param::Original, {generatedPitch}));
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Pitch,
                                                  Param::Edited, {drawnPitch, pitchAnchors}));
    QCOMPARE(singingClip->params.pitch.curves(Param::Original).size(), 1);
    QCOMPARE(singingClip->params.pitch.curves(Param::Edited).size(), 2);

    // Pitch edits invalidate variance inference. Wait for that work before
    // seeding the generated parameter layer, or inference replaces it with
    // the bundled voicebank's flat defaults while screenshots are being taken.
    QTRY_VERIFY_WITH_TIMEOUT(
        std::all_of(singingClip->pieces().cbegin(), singingClip->pieces().cend(),
                    [](const InferPiece *piece) {
                        return piece->state == QStringLiteral("Acoustic.Awaiting") ||
                               piece->state == QStringLiteral("Ready");
                    }) &&
            taskManager->tasks().isEmpty(),
        15000);
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Breathiness,
                                                  Param::Original, {generated}));
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Tension,
                                                  Param::Original, {background}));
    const auto verifyGeneratedParameters = [&] {
        const auto &curves = singingClip->params.breathiness.curves(Param::Original);
        QCOMPARE(curves.size(), 1);
        const auto *curve = dynamic_cast<const DrawCurve *>(curves.first());
        QVERIFY(curve);
        QCOMPARE(curve->values(), generated.values);
        QVERIFY(*std::max_element(curve->values().cbegin(), curve->values().cend()) -
                    *std::min_element(curve->values().cbegin(), curve->values().cend()) >
                30000);
    };

    if (!canvasMode.isEmpty()) {
        QJsonObject report;
        const QDir directory(output);
        QTRY_COMPARE(audioDecodingController->loadState(audioClip),
                     AppGlobal::AudioClipLoadState::Loaded);
        QVERIFY(window.setEditorPanelVisibility(true, true));
        QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
        editor->onActiveClipChanged(singingClip->id());
        QVERIFY(editor->setRegionVisibility(true, true));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QVERIFY(trackEditor->setViewScale(2.0, 1.0));
        QVERIFY(trackEditor->centerAt(1920, 1.0));
        QVERIFY(editor->setViewScale(2.0, 1.0));
        QVERIFY(editor->centerAt(1920, 61.0));
        if (keyboardReferenceMode) {
            QCOMPARE(window.size(), clientSize);
            const auto reference = qEnvironmentVariable("LITE_KEYBOARD_REFERENCE");
            QVERIFY(!reference.isEmpty());
            QVERIFY(editor->setEditMode(EditorViewGlobal::EditPitchAnchor));
            report.insert("client", QJsonObject{{"width", window.width()},
                                                 {"height", window.height()},
                                                 {"dpr", window.effectiveDevicePixelRatio()}});
            captureEditorKeyboards(*editor, directory, report, reference);
            if (!QTest::currentTestFailed())
                writeCanvasViewports(directory, report);
            return;
        }
        playbackController->setPosition(960);
        captureCanvas<TrackCanvasItem>(*trackEditor, directory,
                                                           QStringLiteral("tracks"), report);
        QVERIFY(editor->setEditMode(EditorViewGlobal::Select));
        appStatus->selectedNotes = QList<int>{};
        captureCanvas<PianoRollCanvasItem>(
            *editor, directory, QStringLiteral("notes"), report);
        capturePresentedEditor(window, directory);
        appStatus->selectedNotes = QList<int>{(*singingClip->notes().begin())->id()};
        captureCanvas<PianoRollCanvasItem>(
            *editor, directory, QStringLiteral("selected-note"), report);
        QVERIFY(editor->setEditMode(EditorViewGlobal::EditPitchAnchor));
        captureCanvas<PianoRollCanvasItem>(
            *editor, directory, QStringLiteral("pitch-anchors"), report);
        QVERIFY(editor->setEditMode(EditorViewGlobal::Select));
        capturePianoInlineText(*editor, **singingClip->notes().begin(), directory, report);
        QVERIFY(editor->setEditMode(EditorViewGlobal::EditPitchAnchor));
        captureEditorKeyboards(*editor, directory, report);
        if (QTest::currentTestFailed())
            return;
        editor->onActiveClipChanged(audioClip->id());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QVERIFY(editor->setTimeViewport(960, 2.0));
        captureCanvas<AudioCanvasItem>(
            *editor, directory, QStringLiteral("waveform"), report, true);
        {
            auto *toggle = window.findChild<QAction *>(QStringLiteral("actionTimeLane"));
            auto *timeLane = trackEditor->findChild<InfoLaneItem *>(QStringLiteral("timeAxisLaneView"));
            QVERIFY(toggle && timeLane);
            const auto originallyChecked = toggle->isChecked();
            const auto restoreLane = qScopeGuard([&] {
                if (toggle->isChecked() != originallyChecked)
                    toggle->trigger();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            });
            if (!originallyChecked)
                toggle->trigger();
            auto *lane = timeLane;
            QTRY_VERIFY(lane && lane->isVisible() && lane->window());
            QSignalSpy drawn(lane->window(), &QQuickWindow::afterRendering);
            lane->update();
            QTRY_VERIFY(!drawn.isEmpty());
            capturePresentedEditor(window, QDir(directory.filePath(QStringLiteral("audio"))));
        }
        captureClipTitle(*trackEditor, *audioClip, directory, report);
        writeCanvasViewports(directory, report);
        const auto profilePath = qEnvironmentVariable("LITE_EDITOR_FRAME_PROFILE");
        const auto pitchProfilePath = qEnvironmentVariable("LITE_EDITOR_PITCH_FRAME_PROFILE");
        if (profilePath.isEmpty() && pitchProfilePath.isEmpty()) {
            QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
            editor->onActiveClipChanged(singingClip->id());
            emit bottom->detachRequested();
            auto *detached = window.detachedPanelWindow();
            QVERIFY(detached && QTest::qWaitForWindowExposed(detached));
            QVERIFY(bottom->quickContent());
            QCOMPARE(bottom->quickContent()->window(), detached);
            capturePresentedEditor(*detached, QDir(directory.filePath(QStringLiteral("detached"))));
            detached->close();
            QTRY_VERIFY(!detached->isVisible());
        }
        if (!profilePath.isEmpty() || !pitchProfilePath.isEmpty()) {
            constexpr int noteCount = 1536, spacing = 30;
            constexpr int clipLength = noteCount * spacing;
            Automation::ClipDraftDto dense;
            dense.type = Automation::ClipDraftDto::Type::Singing;
            dense.properties.name = QStringLiteral("Keyboard and pitch");
            dense.properties.length = dense.properties.clipLen = clipLength;
            dense.notes.reserve(noteCount);
            for (int index = 0; index < noteCount; ++index) {
                Automation::NoteDraftDto note;
                note.localStart = index * spacing;
                note.length = spacing - 3;
                note.keyIndex = 48 + index % 24;
                note.lyric = index % 2 ? QStringLiteral("la") : QStringLiteral("na");
                note.language = QStringLiteral("eng");
                dense.notes.append(note);
            }
            Automation::TrackDraftDto track;
            track.clips.append(std::move(dense));
            const auto trackIndex = context->m_appModel->tracks().size();
            QVERIFY(runtime.project().insertTrack(commandContext(), trackIndex, track));
            const auto &clips = context->m_appModel->tracks().last()->clips();
            QCOMPARE(clips.count(), 1);
            auto *clip = qobject_cast<SingingClip *>(*clips.begin());
            QVERIFY(clip);
            QCOMPARE(clip->notes().count(), noteCount);
            QVERIFY(window.setEditorPanelVisibility(false, true));
            editor->onActiveClipChanged(clip->id());
            QVERIFY(editor->setRegionVisibility(true, false));
            auto *canvas = editor->findChild<PianoRollCanvasItem *>();
            QTRY_VERIFY(canvas && canvas->isVisible());
            auto *surface = canvas->window();
            QVERIFY(surface && surface->isVisible());
            std::unique_ptr<QQuickWindow> nativeWindow;
            if (qEnvironmentVariableIntValue("LITE_EDITOR_FRAME_PROFILE_NATIVE_WINDOW")) {
                nativeWindow = std::make_unique<QQuickWindow>();
                nativeWindow->setTitle(QStringLiteral("Editor frame profile"));
                nativeWindow->setScreen(surface->screen());
                nativeWindow->setFlags(Qt::Window | Qt::FramelessWindowHint);
                const auto size = canvas->size();
                nativeWindow->setGeometry(QRect(canvas->mapToGlobal(QPointF()).toPoint(),
                                                size.toSize()));
                canvas = new PianoRollCanvasItem(nativeWindow->contentItem());
                canvas->setSize(size);
                canvas->setCanvasFont(QGuiApplication::font());
                canvas->setDataContext(clip);
                canvas->setTrackColorIndex(context->m_appModel->tracks().last()->colorIndex());
                window.hide();
                nativeWindow->show();
                QVERIFY(QTest::qWaitForWindowExposed(nativeWindow.get()));
                nativeWindow->requestActivate();
            }
            QVERIFY(canvas->accessibleLabel().contains(clip->name()));
            const auto surfaceType = QStringLiteral("QQuickWindow");
            if (!profilePath.isEmpty()) {
                recordEditorFrameProfile(*canvas, profilePath, clipLength,
                                         {{"notes", noteCount}, {"surface", surfaceType}});
            }
            if (!pitchProfilePath.isEmpty()) {
                Automation::CurveDraftDto contour;
                for (int tick = 0; tick < clipLength; tick += contour.step) {
                    const auto phase = 2 * std::numbers::pi * tick / 1440.0;
                    contour.values.append(qRound(6000 + 420 * std::sin(phase) +
                                                 36 * std::sin(13 * phase)));
                }
                Automation::CurveDraftDto guide;
                guide.type = Automation::CurveDraftDto::Type::Anchor;
                for (int tick = 0; tick < clipLength; tick += 240)
                    guide.nodes.append({tick, contour.values.at(tick / contour.step) + 50,
                                        AnchorNode::Hermite});
                const auto denseId = Automation::ClipId(clip->id());
                QVERIFY(runtime.parameters().replaceParameter(commandContext(), denseId,
                                                              ParamInfo::Pitch, Param::Original,
                                                              {contour}));
                QVERIFY(runtime.parameters().replaceParameter(commandContext(), denseId,
                                                              ParamInfo::Pitch, Param::Edited,
                                                              {guide}));
                canvas->setEditMode(ClipEditorGlobal::DrawPitch);
                recordEditorFrameProfile(*canvas, pitchProfilePath, clipLength,
                                         {{"notes", noteCount}, {"surface", surfaceType},
                                          {"pitchSamples", contour.values.size()},
                                          {"anchorNodes", guide.nodes.size()}});
            }
        }
        return;
    }

    QVERIFY(window.setEditorPanelVisibility(true, false));
    const auto laneActions = {"actionTimeLane", "actionTempoLane", "actionTimeSignatureLane"};
    for (const auto *name : laneActions) {
        auto *action = window.findChild<QAction *>(name);
        QVERIFY(action);
        if (action->isChecked())
            action->trigger();
        QVERIFY(!action->isChecked());
    }
    auto *trackCanvas = trackEditor->canvas();
    auto *trackSurface = trackCanvas->window();
    QVERIFY(trackCanvas && trackSurface && trackEditor->panelVisible());
    const auto takeTracks = [&](const QString &title) {
        QSignalSpy submitted(trackCanvas, &EditorCanvasItem::frameSubmitted);
        trackCanvas->requestFrame();
        QTRY_VERIFY(!submitted.isEmpty());
        gallery.addQuickFrame(captureQuickViewport(*trackSurface, *trackEditor->quickContent()),
                              Module::Tracks, title);
    };
    takeTracks(QStringLiteral("Track arrangement"));
    {
        auto *canvas = trackEditor->canvas();
        QVERIFY(canvas);
        openClipTitle(*canvas, *audioClip);
        if (QTest::currentTestFailed())
            return;
        auto *field = canvas->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
        QTRY_VERIFY(field && field->isVisible());
        QCOMPARE(field->property("text").toString(), audioClip->name());
        takeTracks(QStringLiteral("Rename a clip in place"));
        QTest::keyClick(trackSurface, Qt::Key_Escape);
        QTRY_VERIFY(!field->isVisible());
    }
    // The rename gesture can select the audio clip. Reopen the singing clip with no selection.
    QVERIFY(runtime.windowId());
    const Automation::GuiDocumentCommandContext workspaceContext{
        .documentId = runtime.documentVersion().documentId,
        .windowId = *runtime.windowId(),
    };
    auto &editorState = runtime.facade();
    QVERIFY(editorState.clearTrackPanelSelection(workspaceContext, true, true, false));
    QVERIFY(editorState.setSelectedNotes(workspaceContext, clipId, {}));

    auto *projectTitle = window.titleBar()->titleComboBox();
    QVERIFY(projectTitle && projectTitle->popupWindow());
    projectTitle->showPopup();
    auto *projectPopup = projectTitle->popupWindow();
    QVERIFY(QTest::qWaitForWindowExposed(projectPopup));
    gallery.addQuickFrame(projectPopup->grabWindow(), Module::Workspace,
                          QStringLiteral("Project switcher"));
    projectTitle->hidePopup();
    for (const auto *name : laneActions) {
        auto *action = window.findChild<QAction *>(name);
        QVERIFY(action);
        if (!action->isChecked())
            action->trigger();
    }
    auto *trackTimeLane = trackEditor->findChild<InfoLaneItem *>(QStringLiteral("timeAxisLaneView"));
    QTRY_VERIFY(trackTimeLane && trackTimeLane->isVisible());
    takeTracks(QStringLiteral("Time, tempo and time signature lanes"));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
    QCOMPARE(appStatus->selectedTrackIndex.get(), -1);
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QTRY_VERIFY(editor->hasActiveSingingClip());
    QVERIFY(editor->setRegionVisibility(true, true));
    QVERIFY(editor->setParameterForeground(ParamInfo::Breathiness));
    QVERIFY(editor->setParameterBackground(ParamInfo::Tension));
    auto *pianoCanvas = editor->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoCanvas);
    auto *pianoTimeItem = editor->findChild<InfoLaneItem *>(QStringLiteral("pianoRollTimeLane"));
    QTRY_VERIFY(pianoTimeItem && pianoTimeItem->isVisible());
    QTRY_VERIFY(pianoCanvas && pianoCanvas->isVisible());
    const auto takeQuickItem = [&](QQuickItem &item, Module module, const QString &caption) {
        auto *surface = item.window();
        QVERIFY(surface && surface->isVisible() && item.isVisible());
        gallery.addQuickFrame(captureQuickViewport(*surface, item), module, caption);
    };
    const auto takeEditor = [&](Module module, const QString &caption) {
        auto *item = bottom->quickContent();
        QVERIFY(item);
        takeQuickItem(*item, module, caption);
    };
    const auto framePitchCurves = [&] {
        // Settle panel resizing before centering. Otherwise a small desktop can
        // leave the upper pitch anchors outside the resized piano viewport.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QTest::qWait(100);
        if (!window.centerPianoRollAt(1440, 61.5) || !editor->setPitchViewport(61.5, 1.0))
            return false;
        const auto span = pianoCanvas->topKeyIndex() - pianoCanvas->bottomKeyIndex();
        if (span < 8.0 && !editor->setPitchViewport(61.5, std::max(0.1, span / 8.0)))
            return false;
        qInfo() << "Gallery pitch viewport:" << pianoCanvas->bottomKeyIndex()
                << pianoCanvas->topKeyIndex();
        return pianoCanvas->bottomKeyIndex() <= 58.5 && pianoCanvas->topKeyIndex() >= 64.5;
    };
    QVERIFY(framePitchCurves());
    gallery.take(window, Module::Workspace, QStringLiteral("Editing workspace"),
                 Gallery::Capture::WindowsVisibleFrame);
    captureApplicationMenus(gallery, window);
    auto *timecode = window.findChild<TimeComboBox *>(QStringLiteral("elTime"));
    QVERIFY(timecode);
    QSignalSpy timecodeOpened(timecode, &TimeComboBox::popupAboutToShow);
    {
        auto *readout = TransportInput::readout(timecode);
        QVERIFY(readout && readout->isVisible());
        QCOMPARE(readout->window(), &window);
        auto *popup = timecode->findChild<TimePopupWidget *>();
        QVERIFY(popup);
        const auto readoutGlobal = readout->mapToGlobal(readout->boundingRect().center()).toPoint();
        const auto savedCursor = QCursor::pos();
        const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(savedCursor); });
        // The popup's native hide handler checks the current cursor against the readout.
        window.raise();
        window.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
        TestSupport::hoverWindowAtGlobal(window, readoutGlobal);
        QTRY_VERIFY(readout->contains(readout->mapFromGlobal(QCursor::pos())));
        const auto position = playbackController->position();
        playbackController->setPosition(1200);
        TransportInput::click(timecode, Qt::LeftButton);
        QTRY_VERIFY(popup->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(popup));
        QTRY_COMPARE(QGuiApplication::focusWindow(), popup);
        gallery.addQuickFrame(popup->grabWindow(), Module::Workspace,
                              QStringLiteral("Timecode popup"));
        TransportInput::click(timecode, Qt::LeftButton);
        QTRY_VERIFY(!popup->isVisible() && !popup->isExposed());
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
        playbackController->setPosition(position);
    }
    QVERIFY(window.setEditorPanelVisibility(false, true));
    QVERIFY(framePitchCurves());
    auto *parameters = editor->findChild<ParamEditorView *>();
    QVERIFY(parameters);
    auto *parametersView = parameters->graphicsView();
    auto *parameterCanvas = parametersView->canvasItem();
    QVERIFY(parameterCanvas);
    auto *parameterPrompt = ParameterInputs::find(parameterCanvas, "speakerMixEmptyState");
    QVERIFY(parameterPrompt);
    QTRY_VERIFY(!parameterPrompt->isVisible());
    parametersView->setForegroundBaseCurveVisible(true);
    parametersView->setBackgroundBaseCurveVisible(true);
    // Representative tools for Final, Draw and Anchor display styles. Other
    // tools share those static appearances and do not need duplicate pictures.
    const std::pair<EditorViewGlobal::PianoRollEditMode, const char *> pianoStyles[] = {
        {EditorViewGlobal::Select,          "Piano roll - notes"},
        {EditorViewGlobal::DrawPitch,       "Pitch - draw"      },
        {EditorViewGlobal::EditPitchAnchor, "Pitch - anchor"    },
    };
    for (const auto &[mode, caption] : pianoStyles) {
        QVERIFY(editor->setEditMode(mode));
        QVERIFY(editor->setParameterEditMode(mode == EditorViewGlobal::EditPitchAnchor
                                                 ? EditorViewGlobal::ParameterEditMode::Anchor
                                                 : EditorViewGlobal::ParameterEditMode::Draw));
        QCOMPARE(editor->viewState().editMode, mode);
        verifyGeneratedParameters();
        if (QTest::currentTestFailed())
            return;
        takeEditor(Module::Notes, QString::fromLatin1(caption));
    }
    auto *toolbar = editor->toolbarView();
    QVERIFY(toolbar);
    QImage toolTipImage;
    exerciseNoteToolTip(*toolbar, *pianoCanvas, window, &toolTipImage);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(timecodeOpened.size(), 1);
    // Shape and Scale share the range/shoulder/percentage overlay. Show one
    // alongside pitch modulation instead of duplicating every armed tool.
    QVERIFY(editor->setEditMode(EditorViewGlobal::ModulatePitch));
    QVERIFY(editor->setParameterEditMode(EditorViewGlobal::ParameterEditMode::Scale));
    const auto selectTransformRange = [](QQuickItem &viewport, QPoint start, QPoint end) {
        QVERIFY(viewport.contains(start) && viewport.contains(end));
        auto *surface = viewport.window();
        QVERIFY(surface && surface->isVisible());
        const auto before = captureQuickViewport(*surface, viewport);
        QVERIFY(!before.isNull());
        const auto first = viewport.mapToScene(start).toPoint();
        const auto last = viewport.mapToScene(end).toPoint();
        QTest::mousePress(surface, Qt::LeftButton, {}, first);
        QMouseEvent move(QEvent::MouseMove, QPointF(last), viewport.mapToGlobal(end),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(surface, &move);
        QTest::mouseRelease(surface, Qt::LeftButton, {}, last);
        const auto transformed = [&] {
            const auto frame = captureQuickViewport(*surface, viewport);
            return !frame.isNull() && before != frame;
        };
        QTRY_VERIFY(transformed());
    };
    selectTransformRange(*pianoCanvas, pianoPoint(*pianoCanvas, 480, 60),
                         pianoPoint(*pianoCanvas, 1080, 60));
    if (QTest::currentTestFailed())
        return;
    const auto *layer = parametersView->foregroundLayer();
    QVERIFY(layer);
    const auto parameterPoint = [&](int tick) {
        const auto visible = parametersView->visibleRect();
        const auto ratio = (tick - parametersView->startTick()) /
                           (parametersView->endTick() - parametersView->startTick());
        return QPointF(ratio * visible.width(), layer->sceneYForValue(-40000) - visible.top())
            .toPoint();
    };
    selectTransformRange(*parameterCanvas, parameterPoint(480),
                         parameterPoint(1080));
    if (QTest::currentTestFailed())
        return;
    takeEditor(Module::Notes, QStringLiteral("Pitch and parameter transform ranges"));
    QVERIFY(editor->setEditMode(EditorViewGlobal::Select));
    {
        const auto *note = *singingClip->notes().begin();
        const auto point = pianoPoint(*pianoCanvas, note->localStart() + note->length() / 2.0,
                                      note->keyIndex());
        QVERIFY(pianoCanvas->contains(point));
        auto *surface = pianoCanvas->window();
        QVERIFY(surface && pianoCanvas->isVisible());
        QContextMenuEvent event(QContextMenuEvent::Mouse,
                                pianoCanvas->mapToScene(point).toPoint(),
                                pianoCanvas->mapToGlobal(point).toPoint());
        QApplication::sendEvent(surface, &event);
        const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        auto *language = TestSupport::editorContextAction(
            *menu, PianoRollContextMenuController::tr("Language"));
        QVERIFY(language && language->isEnabled());
        const auto closeSubmenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        auto *rootWindow = menu->window();
        QTest::mouseMove(rootWindow, TestSupport::quickCenter(language));
        QTRY_VERIFY(language->property("highlighted").toBool());
        QTest::keyClick(rootWindow, Qt::Key_Right);
        QQuickItem *submenu = nullptr;
        QTRY_VERIFY((submenu = TestSupport::editorContextMenu(rootWindow)));
        QVERIFY(QTest::qWaitForWindowExposed(submenu->window()));
        gallery.addQuickFrame(submenu->window()->grabWindow(), Module::Notes,
                              QStringLiteral("Note language menu"));
    }
    QVERIFY(editor->setParameterEditMode(EditorViewGlobal::ParameterEditMode::Anchor));
    QVERIFY(editorState.setActiveClip(workspaceContext, Automation::ClipId(audioClip->id())));
    auto *audioCanvas = editor->findChild<AudioCanvasItem *>();
    QTRY_VERIFY(audioCanvas && audioCanvas->isVisible());
    takeEditor(Module::Audio, QStringLiteral("Audio waveform"));
    QVERIFY(editorState.setActiveClip(workspaceContext, clipId));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    takeEditor(Module::Mixing, QStringLiteral("Mix console"));

    emit bottom->detachRequested();
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    const auto workArea = detached->screen()->availableGeometry().adjusted(8, 8, -8, -8);
    detached->resize(QSize(1280, detached->height()).boundedTo(workArea.size()));
    detached->setFramePosition(detached->framePosition() + workArea.center()
                               - detached->frameGeometry().center());
    gallery.take(*detached, Module::Mixing, QStringLiteral("Detached mix console"));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QVERIFY(framePitchCurves());
    gallery.take(*detached, Module::Notes, QStringLiteral("Detached piano roll and parameters"));
    exerciseNoteToolTip(*toolbar, *pianoCanvas, *detached);
    if (QTest::currentTestFailed())
        return;
    detached->close();
    QVERIFY(!detached->isVisible());
    QVERIFY(window.setEditorPanelVisibility(true, true));
    exerciseNoteToolTip(*toolbar, *pianoCanvas, window);
    if (QTest::currentTestFailed())
        return;

    auto *controls = &window;
    LogWindow log(controls);
    gallery.show(log, Module::Diagnostics, QStringLiteral("Log viewer"));
    {
        window.openAppOptions(AppOptionsGlobal::General);
        auto *dialog = qobject_cast<Dialog *>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        const auto dismiss = qScopeGuard([&] { dialog->reject(); });
        auto *panel = dialog->findChild<AppOptionsDialog *>();
        QVERIFY(panel && !panel->pageNames().isEmpty());
        for (int page = 0; page < panel->pageNames().size(); ++page) {
            panel->setCurrentPage(page);
            gallery.take(*dialog, Module::Settings, panel->pageNames().at(page));
            if (page == AppOptionsGlobal::Midi - 1) {
                auto *keyboard = TestSupport::settingsItem(panel->rootObject(), QStringLiteral("midiPreviewKeyboard"));
                QVERIFY(keyboard);
                QVERIFY(QMetaObject::invokeMethod(panel->rootObject(), "revealControl", Q_ARG(QQuickItem *, keyboard)));
                const auto frame = panel->grabFramebuffer();
                const auto dpr = frame.devicePixelRatio();
                const auto bounds = keyboard->mapRectToScene(keyboard->boundingRect());
                const QRect pixels((bounds.topLeft() * dpr).toPoint(), (bounds.size() * dpr).toSize());
                QVERIFY(frame.rect().contains(pixels));
                gallery.addQuickFrame(frame.copy(pixels), Module::Settings, QStringLiteral("MIDI preview keyboard"));
            }
        }
        panel->selectOption(AppOptionsGlobal::Automation);
        auto *toolset = TestSupport::settingsItem(panel->rootObject(), QStringLiteral("automationOpenToolsetButton"));
        QVERIFY(toolset && toolset->isEnabled());
        TestSupport::clickSetting(*panel, toolset);
        auto *back = TestSupport::settingsItem(panel->rootObject(), QStringLiteral("automationCloseToolsetButton"));
        QTRY_VERIFY(back && back->isVisible() && back->isEnabled());
        gallery.take(*dialog, Module::Settings, QStringLiteral("Automation custom toolset"));
    }

    const auto show = [&](QWidget &&dialog, const Module module, const QString &title) {
        gallery.show(dialog, module, title);
    };
    show(AboutDialog(controls), Module::Workspace, QStringLiteral("About"));
    capturePackages(controls);
    if (QTest::currentTestFailed())
        return;
    show(Audio::Internal::AudioExportDialog(controls), Module::Audio,
         QStringLiteral("Export audio - simple"));
    show(Audio::Internal::AudioExportDialog(Audio::Internal::AudioExportDialog::Variant::Advanced,
                                            controls),
         Module::Audio, QStringLiteral("Export audio - advanced"));
    Audio::AudioExporter exporter(nullptr);
    Audio::Internal::AudioExportProgressDialog exportProgress(&exporter, controls);
    emit exporter.progressChanged(0.45, -1);
    gallery.show(exportProgress, Module::Audio, QStringLiteral("Export audio - progress"));
    exportProgress.showSuccess({QStringLiteral("project.wav")});
    gallery.show(exportProgress, Module::Audio, QStringLiteral("Export audio - completed"));
    Audio::Internal::AudioExportProgressDialog failedExport(&exporter, controls);
    failedExport.showFailure(Audio::AudioExporter::tr("Cannot open file for writing: %1")
                                 .arg(QStringLiteral("Duet.wav")));
    gallery.show(failedExport, Module::Audio, QStringLiteral("Export audio - failed"));

    const QList<MidiImportTrackInfo> midiTracks{
        {.name = "Lead",
         .rangeText = QStringLiteral("C4 - E4"),
         .noteCount = 3,
         .lyrics = {"la", "la", "la"},
         .selectedByDefault = true}
    };
    ProjectImportConfigDialog projectImport(controls);
    projectImport.setPage(new MidiConfigPage(midiTracks));
    gallery.show(projectImport, Module::Audio, QStringLiteral("Project import - MIDI options"));
    show(MidiConverterDialog(midiTracks, controls), Module::Audio, QStringLiteral("MIDI converter"));
    show(MidiBatchImportDialog("UTF-8", controls), Module::Audio,
         QStringLiteral("Batch MIDI import"));
    show(ExtractPitchParamDialog({audioClip}), Module::Audio,
         QStringLiteral("Extract pitch - source selection"));
    ResourceCheckDialog resources({}, {audioClip->id()}, controls);
    resources.resize(1100, 600);
    gallery.show(resources, Module::Packages, QStringLiteral("Audio resource check"));

    captureMarkerEditors(gallery, window);
    show(QuantizeDialog(controls), Module::Notes, QStringLiteral("Quantize notes"));
    {
        SearchDialog search(singingClip, controls);
        auto *host = search.findChild<QQuickWidget *>(QStringLiteral("lyricSearch"));
        QVERIFY(host && host->rootObject());
        auto *query = host->rootObject()->findChild<QQuickItem *>(QStringLiteral("searchQuery"));
        QVERIFY(query && query->setProperty("text", TestSupport::fixtureLyric()));
        QTRY_VERIFY(!search.matches().isEmpty());
        gallery.show(search, Module::Lyrics, QStringLiteral("Search lyrics"));
    }
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    QVERIFY(!notes.isEmpty());
    show(PhonemeEditorDialog(notes.first(), controls), Module::Lyrics,
         QStringLiteral("Edit phonemes"));
    {
        LyricDialog lyrics(singingClip, notes, singingClip->singerIdentifier(),
                           std::make_shared<FillLyric::LyricLanguageContext>(
                               QStringList{TestSupport::fixtureLanguage()},
                               TestSupport::fixtureLanguage(), QString()),
                           controls);
        lyrics.show();
        lyrics.activateWindow();
        auto *base = lyrics.findChild<FillLyric::LyricBaseWidget *>();
        QVERIFY(base);
        base->setLyricText(QStringLiteral("la la la"));
        lyrics.resize(960, 640);
        gallery.take(lyrics, Module::Lyrics, QStringLiteral("Fill lyrics"));
        auto *toggle = LyricInput::item(base, QStringLiteral("lyricTogglePreview"));
        QVERIFY(toggle);
        LyricInput::click(base, toggle);
        lyrics.resize(960, 640);
        gallery.take(lyrics, Module::Lyrics, QStringLiteral("Fill lyrics - preview"));
        auto *tabs = lyrics.findChild<SegmentedTabBar *>(QStringLiteral("lyricTabs"));
        auto *pages = lyrics.findChild<QStackedWidget *>(QStringLiteral("lyricPages"));
        QVERIFY(pages);
        QVERIFY(tabs && tabs->count() > 1);
        for (int i = 1; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QTRY_COMPARE(pages->currentIndex(), i);
            lyrics.resize(960, 640);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            if (auto *test = pages->currentWidget()->findChild<FillLyric::RuleTestTab *>()) {
                auto *input = LyricInput::item(test, QStringLiteral("testInputEdit"));
                auto *run = LyricInput::item(test, QStringLiteral("runLyricRuleTest"));
                QVERIFY(input && run);
                input->setProperty("text", QStringLiteral("la la la"));
                LyricInput::click(test, run);
                QTRY_VERIFY(!test->splitOutput().isEmpty());
            }
            gallery.take(lyrics, Module::Lyrics,
                         QStringLiteral("Fill lyrics - %1").arg(tabs->tabText(i)));
        }
    }
    SingerInfo singer({QStringLiteral("mix-test"), QStringLiteral("gallery"), QVersionNumber(1, 0)},
                      QStringLiteral("Demo voice"),
                      {SpeakerInfo(QStringLiteral("bright"), QStringLiteral("Bright")),
                       SpeakerInfo(QStringLiteral("warm"), QStringLiteral("Warm"))});
    SingerCapabilitySummary capability;
    capability.acousticParameters =
        QStringList{QStringLiteral("breathiness"), QStringLiteral("tension")};
    singer.setCapability(capability);
    // Use the same two-speaker data as the dynamic-mix interaction tests rather
    // than capturing an unavailable-state placeholder under an editor caption.
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    SpeakerMixModel::SpeakerMixData mix;
    mix.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
    mix.sources = {{bright}, {warm}};
    mix.fixedWeights = {0.5};
    QVERIFY(runtime.parameters().applyClipSpeakerMix(
        commandContext(), Automation::ClipId(singingClip->id()), singer, bright, mix));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QVERIFY(window.setEditorPanelVisibility(false, true));
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(!paramUtils->isSupportedBySinger(ParamInfo::MouthOpening, singingClip->singerInfo()));
    QVERIFY(editor->setParameterForeground(ParamInfo::MouthOpening));
    QTRY_VERIFY(parameterPrompt->isVisible());
    auto *parameterPane = parameters->quickContent();
    takeQuickItem(*parameterPane, Module::Notes, QStringLiteral("Unsupported parameter"));
    QVERIFY(editor->setParameterForeground(ParamInfo::SpeakerMix));
    QTRY_VERIFY(parameterPrompt->isVisible());
    takeQuickItem(*parameterPane, Module::Mixing,
                  QStringLiteral("Enable dynamic speaker mix"));
    auto *enableDynamicMix =
        ParameterInputs::find(parameterPrompt, "parameterEmptyStateAction");
    QVERIFY(enableDynamicMix && enableDynamicMix->isVisible() && enableDynamicMix->isEnabled());
    auto *mixSurface = enableDynamicMix->window();
    QVERIFY(mixSurface && mixSurface->isVisible());
    mixSurface->requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), mixSurface);
    QTest::mouseClick(mixSurface, Qt::LeftButton, {}, TestSupport::quickCenter(enableDynamicMix));
    QTRY_VERIFY(!parameterPrompt->isVisible());
    QCOMPARE(singingClip->speakerMixData().mode, SpeakerMixModel::SingerSourceMode::DynamicMix);
    mix = singingClip->speakerMixData();
    mix.dynamicKeyframes = {
        {0,   {0.5} },
        {480, {0.25}},
        {960, {0.75}}
    };
    QVERIFY(
        runtime.parameters().applyClipSpeakerMix(commandContext(), clipId, singer, bright, mix));
    takeQuickItem(*parameterPane, Module::Mixing, QStringLiteral("Dynamic speaker mix"));
    show(SpeakerMixDialog(singer, {}, controls), Module::Mixing, QStringLiteral("Speaker mix"));

    MessageDialog cleanup(QStringLiteral("Clean Up Cache"),
                          QStringLiteral("This will delete 3 cache files not used by the current "
                                         "project. Files used by undo history and current playback "
                                         "will be kept."),
                          controls);
    cleanup.addButton(QStringLiteral("Cancel"), 0, QDialogButtonBox::RejectRole);
    cleanup.addAccentButton(QStringLiteral("Clean Up"), 1, QDialogButtonBox::AcceptRole);
    gallery.show(cleanup, Module::Settings, QStringLiteral("Clean up cache confirmation"));
    TaskDialog task(nullptr, true, true, controls);
    task.setTitle(QStringLiteral("Processing project"));
    task.setMessage(QStringLiteral("Preparing audio resources"));
    task.setProgressRange(0, 100);
    task.setProgressValue(45);
    gallery.show(task, Module::Diagnostics, QStringLiteral("Task progress"));
    show(RestartDialog(QStringLiteral("Restart the editor to apply the settings."), true, controls),
         Module::Settings, QStringLiteral("Restart prompt"));
    gallery.addQuickFrame(toolTipImage, Module::Notes, QStringLiteral("Draw note tooltip"));
    gallery.writeSheet();
} catch (const std::exception &error) {

    QFAIL(error.what());
}
