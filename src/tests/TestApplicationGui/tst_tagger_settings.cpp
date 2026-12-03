#include "tst_application_gui.h"
#include "LyricInput.h"
#include "../TestSupport/LyricRuleItems.h"
#include "../TestSupport/VoicebankFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/FillLyric/Utils/TaggerRuleOrder.h"
#include "Modules/FillLyric/Utils/TextTagger.h"
#include "Modules/FillLyric/Widgets/TaggerConfigTab.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "UI/Views/Common/SegmentedTabBar.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

namespace {
    // The dialog consumes the same context the editor builds from the singer
    // routes. Tests only need a stable, addressable fixture language.
    FillLyric::LyricLanguageContextPtr fixtureLanguageContext() {
        return std::make_shared<FillLyric::LyricLanguageContext>(
            QStringList{TestSupport::fixtureLanguage()}, TestSupport::fixtureLanguage(), QString());
    }
}
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTimer>
#include <QWindow>
#include <QtTest/QTest>

namespace {
    using TestSupport::lyricRuleControl;
    using TestSupport::lyricRuleRow;

    QPushButton *buttonWithText(QWidget &parent, const QString &text) {
        for (auto *button : parent.findChildren<QPushButton *>()) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    }

    QStringList currentEngineOrder() {
        QList<FillLyric::TaggerRuleIdentity> identities;
        for (const auto &rule : FillLyric::TextTagger::ruleInfoList())
            identities.append({.language = rule.language, .builtin = rule.builtin});
        return FillLyric::TaggerRuleOrder::canonicalize({}, identities);
    }

    void isolateTaggers(Automation::FillLyricSettingsDto &settings) {
        settings.customTaggerRules.clear();
        settings.taggerOrder.clear();
        for (const auto &language : FillLyric::TextTagger::builtinLanguages())
            settings.builtinTaggerEnabled.insert(language, false);
    }

    QByteArray savedConfiguration() {
        QFile file(appOptions->configPath());
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }

    QJsonArray savedTaggers() {
        return QJsonDocument::fromJson(savedConfiguration())
            .object()
            .value(QStringLiteral("fillLyric"))
            .toObject()
            .value(QStringLiteral("customTaggerRules"))
            .toArray();
    }

    void openTaggerPage(LyricDialog &dialog) {
        dialog.show();
        dialog.activateWindow();
        QTRY_VERIFY(dialog.isActiveWindow());
        auto *tabs = dialog.findChild<SegmentedTabBar *>(QStringLiteral("lyricTabs"));
        QVERIFY(tabs);
        int index = -1;
        for (int row = 0; row < tabs->count(); ++row) {
            if (tabs->tabText(row) == LyricDialog::tr("Tagger"))
                index = row;
        }
        QVERIFY(index >= 0);
        QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(index).center());
        QCOMPARE(tabs->currentIndex(), index);
        auto *page = dialog.findChild<FillLyric::TaggerConfigTab *>();
        QVERIFY(page);
        QTRY_VERIFY(page->isVisible());
    }

    void selectEndRule(QQuickWidget &page, Qt::Key key) {
        auto *list = lyricRuleControl(&page, QStringLiteral("lyricRuleList"));
        QVERIFY(list && list->property("count").toInt() > 0);
        page.setFocus();
        list->forceActiveFocus();
        QTest::keyClick(&page, key);
        QTRY_COMPARE(list->property("currentIndex").toInt(),
                     key == Qt::Key_Home ? 0 : list->property("count").toInt() - 1);
    }

    void editRule(QQuickWidget &page, const QString &language,
                  const QString &tag, const QString &pattern) {
        auto *languageField = lyricRuleControl(&page, QStringLiteral("taggerRuleLanguage"));
        auto *tagField = lyricRuleControl(&page, QStringLiteral("taggerEntryTag0"));
        auto *patternField = lyricRuleControl(&page, QStringLiteral("taggerEntryValues0"));
        QVERIFY(languageField && tagField && patternField);
        LyricInput::typeKeys(&page, languageField, language);
        if (QTest::currentTestFailed())
            return;
        LyricInput::typeKeys(&page, tagField, tag);
        if (QTest::currentTestFailed())
            return;
        LyricInput::typeKeys(&page, patternField, pattern);
    }

    void chooseTaggerOption(QQuickWidget &page, const QString &name, int index) {
        auto *choice = lyricRuleControl(&page, name);
        QVERIFY(choice && index >= 0);
        auto *indicator = choice->property("indicator").value<QQuickItem *>();
        QVERIFY(indicator);
        LyricInput::click(&page, indicator);
        auto *popup = choice->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        auto *list = popup->property("contentItem").value<QQuickItem *>();
        QQuickItem *option = nullptr;
        QTRY_VERIFY(option = lyricRuleRow(list, index));
        auto *window = page.window()->windowHandle();
        QVERIFY(window);
        const auto pointer = [&] {
            return window->mapFromGlobal(page.mapToGlobal(TestSupport::quickCenter(option)));
        };
        QTest::mouseMove(window, pointer());
        QTest::mouseClick(window, Qt::LeftButton, {}, pointer());
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(choice->property("currentIndex").toInt(), index);
    }

    void verifyTag(const std::string &token, const std::string &language, const std::string &tag) {
        const auto tagged = FillLyric::TextTagger::tag({token});
        QCOMPARE(tagged.size(), size_t{1});
        QCOMPARE(tagged.front().lyric, token);
        QCOMPARE(tagged.front().language, language);
        QCOMPARE(tagged.front().tag, tag);
    }
}

