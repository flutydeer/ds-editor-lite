#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/GuiAppFixture.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/MainWindow.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"

#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/QuickItems.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/Voice/LanguageInfo.h>
#include <lite/ProjectModel/Voice/SpeakerInfo.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QAbstractScrollArea>
#include <QAbstractButton>
#include <QCloseEvent>
#include <QDir>
#include <QEnterEvent>
#include <QEvent>
#include <QLineEdit>
#include <QPixmap>
#include <QPointer>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSignalSpy>
#include <QtTest/QTest>
#include <cmath>

namespace {
    namespace Bar = TestSupport::ClipBar;
    void settleToolbar() {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCoreApplication::processEvents();
    }

    template <class Surface>
    bool saveToolbarEvidence(Surface &widget, const QString &stage) {
        const auto directory = qEnvironmentVariable("LITE_TOOLBAR_SCREENSHOT_DIR");
        if (directory.isEmpty())
            return true;
        const QDir output(directory);
        if (!output.mkpath(QStringLiteral(".")))
            return false;
        const auto filename = QStringLiteral("clip-toolbar-%1-%2.png")
                                  .arg(QString::fromLatin1(QTest::currentDataTag()), stage);
        if constexpr (std::is_base_of_v<QQuickWindow, Surface>)
            return widget.grabWindow().save(output.filePath(filename), "PNG");
        else
            return widget.grab().save(output.filePath(filename), "PNG");
    }

    auto toolbarDocument(const QString &audioPath = {}) {
        auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
        Automation::TrackDraftDto track;
        // The clip controls offer the languages the singer can actually convert,
        // so a resolved singer keeps the language control applicable.
        track.singerInfo = SingerInfo(
            {QStringLiteral("fixture"), QStringLiteral("fixture-package"), QVersionNumber(1, 0)},
            QStringLiteral("Fixture"),
            {SpeakerInfo(QStringLiteral("clear"), QStringLiteral("Clear"))},
            {LanguageInfo(QStringLiteral("cmn"), QStringLiteral("Chinese"), QStringLiteral("g2p"))},
            QStringLiteral("cmn"));
        track.singerInfo.setResolutionState(ResolutionState::Resolved);
        for (const auto &name : {QStringLiteral("First clip"), QStringLiteral("Second clip")}) {
            Automation::ClipDraftDto clip;
            clip.properties.name = name;
            clip.properties.length = 1920;
            clip.properties.clipLen = 1920;
            if (!audioPath.isEmpty() && name == QStringLiteral("Second clip")) {
                clip.type = Automation::ClipDraftDto::Type::Audio;
                clip.audioPath = audioPath;
            }
            track.clips.append(clip);
        }
        document.tracks = {track};
        return document;
    }

    Clip *namedClip(AppModel &model, const QString &name) {
        for (auto *clip : model.tracks().first()->clips()) {
            if (clip->name() == name)
                return clip;
        }
        return nullptr;
    }

    int nameOverflowWidth(ClipEditorToolBarView &toolbar, QQuickItem &label) {
        const int narrow = qMax(toolbar.minimumWidth(), toolbar.minimumSizeHint().width());
        for (int width = toolbar.width(); width >= narrow; width -= 4) {
            toolbar.resize(width, toolbar.height());
            settleToolbar();
            if (label.property("overflow").toBool())
                return toolbar.width();
        }
        return -1;
    }

    bool savePopupEvidence(QQuickItem *anchor, const QString &stage) {
        const auto path = qEnvironmentVariable("LITE_TOOLBAR_SCREENSHOT_DIR");
        if (path.isEmpty())
            return true;
        auto *popupContent = anchor->property("popupContent").value<QQuickItem *>();
        if (!popupContent || !popupContent->window())
            return false;
        const auto name = QStringLiteral("clip-toolbar-%1-%2.png")
                              .arg(QString::fromLatin1(QTest::currentDataTag()), stage);
        return popupContent->window()->grabWindow().save(QDir(path).filePath(name));
    }

