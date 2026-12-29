#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixBar.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixList.h"
#include "../TestSupport/SpeakerMixInput.h"
#include "../TestSupport/RenderedColors.h"
#include "../TestSupport/WindowDialogs.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/Voice/SpeakerInfo.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <QJsonArray>
#include <QSignalSpy>
#include <QApplication>
#include <QClipboard>
#include <QScopeGuard>
#include <QQuickWindow>
#include <QWindow>
#include <QPointer>
#include <QEvent>
#include <QImage>
#include <QtTest/QTest>

#include <lite/GUI/Theme/ThemeManager.h>

namespace {
    QJsonArray savedPresets() {
        QJsonArray result;
        for (const auto &preset : SpeakerMixPresetStore::allPresets())
            result.append(preset.toJson());
        return result;
    }
}

void ApplicationGuiTests::speakerMixSelectionAndDrag_data() {
    QTest::addColumn<bool>("accept");
    QTest::newRow("accept-edited-mix") << true;
    QTest::newRow("cancel-edited-mix") << false;
}

void ApplicationGuiTests::speakerMixModifierDragPreservesGroupRatios() {
    QQuickWindow window;
    SpeakerMixBar bar(window.contentItem());
    bar.setDoubleValues({20, 30, 50});
    window.resize(402, 40);
    bar.setSize(window.size());
    window.show();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    const auto before = context->m_coreRuntime->documentVersion();
    QSignalSpy changed(&bar, &SpeakerMixBar::valuesChanged);
    const QPoint divider(bar.width() / 2, bar.height() / 2);
    const QPoint destination(1 + qRound((bar.width() - 2) * 0.75), divider.y());
    const auto release = qScopeGuard(
        [&] { QTest::mouseRelease(&window, Qt::LeftButton, Qt::AltModifier, destination); });
    QTest::mousePress(&window, Qt::LeftButton, Qt::AltModifier, divider);
    QMouseEvent move(QEvent::MouseMove, QPointF(destination), QPointF(window.mapToGlobal(destination)),
                     Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
    QApplication::sendEvent(&window, &move);
    QVERIFY(!changed.isEmpty());
    QCOMPARE(bar.getValues(), QVector<int>({30, 45, 25}));
    QCOMPARE(changed.last().first().value<QVector<double>>(), QVector<double>({30, 45, 25}));
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::speakerMixSelectionAndDrag() {
    QFETCH(bool, accept);
    using namespace SpeakerMixModel;
    const SingerInfo singer(
        {QStringLiteral("mix-test"), QStringLiteral("gui-tests"), QVersionNumber(1, 0)},
        QStringLiteral("Mix Test"),
        {SpeakerInfo(QStringLiteral("bright"), QStringLiteral("Bright")),
         SpeakerInfo(QStringLiteral("warm"), QStringLiteral("Warm")),
         SpeakerInfo(QStringLiteral("air"), QStringLiteral("Air"))});
    const auto before = context->m_coreRuntime->documentVersion();
    const auto presets = savedPresets();
    SpeakerMixDialog dialog(singer, {});
    auto *theme = ThemeManager::instance();
    const auto originalTheme = theme->currentThemeId();
    const auto originalVariant = theme->currentVariantId();
    const auto restoreTheme = qScopeGuard([&] {
        if (accept)
            QVERIFY(theme->applyTheme(originalTheme, originalVariant));
    });
    auto *list = dialog.sources();
    auto *air = SpeakerMixInput::item(dialog, QStringLiteral("mixTag-air"));
    QVERIFY(list);
    QVERIFY(air);
    auto *bar = list->getMixBar();
    QVERIFY(bar && bar->window() == &dialog);
    QSignalSpy finished(&dialog, &QuickFormDialog::finished);
    QSignalSpy valuesChanged(bar, &SpeakerMixBar::valuesChanged);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    QVERIFY(air->isVisible() && bar->isVisible());
    QVERIFY(air->property("selected").toBool());

    SpeakerMixInput::click(dialog, air->objectName());
    QVERIFY(!air->property("selected").toBool());
    QCOMPARE(list->getLabels(),
             QVector<QString>({QStringLiteral("bright"), QStringLiteral("warm")}));
    // Removing a source preserves the remaining 34:33 ratio.
    QCOMPARE(list->getValues(), QVector<int>({51, 49}));
    const QPoint divider(1 + qRound((bar->width() - 2) * bar->getDoubleValues().first() / 100.0),
                         bar->height() / 2);
    const QPoint destination(1 + qRound((bar->width() - 2) * 0.70), divider.y());
    QTest::mousePress(&dialog, Qt::LeftButton, Qt::NoModifier, bar->mapToScene(divider).toPoint());
    QTest::mouseMove(&dialog, bar->mapToScene(destination).toPoint());
    QTest::mouseRelease(&dialog, Qt::LeftButton, Qt::NoModifier,
                        bar->mapToScene(destination).toPoint());
    QVERIFY(!valuesChanged.isEmpty());
    QCOMPARE(bar->getValues(), QVector<int>({70, 30}));
    QCOMPARE(list->getValues(), QVector<int>({70, 30}));

    if (accept) {
        const auto labels = list->getLabels();
        const auto weights = bar->getDoubleValues();
        const auto notifications = valuesChanged.size();
        for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QVERIFY(theme->applyTheme(QStringLiteral("lite"), variant));
            const auto dividerBand = TestSupport::grabQuickRect(
                dialog, bar->mapRectToScene({destination.x() - 3.0, bar->height() / 4, 6,
                                              bar->height() / 2}));
            const auto ink = theme->semanticColor(ThemeToken::SpeakerMixDivider);
            QVERIFY(!dividerBand.isNull());
            QVERIFY(TestSupport::countColor(dividerBand, ink) >= dividerBand.height() / 2);
            QCOMPARE(list->getLabels(), labels);
            QCOMPARE(bar->getDoubleValues(), weights);
            QCOMPARE(valuesChanged.size(), notifications);
        }

        auto *field = SpeakerMixInput::item(dialog, QStringLiteral("mixBoundaryInput-warm"));
        auto *boundary = SpeakerMixInput::item(dialog, QStringLiteral("mixBoundary-warm"));
        QVERIFY(field && boundary);
        const auto editBoundary = [&](const QString &text, Qt::Key key, bool pasteFromMenu = false) {
            boundary->forceActiveFocus();
            QTest::keyClick(&dialog, Qt::Key_Return);
            QVERIFY(field->hasActiveFocus());
            if (!text.isEmpty()) {
                QGuiApplication::clipboard()->setText(text);
                if (pasteFromMenu) {
                    TestSupport::clickTextEditAction(
                        *field, QCoreApplication::translate("QLineEdit", "&Paste").remove(u'&'));
                    QTRY_VERIFY(field->hasActiveFocus());
                } else {
                    QTest::keySequence(&dialog, QKeySequence::Paste);
                }
            }
            QTest::keyClick(&dialog, key);
            QVERIFY(!field->isVisible());
        };
        const QVector<double> preciseWeights{43.125, 56.875};
        editBoundary(QLocale().toString(preciseWeights.first(), 'f', 3), Qt::Key_Return, true);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        editBoundary({}, Qt::Key_Return);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        editBoundary(QStringLiteral("85"), Qt::Key_Escape);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        editBoundary(QStringLiteral("invalid"), Qt::Key_Return);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        QVERIFY(SpeakerMixInput::complete(dialog, true));
    } else {
        QVERIFY(SpeakerMixInput::complete(dialog, false));
    }
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().first().toInt(),
             accept ? QuickFormDialog::Accepted : QuickFormDialog::Rejected);
    QVERIFY(!dialog.isVisible());
    if (accept) {
        const auto result = dialog.speakerMixData();
        QCOMPARE(result.mode, SingerSourceMode::FixedMix);
        QCOMPARE(result.sources.size(), 2);
        QCOMPARE(result.sources[0].speaker.id(), QStringLiteral("bright"));
        QCOMPARE(result.sources[1].speaker.id(), QStringLiteral("warm"));
        QCOMPARE(result.fixedWeights, QVector<double>{0.43125});
    } else {
        QCOMPARE(dialog.speakerMixData(), SpeakerMixData{});
    }
    QCOMPARE(savedPresets(), presets);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::speakerMixPresetsFollowSaveSelectAndDeleteInputs() {
    const SingerInfo singer(
        {QStringLiteral("preset-test"), QStringLiteral("gui-tests"), QVersionNumber(1, 0)},
        QStringLiteral("Preset Test"),
        {SpeakerInfo(QStringLiteral("bright"), QStringLiteral("Bright")),
         SpeakerInfo(QStringLiteral("warm"), QStringLiteral("Warm")),
         SpeakerInfo(QStringLiteral("air"), QStringLiteral("Air"))});
    const auto before = context->m_coreRuntime->documentVersion();
    const auto originalPresets = savedPresets();
    QString savedId;
    const auto cleanup = qScopeGuard([&] {
        if (!savedId.isEmpty())
            SpeakerMixPresetStore::deletePreset(savedId);
    });
    SpeakerMixDialog dialog(singer, {});
    const auto show = [](SpeakerMixDialog &window) {
        window.resize(580, 460);
        window.show();
        window.requestActivate();
        return QTest::qWaitForWindowFocused(&window);
    };
    QVERIFY(show(dialog));
    const auto saveAs = [&](bool accepted) {
        SpeakerMixInput::click(dialog, QStringLiteral("mixSave"));
        QPointer<QQuickWindow> window;
        QTRY_VERIFY((window = SpeakerMixInput::prompt(dialog)) && window->isActive() &&
                    window->activeFocusItem() &&
                    window->activeFocusItem()->objectName() == QStringLiteral("mixPromptInput"));
        QCOMPARE(window->transientParent(), &dialog);
        QVERIFY(!dialog.okEnabled() && !dialog.cancelEnabled());
        for (const auto letter : QByteArrayLiteral("Saved GUI mix"))
            QTest::keyClick(window, letter);
        QTest::keyClick(window, accepted ? Qt::Key_Return : Qt::Key_Escape);
        QTRY_VERIFY((!window || !window->isVisible()) && QGuiApplication::focusWindow() == &dialog &&
                    dialog.okEnabled() && dialog.cancelEnabled());
        QTRY_VERIFY(SpeakerMixInput::item(dialog, QStringLiteral("mixSave"))->hasActiveFocus());
    };
    saveAs(false);
    QCOMPARE(savedPresets(), originalPresets);
    saveAs(true);
    const auto saved =
        SpeakerMixPresetStore::findPresetByName(singer, QStringLiteral("Saved GUI mix"));
    QVERIFY(saved);
    savedId = saved->id;
    QCOMPARE(saved->sources.size(), 3);
    QCOMPARE(dialog.presetNames().value(dialog.presetIndex()), saved->name);

    SpeakerMixInput::click(dialog, QStringLiteral("mixTag-air"));
    QVERIFY(SpeakerMixInput::complete(dialog, true));
    const auto edited = dialog.speakerMixData();
    QCOMPARE(edited.sourcePresetId, savedId);
    QVERIFY(edited.sourcePresetDirty);
    QCOMPARE(edited.sources.size(), 2);

    SpeakerMixDialog reopened(singer, edited);
    QVERIFY(show(reopened));
    auto *list = reopened.sources();
    auto *presets = SpeakerMixInput::item(reopened, QStringLiteral("mixPresets"));
    QVERIFY(list && presets);
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    const auto choose = [&](Qt::Key key) {
        // QTest sends clicks directly to the window, bypassing native activation.
        QTRY_COMPARE(QGuiApplication::focusWindow(), &reopened);
        SpeakerMixInput::click(reopened, QStringLiteral("mixPresets"));
        auto *popup = presets->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY2(popup->property("opened").toBool() &&
                         QGuiApplication::focusWindow() == &reopened && presets->hasActiveFocus(),
                     qPrintable(QStringLiteral("key %1, popup visible %2, opened %3, window focused %4, "
                                               "choice focused %5")
                                    .arg(key)
                                    .arg(popup->property("visible").toBool())
                                    .arg(popup->property("opened").toBool())
                                    .arg(QGuiApplication::focusWindow() == &reopened)
                                    .arg(presets->hasActiveFocus())));
        QTest::keyClick(&reopened, key);
        QTest::keyClick(&reopened, Qt::Key_Return);
        QTRY_VERIFY(!popup->property("visible").toBool());
    };
    choose(Qt::Key_Home);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(reopened.presetIndex(), 0);
    choose(Qt::Key_End);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    QCOMPARE(list->getLabels().size(), 3);
    QCOMPARE(list->getValues(), QVector<int>({34, 33, 33}));

    QWindow otherProject;
    otherProject.setFlag(Qt::WindowDoesNotAcceptFocus);
    otherProject.show();
    QVERIFY(QTest::qWaitForWindowExposed(&otherProject));
    reopened.requestActivate();
    const auto confirmAction = [&](const QString &action, bool accepted) {
        QTRY_COMPARE(QGuiApplication::focusWindow(), &reopened);
        SpeakerMixInput::click(reopened, QStringLiteral("mixMore"));
        SpeakerMixInput::click(reopened, action);
        QPointer<QQuickWindow> prompt;
        QTRY_VERIFY((prompt = SpeakerMixInput::prompt(reopened)));
        QTRY_COMPARE(QGuiApplication::focusWindow(), prompt.data());
        QTRY_VERIFY(prompt && prompt->activeFocusItem() &&
                    prompt->activeFocusItem()->objectName() == QStringLiteral("mixPromptAccept"));
        QCOMPARE(WindowDialogs::blockingWindow(reopened), prompt.data());
        QVERIFY(!WindowDialogs::blocks(otherProject));
        if (accepted && action == QStringLiteral("mixInitialize"))
            QTest::keyClick(prompt, Qt::Key_Return);
        else
            SpeakerMixInput::click(reopened, accepted ? QStringLiteral("mixPromptAccept")
                                                      : QStringLiteral("mixPromptCancel"));
        QTRY_VERIFY((!prompt || !prompt->isVisible()) && reopened.isActive() &&
                    reopened.okEnabled() && reopened.cancelEnabled());
        QVERIFY(!WindowDialogs::blocks(reopened));
    };
    SpeakerMixInput::click(reopened, QStringLiteral("mixInvert"));
    QCOMPARE(list->getLabels().size(), 1);
    const auto onlySource = list->getLabels().first();
    const auto tagName = QStringLiteral("mixTag-") + onlySource;
    auto *tag = SpeakerMixInput::item(reopened, tagName);
    QVERIFY(tag && tag->property("selected").toBool());
    SpeakerMixInput::click(reopened, tagName);
    QVERIFY(tag->property("selected").toBool());
    QCOMPARE(list->getLabels(), QVector<QString>{onlySource});
    SpeakerMixInput::click(reopened, QStringLiteral("mixAll"));
    QCOMPARE(list->getLabels().size(), singer.speakers().size());
    SpeakerMixInput::click(reopened, QStringLiteral("mixInvert"));
    QCOMPARE(list->getLabels().size(), 1);
    const auto beforeReset = list->getLabels();
    confirmAction(QStringLiteral("mixInitialize"), false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(list->getLabels(), beforeReset);
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    confirmAction(QStringLiteral("mixInitialize"), true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(reopened.presetIndex(), 0);
    QCOMPARE(list->getLabels(), QVector<QString>({QStringLiteral("bright"), QStringLiteral("warm"),
                                                  QStringLiteral("air")}));
    QCOMPARE(list->getValues(), QVector<int>({34, 33, 33}));
    QVERIFY(SpeakerMixPresetStore::findPreset(savedId));
    choose(Qt::Key_End);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    confirmAction(QStringLiteral("mixDelete"), false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(SpeakerMixPresetStore::findPreset(savedId));
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    confirmAction(QStringLiteral("mixDelete"), true);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!SpeakerMixPresetStore::findPreset(savedId));
    QCOMPARE(reopened.presetIndex(), 0);
    QCOMPARE(savedPresets(), originalPresets);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