void ApplicationGuiTests::taggerRuleInputsApplyPersistAndReopen() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto engineOrder = currentEngineOrder();
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateFillLyric({}, original));
        FillLyric::TextTagger::setRuleOrder(engineOrder);
    });
    auto settings = original;
    isolateTaggers(settings);
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    const auto before = runtime.documentVersion();
    const auto *beforeUndo = historyManager->nextUndoEntry();
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    QString savedRuleId;
    {
        LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(),
                           fixtureLanguageContext());
        openTaggerPage(dialog);
        if (QTest::currentTestFailed())
            return;
        dialog.resize(dialog.minimumSize());
        auto *page = dialog.findChild<FillLyric::TaggerConfigTab *>();
        auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
        auto *add = lyricRuleControl(page, QStringLiteral("addLyricRule"));
        auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
        auto *remove = lyricRuleControl(page, QStringLiteral("removeLyricRule"));
        QVERIFY(page && list && add && apply && remove);
        selectEndRule(*page, Qt::Key_Home);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!remove->isEnabled());
        auto *builtin = lyricRuleControl(page, QStringLiteral("taggerBuiltinEntries"));
        QVERIFY(builtin && builtin->isVisible() && builtin->property("readOnly").toBool());
        QVERIFY(!builtin->property("text").toString().isEmpty());

        LyricInput::click(page, add);
        auto *addEntry = lyricRuleControl(page, QStringLiteral("addTaggerEntry"));
        LyricInput::click(page, addEntry);
        auto *defaultType = lyricRuleControl(page, QStringLiteral("taggerEntryType0"));
        QVERIFY(defaultType);
        QCOMPARE(defaultType->property("currentText").toString(), QStringLiteral("regex"));
        editRule(*page, QStringLiteral("cmn"), QStringLiteral("syllable"),
                 QStringLiteral("^la[0-9]+$"));
        if (QTest::currentTestFailed())
            return;
        verifyTag("la42", "unknown", "unknown");
        QVERIFY(appOptions->fillLyric()->customTaggerRules.isEmpty());
        QSignalSpy applied(page, &FillLyric::TaggerConfigTab::configChanged);
        LyricInput::click(page, apply);
        QCOMPARE(applied.count(), 1);
        verifyTag("la42", "cmn", "syllable");
        QCOMPARE(appOptions->fillLyric()->customTaggerRules.size(), 1);
        savedRuleId = appOptions->fillLyric()->customTaggerRules.first().ruleId;
        QVERIFY(!savedRuleId.isEmpty());

        const auto english = page->knownLanguages().indexOf(QStringLiteral("eng"));
        chooseTaggerOption(*page, QStringLiteral("taggerRuleLanguageChoice"), static_cast<int>(english));
        LyricInput::typeKeys(page, lyricRuleControl(page, QStringLiteral("taggerEntryTag0")),
                             QStringLiteral("word"));
        LyricInput::typeKeys(page, lyricRuleControl(page, QStringLiteral("taggerEntryValues0")),
                             QStringLiteral("^hello$"));
        const auto *entryScroll = lyricRuleControl(page, QStringLiteral("taggerEntries"));
        QVERIFY(entryScroll);
        auto *viewport = entryScroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(viewport);
        const auto isInViewport = [viewport](QQuickItem *field) {
            return field && viewport->contains(
                                viewport->mapFromItem(field, field->boundingRect().center()));
        };
        LyricInput::click(page, addEntry);
        auto *secondValues = lyricRuleControl(page, QStringLiteral("taggerEntryValues1"));
        QTRY_VERIFY(viewport->property("atYEnd").toBool() && isInViewport(secondValues));
        chooseTaggerOption(*page, QStringLiteral("taggerEntryType1"), 1);
        LyricInput::typeKeys(page, lyricRuleControl(page, QStringLiteral("taggerEntryTag1")),
                             QStringLiteral("filler"));
        LyricInput::typeKeys(page, secondValues, QStringLiteral("skip"));
        LyricInput::click(page, lyricRuleControl(page, QStringLiteral("taggerEntryDiscard1")));
        if (QTest::currentTestFailed())
            return;
        LyricInput::click(page, addEntry);
        LyricInput::click(page, addEntry);
        auto *lastValues = lyricRuleControl(page, QStringLiteral("taggerEntryValues3"));
        QTRY_VERIFY(viewport->property("atYEnd").toBool() && isInViewport(lastValues));
        LyricInput::typeKeys(page, lastValues, QStringLiteral("ignored without a tag"));
        if (QTest::currentTestFailed())
            return;
        verifyTag("la42", "cmn", "syllable");
        LyricInput::click(page, apply);
        QCOMPARE(applied.count(), 2);
        verifyTag("la42", "unknown", "unknown");
        verifyTag("hello", "eng", "word");
        verifyTag("skip", "eng", "filler");
        QVERIFY(FillLyric::TextTagger::tag({"skip"}, true).empty());
        QCOMPARE(appOptions->fillLyric()->customTaggerRules.first().ruleId, savedRuleId);
        const int last = list->property("count").toInt() - 1;
        QQuickItem *row = nullptr;
        QTRY_VERIFY(row = lyricRuleRow(list, last));
        QCOMPARE(row->property("ruleName").toString(), QStringLiteral("eng"));
        auto *enabled = lyricRuleControl(row, QStringLiteral("lyricRuleEnabled"));
        QVERIFY(enabled && enabled->property("checked").toBool());
        LyricInput::click(page, enabled);
        verifyTag("hello", "eng", "word");
        LyricInput::click(page, apply);
        QCOMPARE(applied.count(), 3);
        verifyTag("hello", "unknown", "unknown");
        const auto saved = savedTaggers();
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.first().toObject().value(QStringLiteral("language")).toString(),
                 QStringLiteral("eng"));
        QVERIFY(!saved.first().toObject().value(QStringLiteral("enabled")).toBool());
        auto *cancel = buttonWithText(dialog, LyricDialog::tr("&Cancel"));
        QVERIFY(cancel);
        QTest::mouseClick(cancel, Qt::LeftButton);
    }

    LyricDialog reopened(singingClip, notes, singingClip->singerIdentifier(),
                         fixtureLanguageContext());
    openTaggerPage(reopened);
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<FillLyric::TaggerConfigTab *>();
    auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
    QVERIFY(page && list);
    selectEndRule(*page, Qt::Key_End);
    if (QTest::currentTestFailed())
        return;
    auto *row = lyricRuleRow(list, list->property("currentIndex").toInt());
    QVERIFY(row);
    QCOMPARE(row->property("ruleName").toString(), QStringLiteral("eng"));
    auto *language = lyricRuleControl(page, QStringLiteral("taggerRuleLanguage"));
    auto *tag = lyricRuleControl(page, QStringLiteral("taggerEntryTag0"));
    auto *pattern = lyricRuleControl(page, QStringLiteral("taggerEntryValues0"));
    auto *entryType = lyricRuleControl(page, QStringLiteral("taggerEntryType1"));
    auto *discard = lyricRuleControl(page, QStringLiteral("taggerEntryDiscard1"));
    QVERIFY(language && tag && pattern);
    QCOMPARE(language->property("text").toString(), QStringLiteral("eng"));
    QCOMPARE(tag->property("text").toString(), QStringLiteral("word"));
    QCOMPARE(pattern->property("text").toString(), QStringLiteral("^hello$"));
    QVERIFY(entryType && discard);
    QCOMPARE(entryType->property("currentText").toString(), QStringLiteral("array"));
    QVERIFY(discard->property("checked").toBool());
    auto *enabled = lyricRuleControl(row, QStringLiteral("lyricRuleEnabled"));
    auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
    auto *remove = lyricRuleControl(page, QStringLiteral("removeLyricRule"));
    QVERIFY(enabled && apply && remove && remove->isEnabled());
    QVERIFY(!enabled->property("checked").toBool());
    LyricInput::click(page, enabled);
    LyricInput::click(page, apply);
    verifyTag("hello", "eng", "word");
    QVERIFY(FillLyric::TextTagger::tag({"skip"}, true).empty());
    QCOMPARE(appOptions->fillLyric()->customTaggerRules.first().ruleId, savedRuleId);
    LyricInput::click(page, lyricRuleControl(page, QStringLiteral("removeTaggerEntry1")));
    QVERIFY(FillLyric::TextTagger::tag({"skip"}, true).empty());
    LyricInput::click(page, apply);
    verifyTag("skip", "unknown", "unknown");
    LyricInput::click(page, remove);
    verifyTag("hello", "eng", "word");
    LyricInput::click(page, apply);
    verifyTag("hello", "unknown", "unknown");
    QVERIFY(appOptions->fillLyric()->customTaggerRules.isEmpty());
    QVERIFY(!savedConfiguration().isEmpty());
    QVERIFY(savedTaggers().isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
}