    const QStringList priorityOrder{QStringLiteral("cbClipSinger"),
                                    QStringLiteral("leClipName"),
                                    QStringLiteral("btnPitchModulation"),
                                    QStringLiteral("btnPitchTrace"),
                                    QStringLiteral("btnPitchEraser"),
                                    QStringLiteral("btnPitchPencil"),
                                    QStringLiteral("btnPitchAnchor"),
                                    QStringLiteral("btnNoteSplit"),
                                    QStringLiteral("btnNoteEraser"),
                                    QStringLiteral("btnNotePencil"),
                                    QStringLiteral("btnBeam"),
                                    QStringLiteral("btnArrow"),
                                    QStringLiteral("btnAutoPageTurn"),
                                    QStringLiteral("cbPianoRollQuantize")};

    int toolbarGroup(const QString &name) {
        if (name == QStringLiteral("leClipName") || name == QStringLiteral("cbClipSinger"))
            return 0;
        if (name == QStringLiteral("cbPianoRollQuantize"))
            return 2;
        if (name == QStringLiteral("btnAutoPageTurn"))
            return 3;
        return 1;
    }

    void verifyGroupAnchors(ClipEditorToolBarView &toolbar, const QList<QQuickItem *> &items) {
        for (int group = 0; group < 4; ++group) {
            auto *more = Bar::more(toolbar, group);
            QVERIFY(more);
            auto *popupContent = more->property("popupContent").value<QQuickItem *>();
            QVERIFY(popupContent);
            bool hasOverflow = false;
            qreal lastInlineRight = -1;
            for (auto *item : items) {
                if (toolbarGroup(item->objectName()) != group ||
                    !item->property("placement").toMap().value("applicable").toBool())
                    continue;
                if (item->property("overflow").toBool()) {
                    hasOverflow = true;
                    QVERIFY(popupContent->isAncestorOf(item));
                } else {
                    QVERIFY(item->isVisible());
                    lastInlineRight = qMax(lastInlineRight, item->x() + item->width());
                    QVERIFY(toolbar.quickContent()->boundingRect().contains(
                        item->mapRectToItem(toolbar.quickContent(), item->boundingRect())));
                }
            }
            QCOMPARE(more->isVisible(), hasOverflow);
            if (hasOverflow && lastInlineRight >= 0)
                QCOMPARE(more->x() - lastInlineRight, 1.);
        }
    }
}

