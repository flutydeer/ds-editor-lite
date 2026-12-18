#include "GeneralPage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "UI/Window/DocumentWindowManager.h"
#include <lite/GUI/Controls/CardView.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/DirSelector.h>
#include <lite/GUI/Controls/FileSelector.h>
#include <lite/GUI/Controls/LineEdit.h>
#include <lite/GUI/Controls/OptionListCard.h>
#include <lite/GUI/Controls/PathEditor.h>
#include <lite/GUI/Controls/SwitchButton.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Views/Common/LanguageComboBox.h"
#include "Global/AppOptionsGlobal.h"
#include "Utils/UiLanguageManager.h"

#include <QLabel>
#include <QListView>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QProcess>
#include <QSignalBlocker>

namespace {

    /// Record actual edits only; unchanged text must preserve concurrent settings updates.
    void recordDefaultLyricEdit(QMap<QString, QString> &pending, const QString &language,
                                const QString &text, const QString &displayed) {
        const auto edited = text.trimmed();
        if (edited == displayed) {
            pending.remove(language);
            return;
        }
        pending[language] = edited;
    }

}

GeneralPage::GeneralPage(QWidget *parent) : IOptionPage(parent) {
    initializePage();
}

bool GeneralPage::confirmDisablingAutoRecovery() {
    // Counts what removeAll() is about to delete, including backups hidden because the parser
    // could not read them: they are kept on purpose, so their loss needs the same confirmation.
    const auto pending = AutoRecover::storedBackupCount();
    if (pending > 0) {
        // Turning the switch off is the only place that throws backups away on the user's behalf,
        // so the confirmation names that consequence instead of asking a generic question.
        MessageDialog dialog(
            tr("Disable automatic recovery"),
            tr("Disabling automatic recovery deletes the %1 existing backup(s). Their unsaved "
               "content cannot be recovered.")
                .arg(pending),
            window());
        dialog.setProjectModal();
        dialog.addButton(tr("Cancel"), -1, QDialogButtonBox::RejectRole);
        dialog.addButton(tr("Disable and Delete"), 1, QDialogButtonBox::DestructiveRole);
        if (dialog.exec() != 1)
            return false;
    }
    // The dialog can only offer what still exists on disk, and a publication that is still
    // running must not put the deleted content back.
    if (auto *manager = DocumentWindowManager::instance()) {
        manager->dismissRecoveryDialog();
        manager->discardRecoveryBackups();
    }
    AutoRecover::removeAll();
    return true;
}

void GeneralPage::modifyOption() {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return;
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return;
    const auto previous = snapshot.get().general;
    auto settings = previous;
    settings.uiLanguage = m_cbUiLanguage->currentData().toString();
    settings.projectWindowMode =
        m_cbProjectWindow->currentData().value<AppOptionsGlobal::ProjectWindowMode>();
    settings.defaultSingingLanguage = m_cbDefaultSingingLanguage->currentLanguage();
    recordDefaultLyricEdit(m_pendingLyrics, settings.defaultSingingLanguage, m_leDefaultLyric->text(),
                           m_displayedLyric);
    // Apply only edited languages so concurrent automation changes are preserved.
    settings.defaultLyrics = previous.defaultLyrics;
    for (auto it = m_pendingLyrics.constBegin(); it != m_pendingLyrics.constEnd(); ++it) {
        if (it.value().isEmpty())
            settings.defaultLyrics.remove(it.key());
        else
            settings.defaultLyrics.insert(it.key(), it.value());
    }
    settings.noteAnalyzer = m_cbNoteAnalyzer->currentData().toString();
    settings.pitchAnalyzer = m_cbPitchAnalyzer->currentData().toString();
    settings.libreSvipPath = m_fsLibreSVIPPath->path();
    settings.drawParamWithFinger = m_swFingerDrawParam->value();
    settings.autoRecoveryEnabled = m_swAutoRecovery->value();
    if (previous.autoRecoveryEnabled && !settings.autoRecoveryEnabled &&
        !confirmDisablingAutoRecovery()) {
        const QSignalBlocker blocker(m_swAutoRecovery);
        m_swAutoRecovery->setValue(previous.autoRecoveryEnabled);
        return;
    }
    if (runtime->settings().updateGeneral({}, settings)) {
        m_pendingLyrics.clear();
        m_displayedLyric = m_leDefaultLyric->text();
        return;
    }

    m_pendingLyrics.clear();
    m_previousLanguage = previous.defaultSingingLanguage;
    const QSignalBlocker uiLanguage(m_cbUiLanguage);
    const QSignalBlocker projectWindow(m_cbProjectWindow);
    const QSignalBlocker singingLanguage(m_cbDefaultSingingLanguage);
    const QSignalBlocker lyric(m_leDefaultLyric);
    const QSignalBlocker noteAnalyzer(m_cbNoteAnalyzer);
    const QSignalBlocker pitchAnalyzer(m_cbPitchAnalyzer);
    const QSignalBlocker converterPath(m_fsLibreSVIPPath);
    const QSignalBlocker fingerDrawing(m_swFingerDrawParam);
    const QSignalBlocker autoRecovery(m_swAutoRecovery);
    m_cbUiLanguage->setCurrentIndex(m_cbUiLanguage->findData(previous.uiLanguage));
    m_cbProjectWindow->setCurrentIndex(
        m_cbProjectWindow->findData(QVariant::fromValue(previous.projectWindowMode)));
    m_cbDefaultSingingLanguage->setCurrentIndex(
        m_cbDefaultSingingLanguage->findData(previous.defaultSingingLanguage));
    m_leDefaultLyric->setText(
        appOptions->general()->defaultLyricForLanguage(previous.defaultSingingLanguage));
    m_displayedLyric = m_leDefaultLyric->text();
    m_cbNoteAnalyzer->setCurrentIndex(m_cbNoteAnalyzer->findData(previous.noteAnalyzer));
    m_cbPitchAnalyzer->setCurrentIndex(m_cbPitchAnalyzer->findData(previous.pitchAnalyzer));
    m_fsLibreSVIPPath->setPath(previous.libreSvipPath);
    m_swFingerDrawParam->setValue(previous.drawParamWithFinger);
    m_swAutoRecovery->setValue(previous.autoRecoveryEnabled);
}