void ApplicationGuiTests::invalidTaggerRegexPreservesAppliedRules() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto engineOrder = currentEngineOrder();
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateFillLyric({}, original));
        FillLyric::TextTagger::setRuleOrder(engineOrder);
    });
    auto settings = original;
    isolateTaggers(settings);
    settings.customTaggerRules = {
        {
         .name = QStringLiteral("English words"),
         .language = QStringLiteral("eng"),
         .entries = {{.type = QStringLiteral("regex"),
                         .value = {QStringLiteral("^hello$")},
                         .tag = QStringLiteral("word")}},
         }
    };
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    const auto beforeSettings = runtime.settings().getSettings();
    QVERIFY(beforeSettings);
    const auto beforeFile = savedConfiguration();
    QVERIFY(!beforeFile.isEmpty());
    const auto before = runtime.documentVersion();
    const auto *beforeUndo = historyManager->nextUndoEntry();
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    {
        LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(),
                           fixtureLanguageContext());
        openTaggerPage(dialog);
        if (QTest::currentTestFailed())
            return;
        auto *page = dialog.findChild<FillLyric::TaggerConfigTab *>();
        auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
        QVERIFY(page && apply);
        selectEndRule(*page, Qt::Key_End);
        if (QTest::currentTestFailed())
            return;
        editRule(*page, QStringLiteral("cmn"), QStringLiteral("syllable"), QStringLiteral("["));
        if (QTest::currentTestFailed())
            return;
        QSignalSpy applied(page, &FillLyric::TaggerConfigTab::configChanged);
        bool dismissed = false;
        QTimer dismissError;
        dismissError.setSingleShot(true);
        connect(&dismissError, &QTimer::timeout, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            const auto closeOnFailure = qScopeGuard([&] {
                if (!dismissed && modal)
                    modal->reject();
            });
            QVERIFY(modal);
            QCOMPARE(modal->windowTitle(), FillLyric::TaggerConfigTab::tr("Invalid Regex"));
            auto *view = modal->findChild<QQuickWidget *>();
            auto *message = lyricRuleControl(view, QStringLiteral("lyricRuleWarningText"));
            QVERIFY(message);
            const auto text = message->property("text").toString();
            const auto expectedPrefix =
                FillLyric::TaggerConfigTab::tr("Rule \"%1\": regex error in \"%2\": %3")
                    .arg(QStringLiteral("cmn"), QStringLiteral("["), QString());
            QVERIFY2(text.startsWith(expectedPrefix), qPrintable(text));
            QVERIFY(!text.mid(expectedPrefix.size()).trimmed().isEmpty());
            LyricInput::click(view, lyricRuleControl(view, QStringLiteral("dismissLyricRuleWarning")));
            dismissed = !QTest::currentTestFailed();
        });
        dismissError.start(0);
        LyricInput::click(page, apply);
        dismissError.stop();
        QVERIFY(dismissed);
        QCOMPARE(applied.count(), 0);
        verifyTag("hello", "eng", "word");
        const auto afterSettings = runtime.settings().getSettings();
        QVERIFY(afterSettings);
        QCOMPARE(afterSettings.get().fillLyric, beforeSettings.get().fillLyric);
        QCOMPARE(savedConfiguration(), beforeFile);
        auto *cancel = buttonWithText(dialog, LyricDialog::tr("&Cancel"));
        QVERIFY(cancel);
        QTest::mouseClick(cancel, Qt::LeftButton);
    }
    LyricDialog reopened(singingClip, notes, singingClip->singerIdentifier(),
                         fixtureLanguageContext());
    openTaggerPage(reopened);
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<FillLyric::TaggerConfigTab *>();
    QVERIFY(page);
    selectEndRule(*page, Qt::Key_End);
    if (QTest::currentTestFailed())
        return;
    auto *language = lyricRuleControl(page, QStringLiteral("taggerRuleLanguage"));
    auto *pattern = lyricRuleControl(page, QStringLiteral("taggerEntryValues0"));
    QVERIFY(language && pattern);
    QCOMPARE(language->property("text").toString(), QStringLiteral("eng"));
    QCOMPARE(pattern->property("text").toString(), QStringLiteral("^hello$"));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
}