void ApplicationGuiTests::clipToolbarHintsFollowTheHoveredTool() {
    const auto cursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(cursor); });
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), toolbarDocument()));
    auto *clip = namedClip(*context->m_appModel, QStringLiteral("First clip"));
    QVERIFY(clip);

    QWidget window;
    ClipEditorToolBarView toolbar(&window);
    toolbar.setDataContext(clip);
    constexpr QPoint toolbarOffset(40, 58);
    // Keep the tools inline even on a small virtual desktop at a high scale factor.
    window.setMinimumWidth(toolbar.sizeHint().width() + 2 * toolbarOffset.x());
    TestSupport::placeWindowOnScreen(window, {1000, 160});
    toolbar.setGeometry(toolbarOffset.x(), toolbarOffset.y(), window.width() - 2 * toolbarOffset.x(),
                        toolbar.height());
    window.show();
    window.activateWindow();
    QTRY_VERIFY(window.isActiveWindow());

    auto *pencil = Bar::control(toolbar, QStringLiteral("btnNotePencil"));
    auto *eraser = Bar::control(toolbar, QStringLiteral("btnNoteEraser"));
    QVERIFY(pencil && eraser);
    const auto local = pencil->mapToScene(pencil->boundingRect().center()).toPoint();
    const auto windowPosition = toolbar.mapTo(&window, local);
    const auto away = QPoint(windowPosition.x(), 4);
    // Keep the input region on screen even if the widened fixture extends past its edges.
    const auto screenArea = window.screen()->availableGeometry();
    const auto shift = screenArea.center().x() - window.mapToGlobal(windowPosition).x();
    window.move(window.x() + shift, window.y());
    QVERIFY(screenArea.contains(window.mapToGlobal(away)));
    const auto hoverTool = [&](QQuickItem *tool) {
        QCOMPARE(tool->window(), toolbar.quickWindow());
        QVERIFY(tool->isVisible() && tool->isEnabled());
        const auto center = tool->boundingRect().center();
        const auto position = tool->mapToScene(center).toPoint();
        QVERIFY(toolbar.rect().contains(position));
        const auto global = toolbar.mapToGlobal(position);
        QCOMPARE(tool->mapToGlobal(center).toPoint(), global);
        QVERIFY(window.screen()->availableGeometry().contains(global));
        TestSupport::hoverWidget(toolbar, position);
    };
    TestSupport::hoverWidget(window, away);
    hoverTool(eraser);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(toolbar.toolTip(), eraser->property("spec").toMap().value("title").toString());
    hoverTool(pencil);
    if (QTest::currentTestFailed())
        return;
    ToolTip *tip = nullptr;
    QTRY_VERIFY((tip = toolbar.findChild<ToolTip *>()) && tip->isExposed());
    const auto spec = pencil->property("spec").toMap();
    QCOMPARE(tip->title(), spec.value("title").toString());
    QCOMPARE(tip->shortcutKey(), spec.value("key").toString());
    QCOMPARE(tip->transientParent(), window.windowHandle());
    QCOMPARE(tip->screen(), window.screen());
    QVERIFY(!tip->message().isEmpty());
    QVERIFY(!tip->grabWindow().isNull());
    TestSupport::hoverWidget(window, away);
    QTRY_VERIFY(!toolbar.findChild<ToolTip *>() || !toolbar.findChild<ToolTip *>()->isVisible());

    struct PointerEntry final : QObject {
        QPointF local;
        QPointF scene;
        int moves = 0;
        bool entered = false;

        bool eventFilter(QObject *, QEvent *event) override {
            if (event->type() == QEvent::Enter) {
                const auto &entry = *static_cast<QEnterEvent *>(event);
                entered = true;
                local = entry.position();
                scene = entry.scenePosition();
            } else if (event->type() == QEvent::MouseMove || event->type() == QEvent::HoverMove) {
                ++moves;
            }
            return false;
        }
    } entry;
    QVERIFY(!toolbar.rect().contains(windowPosition));
    toolbar.hide();
    QVERIFY(!window.childAt(windowPosition));
    TestSupport::hoverWidget(window, windowPosition);
    const auto global = window.mapToGlobal(windowPosition);
    QCOMPARE(QCursor::pos(), global);
    toolbar.installEventFilter(&entry);
    // Showing the child under the stationary pointer delivers a QWidget enter without a move.
    toolbar.show();
    QVERIFY(entry.entered);
    QCOMPARE(entry.local.toPoint(), local);
    QCOMPARE(entry.scene.toPoint(), windowPosition);
    const auto visibleTip = [&]() -> ToolTip * {
        for (auto *candidate : toolbar.findChildren<ToolTip *>())
            if (candidate->isExposed())
                return candidate;
        return nullptr;
    };
    const bool exposed = QTest::qWaitFor([&] { return (tip = visibleTip()) != nullptr; });
    QCOMPARE(entry.moves, 0);
    QVERIFY(exposed);
    QCOMPARE(tip->title(), spec.value("title").toString());
    QCOMPARE(tip->transientParent(), window.windowHandle());
    QCOMPARE(tip->screen(), window.screen());
    QVERIFY(!tip->grabWindow().isNull());
}