QWidget *GeneralPage::createContentWidget() {
    const auto widget = new QWidget;
    const auto option = appOptions->general();

    m_cbUiLanguage = new ComboBox;
    m_cbUiLanguage->addItem(tr("Auto Detect"), UiLanguageManager::System);
    m_cbUiLanguage->addItem(QStringLiteral("English"), UiLanguageManager::English);
    m_cbUiLanguage->addItem(QStringLiteral("简体中文"), UiLanguageManager::SimplifiedChinese);
    const auto uiLanguageIndex = m_cbUiLanguage->findData(option->uiLanguage);
    m_cbUiLanguage->setCurrentIndex(uiLanguageIndex < 0 ? 0 : uiLanguageIndex);
    connect(m_cbUiLanguage, &ComboBox::currentIndexChanged, this, [this, option] {
        const auto previousLanguage = option->uiLanguage;
        modifyOption();
        if (previousLanguage == option->uiLanguage)
            return;
        if (const auto languageManager = UiLanguageManager::instance())
            languageManager->setPreference(option->uiLanguage);
    });

    const auto applicationCard = new OptionListCard(tr("Application"));
    applicationCard->addItem(tr("UI Language"), tr("Language used by the application interface"),
                             m_cbUiLanguage);
    using AppOptionsGlobal::ProjectWindowMode;
    m_cbProjectWindow = new ComboBox;
    m_cbProjectWindow->setObjectName(QStringLiteral("projectWindowMode"));
    m_cbProjectWindow->addItem(tr("Always Ask"), QVariant::fromValue(ProjectWindowMode::Ask));
    m_cbProjectWindow->addItem(tr("Current Window"),
                               QVariant::fromValue(ProjectWindowMode::CurrentWindow));
    m_cbProjectWindow->addItem(tr("New Window"), QVariant::fromValue(ProjectWindowMode::NewWindow));
    m_cbProjectWindow->setCurrentIndex(
        m_cbProjectWindow->findData(QVariant::fromValue(option->projectWindowMode)));
    connect(m_cbProjectWindow, &ComboBox::currentIndexChanged, this, &GeneralPage::modifyOption);
    applicationCard->addItem(tr("When creating or opening a project"), m_cbProjectWindow);

    m_swFingerDrawParam = new SwitchButton(option->drawParamWithFinger);
    connect(m_swFingerDrawParam, &SwitchButton::toggled, this, &GeneralPage::modifyOption);

    const auto penTouchCard = new OptionListCard(tr("Pen and Touch"));
    penTouchCard->addItem(
        tr("Draw parameters with finger"),
        tr("When off, a finger on the parameter panel or the piano roll's pitch tools only "
           "scrolls the timeline. Pen and mouse are unaffected."),
        m_swFingerDrawParam);

    const auto langKey = option->defaultSingingLanguage;
    m_cbDefaultSingingLanguage = new LanguageComboBox(langKey);
    m_previousLanguage = langKey;
    connect(m_cbDefaultSingingLanguage, &ComboBox::currentIndexChanged, this, [this]() {
        recordDefaultLyricEdit(m_pendingLyrics, m_previousLanguage, m_leDefaultLyric->text(),
                               m_displayedLyric);
        const auto newLang = m_cbDefaultSingingLanguage->currentLanguage();
        m_leDefaultLyric->setText(appOptions->general()->defaultLyricForLanguage(newLang));
        m_displayedLyric = m_leDefaultLyric->text();
        m_previousLanguage = newLang;
        modifyOption();
    });

    m_leDefaultLyric = new LineEdit;
    m_leDefaultLyric->setFixedWidth(80);
    m_leDefaultLyric->setText(option->defaultLyricForLanguage(langKey));
    m_displayedLyric = m_leDefaultLyric->text();
    connect(m_leDefaultLyric, &LineEdit::editingFinished, this, &GeneralPage::modifyOption);

    const auto singingCard = new OptionListCard(tr("Singing"));
    singingCard->addItem(
        tr("New Note Language"),
        tr("Preselected for notes created in the piano roll and when importing. It is not applied "
           "to existing notes, and a note stays unspecified when its singer cannot use it."),
        m_cbDefaultSingingLanguage);
    singingCard->addItem(tr("Default Lyric"),
                         tr("Placeholder lyric for new notes in the selected language."),
                         m_leDefaultLyric);

    m_packageSearchPaths = new PathEditor;
    m_packageSearchPaths->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_packageSearchPaths->setPaths(option->packageSearchPaths);
    connect(m_packageSearchPaths, &PathEditor::pathsChanged, this, [this]() {
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
            runtime->settings().setPackageSearchPaths({}, m_packageSearchPaths->paths());
    });

    auto packagePathsCard = new OptionsCard;
    const auto packagePathsLayout = new QHBoxLayout;
    packagePathsLayout->setContentsMargins(10, 10, 10, 10);
    packagePathsLayout->addWidget(m_packageSearchPaths, 0);
    packagePathsCard->card()->setLayout(packagePathsLayout);
    packagePathsCard->setTitle(tr("Package Search Paths (needs restart)"));
    packagePathsCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Keep a missing analyzer selection visible instead of silently selecting another analyzer.
    const auto fillAnalyzers = [this](ComboBox *box, const QString &interfaceName,
                                      const QString &chosen) {
        box->setMinimumWidth(480);
        box->addItem(tr("(none)"), QString());
        for (const auto &entry : SynthrtEngine::instance().analyzers(interfaceName)) {
            const auto reference = QString::fromStdString(entry.reference());
            box->addItem(QString::fromStdString(entry.name.text()) + QStringLiteral(" (") +
                             QString::fromStdString(entry.packageId) + QLatin1Char(')'),
                         reference);
        }
        auto index = box->findData(chosen);
        if (index < 0 && !chosen.isEmpty()) {
            box->addItem(tr("%1 (not installed)").arg(chosen), chosen);
            index = box->count() - 1;
        }
        box->setCurrentIndex(index < 0 ? 0 : index);
        connect(box, &ComboBox::currentIndexChanged, this, &GeneralPage::modifyOption);
    };

    m_cbNoteAnalyzer = new ComboBox;
    fillAnalyzers(m_cbNoteAnalyzer, lite::synthrt::noteContract(),
                  option->noteAnalyzer);
    m_cbPitchAnalyzer = new ComboBox;
    fillAnalyzers(m_cbPitchAnalyzer, lite::synthrt::f0Contract(),
                  option->pitchAnalyzer);
    m_fsLibreSVIPPath = new FileSelector;
    m_fsLibreSVIPPath->setMinimumWidth(480);
    m_fsLibreSVIPPath->setFilter(tr("Executable (*.exe)"));
    m_fsLibreSVIPPath->setPath(option->libreSVIPPath);
    connect(m_fsLibreSVIPPath, &FileSelector::pathChanged, this, &GeneralPage::modifyOption);

    const auto modelCard = new OptionListCard(tr("Model"));
    modelCard->addItem(tr("Note Analyzer"), m_cbNoteAnalyzer);
    modelCard->addItem(tr("Pitch Analyzer"), m_cbPitchAnalyzer);
    modelCard->addItem(tr("LibreSVIP Path"), m_fsLibreSVIPPath);

    m_swAutoRecovery = new SwitchButton(option->autoRecoveryEnabled);
    connect(m_swAutoRecovery, &SwitchButton::toggled, this, &GeneralPage::modifyOption);

    const auto recoveryCard = new OptionListCard(tr("Recovery"));
    recoveryCard->addItem(
        tr("Enable automatic recovery"),
        tr("Unsaved changes are backed up periodically and can be restored after the application "
           "closes unexpectedly."),
        m_swAutoRecovery);

    const auto mainLayout = new QVBoxLayout;
    mainLayout->addWidget(applicationCard);
    mainLayout->addWidget(penTouchCard);
    mainLayout->addWidget(singingCard);
    mainLayout->addWidget(packagePathsCard);
    mainLayout->addWidget(modelCard);
    mainLayout->addWidget(recoveryCard);
    mainLayout->addStretch();
    mainLayout->setContentsMargins({});

    widget->setLayout(mainLayout);
    widget->setContentsMargins({});
    return widget;
}
