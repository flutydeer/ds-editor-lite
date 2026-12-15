#include "tst_application_gui.h"
#include "../TestSupport/LyricRuleItems.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/FillLyric/Utils/TaggerRuleOrder.h"
#include "Modules/FillLyric/Utils/TextTagger.h"
#include "Modules/FillLyric/Views/TaggerConfigTab.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"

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
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QWindow>
#include <QtTest/QTest>

namespace {
    using TestSupport::lyricRuleControl;
    using TestSupport::lyricRuleRow;
    using TestSupport::clickLyricRuleControl;
    using TestSupport::typeLyricRuleText;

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
        dialog.requestActivate();
        QTRY_VERIFY(dialog.isActive());
        TestSupport::selectLyricRuleTab(dialog.formItem(), LyricDialog::tr("Tagger"));
        QQuickItem *page = nullptr;
        QTRY_VERIFY((page = lyricRuleControl(dialog.formItem(), QStringLiteral("TaggerConfigTab"))) &&
                    page->isVisible());
        // Switching from the compact lyric page expands this window to the right.
        // Keep both sides of the form in reach for the mouse interactions below.
        const auto workArea = dialog.screen()->availableGeometry();
        auto frame = dialog.frameGeometry();
        if (!workArea.contains(frame)) {
            frame.moveCenter(workArea.center());
            dialog.setFramePosition(frame.topLeft());
        }
    }

    void selectEndRule(QQuickItem &page, Qt::Key key) {
        auto *list = lyricRuleControl(&page, QStringLiteral("lyricRuleList"));
        QVERIFY(list && list->property("count").toInt() > 0);
        list->forceActiveFocus();
        QTest::keyClick(page.window(), key);
        QCOMPARE(list->property("currentIndex").toInt(),
                 key == Qt::Key_Home ? 0 : list->property("count").toInt() - 1);
    }

    void editRule(QQuickItem &page, const QString &language,
                  const QString &tag, const QString &pattern) {
        auto *languageField = lyricRuleControl(&page, QStringLiteral("taggerRuleLanguage"));
        auto *tagField = lyricRuleControl(&page, QStringLiteral("taggerEntryTag0"));
        auto *patternField = lyricRuleControl(&page, QStringLiteral("taggerEntryValues0"));
        QVERIFY(languageField && tagField && patternField);
        typeLyricRuleText(languageField, language);
        if (QTest::currentTestFailed())
            return;
        typeLyricRuleText(tagField, tag);
        if (QTest::currentTestFailed())
            return;
        typeLyricRuleText(patternField, pattern);
    }

    void chooseTaggerOption(QQuickItem &page, const QString &name, int index) {
        auto *choice = lyricRuleControl(&page, name);
        QVERIFY(choice && index >= 0);
        auto *indicator = choice->property("indicator").value<QQuickItem *>();
        QVERIFY(indicator);
        clickLyricRuleControl(indicator);
        if (QTest::currentTestFailed())
            return;
        auto *popup = choice->property("popup").value<QObject *>();
        QVERIFY(popup);
        auto *list = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(list);
        QQuickItem *option = nullptr;
        QTRY_VERIFY2(popup->property("opened").toBool() && (option = lyricRuleRow(list, index)),
                     qPrintable(name));
        QTest::mouseMove(option->window(), TestSupport::quickCenter(option));
        clickLyricRuleControl(option);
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
        auto *controller = dialog.findChild<FillLyric::TaggerConfigTab *>();
        auto *page = lyricRuleControl(dialog.formItem(), QStringLiteral("TaggerConfigTab"));
        auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
        auto *add = lyricRuleControl(page, QStringLiteral("addLyricRule"));
        auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
        auto *remove = lyricRuleControl(page, QStringLiteral("removeLyricRule"));
        QVERIFY(controller && page && list && add && apply && remove);
        selectEndRule(*page, Qt::Key_Home);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!remove->isEnabled());
        auto *builtin = lyricRuleControl(page, QStringLiteral("taggerBuiltinEntries"));
        QVERIFY(builtin && builtin->isVisible() && builtin->property("readOnly").toBool());
        QVERIFY(!builtin->property("text").toString().isEmpty());

        clickLyricRuleControl(add);
        auto *addEntry = lyricRuleControl(page, QStringLiteral("addTaggerEntry"));
        clickLyricRuleControl(addEntry);
        auto *defaultType = lyricRuleControl(page, QStringLiteral("taggerEntryType0"));
        QVERIFY(defaultType);
        QCOMPARE(defaultType->property("currentText").toString(), QStringLiteral("regex"));
        editRule(*page, QStringLiteral("cmn"), QStringLiteral("syllable"),
                 QStringLiteral("^la[0-9]+$"));
        if (QTest::currentTestFailed())
            return;
        verifyTag("la42", "unknown", "unknown");
        QVERIFY(appOptions->fillLyric()->customTaggerRules.isEmpty());
        QSignalSpy applied(controller, &FillLyric::TaggerConfigTab::configChanged);
        clickLyricRuleControl(apply);
        QCOMPARE(applied.count(), 1);
        verifyTag("la42", "cmn", "syllable");
        QCOMPARE(appOptions->fillLyric()->customTaggerRules.size(), 1);
        savedRuleId = appOptions->fillLyric()->customTaggerRules.first().ruleId;
        QVERIFY(!savedRuleId.isEmpty());

        const auto english = controller->knownLanguages().indexOf(QStringLiteral("eng"));
        chooseTaggerOption(*page, QStringLiteral("taggerRuleLanguageChoice"), static_cast<int>(english));
        typeLyricRuleText(lyricRuleControl(page, QStringLiteral("taggerEntryTag0")),
                             QStringLiteral("word"));
        typeLyricRuleText(lyricRuleControl(page, QStringLiteral("taggerEntryValues0")),
                             QStringLiteral("^hello$"));
        const auto *entryScroll = lyricRuleControl(page, QStringLiteral("taggerEntries"));
        QVERIFY(entryScroll);
        auto *viewport = entryScroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(viewport);
        const auto entryRevealed = [viewport](QQuickItem *field) {
            if (!field)
                return false;
            // A new field can be partly visible before the list finishes scrolling to it.
            TestSupport::polishQuickLayout(*field);
            const auto center = QRectF(QPointF(), field->size()).center();
            return !field->size().isEmpty() && viewport->property("atYEnd").toBool() &&
                   viewport->contains(viewport->mapFromItem(field, center));
        };
        clickLyricRuleControl(addEntry);
        auto *secondValues = lyricRuleControl(page, QStringLiteral("taggerEntryValues1"));
        QTRY_VERIFY(entryRevealed(secondValues));
        chooseTaggerOption(*page, QStringLiteral("taggerEntryType1"), 1);
        typeLyricRuleText(lyricRuleControl(page, QStringLiteral("taggerEntryTag1")),
                             QStringLiteral("filler"));
        typeLyricRuleText(secondValues, QStringLiteral("skip"));
        clickLyricRuleControl(lyricRuleControl(page, QStringLiteral("taggerEntryDiscard1")));
        if (QTest::currentTestFailed())
            return;
        clickLyricRuleControl(addEntry);
        clickLyricRuleControl(addEntry);
        QQuickItem *lastValues = nullptr;
        QTRY_VERIFY2(
            entryRevealed(lastValues = lyricRuleControl(page, QStringLiteral("taggerEntryValues3"))),
            qPrintable(QStringLiteral("Last values field: %1, scroll offset %2 of %3")
                           .arg(lastValues ? QStringLiteral("present") : QStringLiteral("missing"))
                           .arg(viewport->property("contentY").toReal())
                           .arg(viewport->property("contentHeight").toReal() - viewport->height())));
        typeLyricRuleText(lastValues, QStringLiteral("ignored without a tag"));
        if (QTest::currentTestFailed())
            return;
        verifyTag("la42", "cmn", "syllable");
        clickLyricRuleControl(apply);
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
        clickLyricRuleControl(enabled);
        verifyTag("hello", "eng", "word");
        clickLyricRuleControl(apply);
        QCOMPARE(applied.count(), 3);
        verifyTag("hello", "unknown", "unknown");
        const auto saved = savedTaggers();
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.first().toObject().value(QStringLiteral("language")).toString(),
                 QStringLiteral("eng"));
        QVERIFY(!saved.first().toObject().value(QStringLiteral("enabled")).toBool());
        QVERIFY(TestSupport::clickDialogButton(dialog, LyricDialog::tr("&Cancel").remove(u'&')));
    }

    LyricDialog reopened(singingClip, notes, singingClip->singerIdentifier(),
                         fixtureLanguageContext());
    openTaggerPage(reopened);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(reopened.size(), reopened.size().expandedTo(reopened.minimumSize()));
    auto *page = lyricRuleControl(reopened.formItem(), QStringLiteral("TaggerConfigTab"));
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
    clickLyricRuleControl(enabled);
    clickLyricRuleControl(apply);
    verifyTag("hello", "eng", "word");
    QVERIFY(FillLyric::TextTagger::tag({"skip"}, true).empty());
    QCOMPARE(appOptions->fillLyric()->customTaggerRules.first().ruleId, savedRuleId);
    auto *removeEntry = lyricRuleControl(page, QStringLiteral("removeTaggerEntry1"));
    auto *entryScroll = lyricRuleControl(page, QStringLiteral("taggerEntries"));
    QVERIFY(removeEntry && entryScroll);
    auto *viewport = entryScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(viewport);
    const auto entryButtonInView = [&] {
        return viewport->contains(viewport->mapFromItem(removeEntry,
                                                        removeEntry->boundingRect().center()));
    };
    if (!entryButtonInView()) {
        QTest::wheelEvent(&reopened, TestSupport::quickCenter(viewport), {0, -480});
        QTRY_VERIFY(entryButtonInView());
    }
    clickLyricRuleControl(removeEntry);
    QVERIFY(FillLyric::TextTagger::tag({"skip"}, true).empty());
    clickLyricRuleControl(apply);
    verifyTag("skip", "unknown", "unknown");
    clickLyricRuleControl(remove);
    verifyTag("hello", "eng", "word");
    clickLyricRuleControl(apply);
    verifyTag("hello", "unknown", "unknown");
    QVERIFY(appOptions->fillLyric()->customTaggerRules.isEmpty());
    QVERIFY(!savedConfiguration().isEmpty());
    QVERIFY(savedTaggers().isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);

    reopened.showMaximized();
    QTRY_COMPARE(reopened.windowState(), Qt::WindowMaximized);
    TestSupport::selectLyricRuleTab(reopened.formItem(), LyricDialog::tr("Lyric"));
    TestSupport::selectLyricRuleTab(reopened.formItem(), LyricDialog::tr("Tagger"));
    QCOMPARE(reopened.windowState(), Qt::WindowMaximized);
    reopened.showNormal();
    QTRY_COMPARE(reopened.windowState(), Qt::WindowNoState);
    QCOMPARE(reopened.size(), reopened.size().expandedTo(reopened.minimumSize()));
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
        auto *controller = dialog.findChild<FillLyric::TaggerConfigTab *>();
        auto *page = lyricRuleControl(dialog.formItem(), QStringLiteral("TaggerConfigTab"));
        auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
        QVERIFY(controller && page && apply);
        selectEndRule(*page, Qt::Key_End);
        if (QTest::currentTestFailed())
            return;
        editRule(*page, QStringLiteral("cmn"), QStringLiteral("syllable"), QStringLiteral("["));
        if (QTest::currentTestFailed())
            return;
        QSignalSpy applied(controller, &FillLyric::TaggerConfigTab::configChanged);
        bool dismissed = false;
        TestSupport::ModalDialogResponse<QuickFormDialog> dismissError([&](QuickFormDialog &modal) {
            QCOMPARE(modal.transientParent(), &dialog);
            QCOMPARE(modal.title(), FillLyric::TaggerConfigTab::tr("Invalid Regex"));
            auto *message = lyricRuleControl(modal.formItem(), QStringLiteral("lyricRuleWarningText"));
            QVERIFY(message);
            const auto text = message->property("text").toString();
            const auto expectedPrefix =
                FillLyric::TaggerConfigTab::tr("Rule \"%1\": regex error in \"%2\": %3")
                    .arg(QStringLiteral("cmn"), QStringLiteral("["), QString());
            QVERIFY2(text.startsWith(expectedPrefix), qPrintable(text));
            QVERIFY(!text.mid(expectedPrefix.size()).trimmed().isEmpty());
            clickLyricRuleControl(lyricRuleControl(modal.formItem(),
                                                    QStringLiteral("dismissLyricRuleWarning")));
            dismissed = !QTest::currentTestFailed();
        }, [](const QuickFormDialog &modal) {
            return modal.objectName() == QStringLiteral("lyricRuleWarning");
        });
        clickLyricRuleControl(apply);
        QVERIFY(dismissed);
        QCOMPARE(applied.count(), 0);
        verifyTag("hello", "eng", "word");
        const auto afterSettings = runtime.settings().getSettings();
        QVERIFY(afterSettings);
        QCOMPARE(afterSettings.get().fillLyric, beforeSettings.get().fillLyric);
        QCOMPARE(savedConfiguration(), beforeFile);
        QVERIFY(TestSupport::clickDialogButton(dialog, LyricDialog::tr("&Cancel").remove(u'&')));
    }
    LyricDialog reopened(singingClip, notes, singingClip->singerIdentifier(),
                         fixtureLanguageContext());
    openTaggerPage(reopened);
    if (QTest::currentTestFailed())
        return;
    auto *page = lyricRuleControl(reopened.formItem(), QStringLiteral("TaggerConfigTab"));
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