void ApplicationGuiTests::clipToolsKeepTheirShapeAtFractionalPositions() {
    QVERIFY(context->m_coreRuntime->documents().commitNewDocument(commandContext(),
                                                                  toolbarDocument()));
    QQuickWindow window;
    window.resize(1100, 80);
    QQuickItem slot(window.contentItem());
    slot.setSize({1050, 28});
    ClipEditorToolBarView toolbar;
    toolbar.setDataContext(namedClip(*context->m_appModel, QStringLiteral("First clip")));
    toolbar.attachQuickPresentation(&slot);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    settleToolbar();
    const qreal dpr = window.effectiveDevicePixelRatio();
    const auto onPixel = [dpr](qreal coordinate) {
        return std::abs(coordinate * dpr - qRound(coordinate * dpr)) < 0.001;
    };
    QHash<QString, QImage> reference;
    for (const auto shift : {0.0, 0.5, 1.5}) {
        slot.setPosition(QPointF(12 + shift, 12 + shift) / dpr);
        const QImage frame = window.grabWindow();
        QVERIFY(!frame.isNull());
        QVERIFY(saveToolbarEvidence(window, QStringLiteral("icon-phase-%1").arg(shift)));
        for (const auto &name : {QStringLiteral("btnArrow"), QStringLiteral("btnNoteSplit")}) {
            auto *button = Bar::control(toolbar, name);
            QVERIFY(button && button->isVisible());
            if (name == QStringLiteral("btnNoteSplit")) {
                // A square button fills the whole last column before the group separator.
                const auto bounds = button->mapRectToScene(button->boundingRect());
                const int right = qRound(bounds.right() * dpr) - 1;
                const int y = qRound((bounds.top() + 5) * dpr);
                QCOMPARE(frame.pixelColor(right, y), frame.pixelColor(right - 3, y));
            }
            const auto *image = TestSupport::findQuickItem(button, [](const QQuickItem *item) {
                return item->property("source").toUrl().scheme() == QStringLiteral("image") &&
                       item->property("fillMode").isValid();
            });
            QVERIFY(image);
            const auto texture = image->mapRectToScene(image->boundingRect());
            QVERIFY2(onPixel(texture.left()) && onPixel(texture.top()) &&
                     onPixel(texture.right()) && onPixel(texture.bottom()),
                     qPrintable(QDebug::toString(std::make_pair(name, texture))));
            const QPointF center = button->mapToScene(button->boundingRect().center()) * dpr;
            const int margin = qRound(10 * dpr);
            const QRect crop(center.toPoint() - QPoint(margin, margin),
                             QSize(2 * margin, 2 * margin));
            if (shift == 0) {
                const auto icon = frame.copy(crop);
                auto blank = icon;
                blank.fill(icon.pixelColor(0, 0));
                QVERIFY(icon != blank);
                reference.insert(name, icon);
            } else {
                bool sameShape = false;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        sameShape |= frame.copy(crop.translated(dx, dy)) == reference.value(name);
                QVERIFY2(sameShape, qPrintable(name));
            }
        }
    }
}

void ApplicationGuiTests::adaptiveClipToolbarKeepsSizesInTitleBarAndDetachedPanel() {
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    view->hide();
    auto &window = *host.window;
    window.requestActivate();
    const QPointer<BottomPanelView> bottom = window.controls()->findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *attachedParent = bottom->parentWidget();
    QVERIFY(attachedParent);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QTRY_VERIFY(window.isActive());
    settleToolbar();
    const QPointer<ClipEditorToolBarView> toolbar = bottom->findChild<ClipEditorToolBarView *>();
    QVERIFY(toolbar);
    QList<QQuickItem *> items;
    for (const auto &name : priorityOrder) {
        auto *item = Bar::control(*toolbar, name);
        QVERIFY2(item, qPrintable(name));
        items.append(item);
    }
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto verifyGeometry = [&] {
        QVERIFY(bottom && toolbar);
        QCOMPARE(bottom->findChild<ClipEditorToolBarView *>(), toolbar.data());
        QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
        auto *strip = toolbar->quickContent();
        QVERIFY(strip->isVisible() && strip->window());
        auto *header = bottom->titleBar()->tabBar()->quickContent();
        QVERIFY(header->isAncestorOf(strip));
        QVERIFY(header->boundingRect().contains(strip->mapRectToItem(header, strip->boundingRect())));
        auto *panel = bottom->quickContent();
        QVERIFY(panel->boundingRect().contains(header->mapRectToItem(panel, header->boundingRect())));
        for (int i = 0; i < items.size(); ++i) {
            QCOMPARE(Bar::control(*toolbar, priorityOrder[i]), items[i]);
            QVERIFY(items[i]->isEnabled());
        }
        verifyGroupAnchors(*toolbar, items);
        QCOMPARE(Bar::more(*toolbar)->isVisible(), strip->width() < toolbar->sizeHint().width());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(!historyManager->canRedo());
    };

    const int hostMinimum = qMax(window.minimumWidth(), window.minimumSizeHint().width());
    for (const int width : {1200, 900, 700, hostMinimum}) {
        window.resize(width, window.height());
        settleToolbar();
        verifyGeometry();
        if (QTest::currentTestFailed())
            return;
        QVERIFY(saveToolbarEvidence(
            window, QStringLiteral("host-%1-actual-%2").arg(width).arg(window.width())));
    }

    TestSupport::clickPanelButton(*bottom, "btnPanelDetach");
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isTopLevel() && detached->isVisible());
    QCOMPARE(detached->contentWidget(), bottom.data());
    detached->requestActivate();
    QTRY_VERIFY(detached->isActive());
    const int floatingMinimum =
        qMax(detached->minimumWidth(), detached->minimumSizeHint().width());
    for (const int width : {900, 600, floatingMinimum}) {
        // Respect the production detached-window minimum instead of overriding constraints.
        detached->resize(width, detached->height());
        settleToolbar();
        verifyGeometry();
        if (QTest::currentTestFailed())
            return;
        QVERIFY(saveToolbarEvidence(
            *detached,
            QStringLiteral("floating-%1-actual-%2").arg(width).arg(detached->width())));
    }

    QCloseEvent close;
    QApplication::sendEvent(bottom.data(), &close);
    QVERIFY(!close.isAccepted());
    QVERIFY(!detached->isVisible());
    const auto docked = [&] {
        return bottom->quickContent()->window() == &window && window.isVisible() &&
               bottom->quickContent()->isVisible();
    };
    QTRY_VERIFY2(docked(), qPrintable(QStringLiteral("window=%1 panel=%2 host=%3 size=%4x%5")
                  .arg(window.isVisible()).arg(bottom->quickContent()->isVisible())
                  .arg(bottom->quickContent()->window() == &window)
                  .arg(window.width()).arg(window.height())));
    QCOMPARE(bottom->parentWidget(), attachedParent);
    settleToolbar();
    verifyGeometry();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(saveToolbarEvidence(window, QStringLiteral("host-reattached")));
}

void ApplicationGuiTests::adaptiveClipToolbarApplicabilityAndPriorities_data() {
    QTest::addColumn<int>("clipState");
    QTest::addColumn<QString>("themeId");
    for (const auto &theme : {ThemeIds::defaultThemeId(), ThemeIds::lightThemeId()}) {
        QTest::newRow(qPrintable(QStringLiteral("singing-%1").arg(theme))) << 0 << theme;
        QTest::newRow(qPrintable(QStringLiteral("audio-%1").arg(theme))) << 1 << theme;
        QTest::newRow(qPrintable(QStringLiteral("null-%1").arg(theme))) << 2 << theme;
    }
}

void ApplicationGuiTests::adaptiveClipToolbarApplicabilityAndPriorities() {
    QFETCH(int, clipState);
    QFETCH(QString, themeId);
    auto *themes = ThemeManager::instance();
    const auto previousTheme = themes->currentThemeId();
    const auto restoreTheme = qScopeGuard([&] { themes->applyTheme(previousTheme); });
    QVERIFY(themes->applyTheme(themeId));
    QTemporaryDir files;
    QVERIFY(files.isValid());
    QString audioPath;
    if (clipState == 1) {
        audioPath = files.filePath(QStringLiteral("toolbar.wav"));
        QVERIFY(TestSupport::writeWave(audioPath, QVector<float>(4800, 0.125f)));
    }
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), toolbarDocument(audioPath)));
    const auto releaseAudio = qScopeGuard([&] {
        if (audioPath.isEmpty())
            return;
        QVERIFY(runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    });
    auto *clip = clipState == 2 ? nullptr
                                : namedClip(*context->m_appModel,
                                            clipState == 1 ? QStringLiteral("Second clip")
                                                           : QStringLiteral("First clip"));
    QVERIFY(clipState == 2 || clip);
    ClipEditorToolBarView toolbar;
    ThemeManager::instance()->addStyleRoot(&toolbar);
    toolbar.setDataContext(clip);
    // Start fully inline before checking overflow at narrower widths.
    toolbar.resize(qMax(1400, toolbar.sizeHint().width()), 48);
    toolbar.show();
    toolbar.activateWindow();
    settleToolbar();
    QList<QQuickItem *> items;
    QList<qreal> naturalWidths;
    for (const auto &name : priorityOrder) {
        auto *item = Bar::control(toolbar, name);
        QVERIFY2(item, qPrintable(name));
        items.append(item);
        naturalWidths.append(item->width());
        const bool applicable = clipState == 0 || (clipState == 1 && name == "leClipName");
        QCOMPARE(item->isVisible(), applicable);
        QCOMPARE(item->isEnabled(), applicable);
    }
    const int groupCount = clipState == 0 ? 4 : clipState == 1 ? 1 : 0;
    QCOMPARE(toolbar.minimumSizeHint().width(), 28 * groupCount + 18 * qMax(0, groupCount - 1));
    verifyGroupAnchors(toolbar, items);
    QVERIFY(saveToolbarEvidence(toolbar, QStringLiteral("full")));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const int narrow = qMax(toolbar.minimumWidth(), toolbar.minimumSizeHint().width());
    if (clipState != 2) {
        QSet<int> toolOverflowCounts;
        for (int width = toolbar.width(); width >= narrow; --width) {
            toolbar.resize(width, toolbar.height());
            settleToolbar();
            int toolCount = 0;
            bool inlineStarted = false;
            for (int i = 0; i < items.size(); ++i) {
                auto *item = items[i];
                if (!item->property("placement").toMap().value("applicable").toBool()) {
                    QVERIFY(!item->isVisible());
                    continue;
                }
                if (item->property("overflow").toBool()) {
                    QVERIFY2(!inlineStarted, qPrintable(item->objectName()));
                    if (toolbarGroup(item->objectName()) == 1)
                        ++toolCount;
                } else {
                    inlineStarted = true;
                    QCOMPARE(item->width(), naturalWidths[i]);
                }
            }
            verifyGroupAnchors(toolbar, items);
            if (QTest::currentTestFailed())
                return;
            toolOverflowCounts.insert(toolCount);
        }
        if (clipState == 0)
            for (int count = 0; count <= 10; ++count)
                QVERIFY(toolOverflowCounts.contains(count));
        for (int group = 0; group < (clipState == 0 ? 2 : 1); ++group) {
            auto *more = Bar::more(toolbar, group);
            auto *popup = Bar::popup(toolbar, group);
            QVERIFY(more && more->isVisible() && popup);
            Bar::click(toolbar, more);
            QTRY_VERIFY(popup->property("visible").toBool());
            if (group == 0)
                QVERIFY(saveToolbarEvidence(toolbar, QStringLiteral("narrow")));
            else {
                QVERIFY(!Bar::popup(toolbar)->property("visible").toBool());
                QCOMPARE(popup->property("height").toReal(),
                         28 + 2 * popup->property("padding").toReal());
            }
            QVERIFY(savePopupEvidence(more, group == 0 ? QStringLiteral("popup")
                                                       : QStringLiteral("popup-tools")));
            for (auto *item : items) {
                if (item->property("overflow").toBool()) {
                    QCOMPARE(item->window() && item->window()->isVisible() && item->isVisible(),
                             toolbarGroup(item->objectName()) == group);
                }
            }
            QMetaObject::invokeMethod(popup, "close");
        }
        toolbar.resize(1400, toolbar.height());
        settleToolbar();
        for (auto *item : items)
            QVERIFY(!item->property("overflow").toBool());
    } else {
        toolbar.resize(30, toolbar.height());
        settleToolbar();
        for (int group = 0; group < 4; ++group)
            QVERIFY(!Bar::more(toolbar, group)->isVisible());
    }
    verifyGroupAnchors(toolbar, items);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::adaptiveClipToolbarNameMigrationKeepsTargetAndUndo_data() {
    QTest::addColumn<bool>("popupFirst");
    QTest::addColumn<bool>("secondAudio");
    QTest::newRow("inline-to-popup-singing") << false << false;
    QTest::newRow("popup-to-inline-singing") << true << false;
    QTest::newRow("inline-to-popup-audio") << false << true;
    QTest::newRow("popup-to-inline-audio") << true << true;
}

void ApplicationGuiTests::adaptiveClipToolbarNameMigrationKeepsTargetAndUndo() {
    QFETCH(bool, popupFirst);
    QFETCH(bool, secondAudio);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    QString audioPath;
    if (secondAudio) {
        audioPath = files.filePath(QStringLiteral("toolbar.wav"));
        QVERIFY(TestSupport::writeWave(audioPath, QVector<float>(4800, 0.125f)));
    }
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), toolbarDocument(audioPath)));
    const auto releaseAudio = qScopeGuard([&] {
        if (!secondAudio)
            return;
        QVERIFY(runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    });
    auto *first = namedClip(*context->m_appModel, QStringLiteral("First clip"));
    auto *second = namedClip(*context->m_appModel, QStringLiteral("Second clip"));
    QVERIFY(first && second);
    ClipEditorToolBarView toolbar;
    ThemeManager::instance()->addStyleRoot(&toolbar);
    toolbar.setDataContext(first);
    toolbar.resize(1400, 48);
    toolbar.show();
    toolbar.activateWindow();
    settleToolbar();
    auto *label = Bar::control(toolbar, "leClipName");
    QVERIFY(label);
    auto *inlineHost = label->parentItem();
    const int narrow = nameOverflowWidth(toolbar, *label);
    QVERIFY(narrow > 0);
    auto *popupHost = label->parentItem();
    QVERIFY(popupHost != inlineHost);
    if (!popupFirst) {
        toolbar.resize(1400, toolbar.height());
        settleToolbar();
        QCOMPARE(label->parentItem(), inlineHost);
    } else {
        Bar::click(toolbar, Bar::more(toolbar));
        QTRY_VERIFY(Bar::popup(toolbar)->property("visible").toBool());
    }
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    Bar::click(toolbar, label, true);
    QTRY_VERIFY(Bar::field(label));
    auto *overlay = label->findChild<QuickInlineTextEdit *>();
    QVERIFY(overlay && overlay->isEditing());
    QSignalSpy commits(overlay, &QuickInlineTextEdit::textSubmitted);
    Bar::type(Bar::field(label), QStringLiteral("Committed on migration"));
    toolbar.resize(popupFirst ? 1400 : narrow, toolbar.height());
    settleToolbar();
    QCOMPARE(commits.size(), 1);
    QCOMPARE(first->name(), QStringLiteral("Committed on migration"));
    QCOMPARE(second->name(), QStringLiteral("Second clip"));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(label->parentItem(), popupFirst ? inlineHost : popupHost);
    QVERIFY(!overlay->isEditing());
    if (!popupFirst) {
        Bar::click(toolbar, Bar::more(toolbar));
        QTRY_VERIFY(Bar::popup(toolbar)->property("visible").toBool());
    }
    Bar::click(toolbar, label, true);
    QTRY_VERIFY(Bar::field(label));
    Bar::type(Bar::field(label), QStringLiteral("Committed to the old clip"));
    toolbar.setDataContext(second);
    settleToolbar();
    QCOMPARE(commits.size(), 2);
    QCOMPARE(first->name(), QStringLiteral("Committed to the old clip"));
    QCOMPARE(second->name(), QStringLiteral("Second clip"));
    QCOMPARE(label->property("text").toString(), second->name());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(first->name(), QStringLiteral("Committed on migration"));
    QCOMPARE(label->property("text").toString(), second->name());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(first->name(), QStringLiteral("First clip"));
    QCOMPARE(label->property("text").toString(), second->name());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    QCOMPARE(commits.size(), 2);
}

void ApplicationGuiTests::adaptiveClipToolbarOverflowKeepsTheNoteShortcut() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), toolbarDocument()));
    auto *clip = namedClip(*context->m_appModel, QStringLiteral("First clip"));
    QVERIFY(clip);
    ClipEditorToolBarView toolbar;
    ThemeManager::instance()->addStyleRoot(&toolbar);
    toolbar.setDataContext(clip);
    toolbar.resize(1400, 48);
    toolbar.show();
    toolbar.activateWindow();
    settleToolbar();
    auto *note = Bar::control(toolbar, "btnNotePencil");
    QVERIFY(note);
    toolbar.resize(qMax(toolbar.minimumWidth(), toolbar.minimumSizeHint().width()),
                   toolbar.height());
    settleToolbar();
    QVERIFY(note->property("overflow").toBool());
    QVERIFY(!note->isVisible());
    QVERIFY(note->isEnabled());
    QVERIFY(toolbar.setEditMode(ClipEditorGlobal::Select));
    toolbar.setFocus();
    QTRY_VERIFY(toolbar.hasFocus());
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    QSignalSpy modes(&toolbar, &ClipEditorToolBarView::editModeChanged);
    QTest::keyClick(&toolbar, Qt::Key_N);
    QTRY_COMPARE(toolbar.editMode(), ClipEditorGlobal::DrawNote);
    QCOMPARE(modes.size(), 1);
    QVERIFY(note->property("checked").toBool());
    QVERIFY(!Bar::popup(toolbar)->property("visible").toBool());
    auto *label = Bar::control(toolbar, "leClipName");
    QVERIFY(label);
    QVERIFY(label->property("overflow").toBool());
    Bar::click(toolbar, Bar::more(toolbar));
    QTRY_VERIFY(Bar::popup(toolbar)->property("visible").toBool() && label->isVisible());
    Bar::click(toolbar, label, true);
    auto *overlay = label->findChild<QuickInlineTextEdit *>();
    QVERIFY(overlay && overlay->isEditing());
    auto *input = Bar::field(label);
    QVERIFY(input);
    QTRY_VERIFY(input->hasActiveFocus());
    const auto beforeTyping = modes.size();
    Bar::key(toolbar, input, Qt::Key_N);
    QCOMPARE(input->property("text").toString(), QStringLiteral("n"));
    QCOMPARE(modes.size(), beforeTyping);
    Bar::key(toolbar, input, Qt::Key_Escape);
    QVERIFY(!overlay->isEditing());

    QPointer<QShortcut> noteShortcut;
    for (auto *shortcut : toolbar.findChildren<QShortcut *>()) {
        if (shortcut->key() == QKeySequence(Qt::Key_N)) {
            QVERIFY(!noteShortcut);
            noteShortcut = shortcut;
        }
    }
    QVERIFY(noteShortcut && noteShortcut->isEnabled());
    noteShortcut->setEnabled(false);
    Bar::click(toolbar, label, true);
    QVERIFY(overlay->isEditing());
    QTRY_VERIFY(input->hasActiveFocus());
    settleToolbar();
    QVERIFY(noteShortcut && !noteShortcut->isEnabled());
    Bar::key(toolbar, input, Qt::Key_Escape);
    QMetaObject::invokeMethod(Bar::popup(toolbar), "close");
    toolbar.setFocus();
    settleToolbar();
    QTRY_VERIFY(toolbar.hasFocus());
    QVERIFY(noteShortcut && !noteShortcut->isEnabled());
    QCOMPARE(modes.size(), beforeTyping);
    noteShortcut->setEnabled(true);
    toolbar.setDataContext(nullptr);
    settleToolbar();
    QVERIFY(!note->isEnabled());
    const auto mode = toolbar.editMode();
    const auto changes = modes.size();
    QTest::keyClick(&toolbar, Qt::Key_N);
    settleToolbar();
    QCOMPARE(toolbar.editMode(), mode);
    QCOMPARE(modes.size(), changes);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::adaptiveClipToolbarMirrorsGroupsAndKeepsItsPopupOnScreen() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), toolbarDocument()));
    auto *clip = namedClip(*context->m_appModel, QStringLiteral("First clip"));
    QVERIFY(clip);
    ClipEditorToolBarView toolbar;
    toolbar.setDataContext(clip);
    toolbar.resize(toolbar.minimumSizeHint().width(), 28);
    toolbar.show();
    toolbar.activateWindow();
    QTRY_VERIFY(toolbar.isActiveWindow());
    auto *nameGroup = Bar::more(toolbar);
    auto *toolsGroup = Bar::more(toolbar, 1);
    QVERIFY(nameGroup && toolsGroup && nameGroup->isVisible() && toolsGroup->isVisible());
    const auto ltrX = toolsGroup->x();
    const auto *screen = toolbar.screen();
    toolbar.setLayoutDirection(Qt::RightToLeft);
    settleToolbar();
    QCOMPARE(toolsGroup->x(), toolbar.width() - ltrX - toolsGroup->width());
    QVERIFY(nameGroup->x() > toolsGroup->x());
    const auto available = screen->availableGeometry();
    toolbar.move(available.left() + 4, available.bottom() - toolbar.height() - 1);
    Bar::click(toolbar, toolsGroup);
    auto *popup = Bar::popup(toolbar, 1);
    QTRY_VERIFY(popup && popup->property("visible").toBool());
    auto *content = toolsGroup->property("popupContent").value<QQuickItem *>();
    QTRY_VERIFY(content && content->window());
    QVERIFY(content->window() != toolbar.quickWindow());
    QTRY_VERIFY(available.contains(content->window()->geometry()));
    Bar::click(toolbar, nameGroup);
    QTRY_VERIFY(!popup->property("visible").toBool());
    auto *names = Bar::popup(toolbar);
    QTRY_VERIFY(names->property("visible").toBool());
    auto *nameContent = nameGroup->property("popupContent").value<QQuickItem *>();
    QVERIFY(nameContent && nameContent->window());
    QTest::keyClick(nameContent->window(), Qt::Key_Escape);
    QTRY_VERIFY(!names->property("visible").toBool());
}
