#include "AppOptionsDialog.h"
#include "Automation/EditorAutomationRuntimeStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Quick/DialogFocus.h"

#include <QEvent>
#include <QCloseEvent>
#include <QDynamicPropertyChangeEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QShortcut>
#include <iterator>
#include <utility>
#include "Model/AppOptions/AppOptions.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/AutomationWire/PublicToolContract.h>
#include <QMCore/qmsystem.h>

#include "Pages/AutomationPage.h"
#include "Pages/AudioPage.h"
#include "Pages/DeveloperPage.h"
#include "Pages/EditorPage.h"
#include "Pages/FileDataPage.h"
#include "Pages/GeneralPage.h"
#include "Pages/InferencePage.h"
#include "Pages/MidiPage.h"

namespace {
    constexpr int sidebarWidth = 176;

    struct PageDescriptor {
        AppOptionsGlobal::Option option;
        const char *title;
        const char *icon;
        const char *source;
    };

    constexpr PageDescriptor pages[] = {
        {AppOptionsGlobal::General, QT_TRANSLATE_NOOP("AppOptionsDialog", "General"),
         "settings_20_regular", "GeneralSettings.qml"},
        {AppOptionsGlobal::Editor, QT_TRANSLATE_NOOP("AppOptionsDialog", "Edit"),
         "edit_20_regular", "EditorSettings.qml"},
        {AppOptionsGlobal::Audio, QT_TRANSLATE_NOOP("AppOptionsDialog", "Audio"),
         "speaker_2_20_regular", "AudioSettings.qml"},
        {AppOptionsGlobal::Midi, QT_TRANSLATE_NOOP("AppOptionsDialog", "MIDI"),
         "midi_20_regular", "MidiSettings.qml"},
        {AppOptionsGlobal::Inference, QT_TRANSLATE_NOOP("AppOptionsDialog", "Inference"),
         "sparkle_20_regular", "InferenceSettings.qml"},
        {AppOptionsGlobal::FileData, QT_TRANSLATE_NOOP("AppOptionsDialog", "Files and Data"),
         "folder_20_regular", "FileDataSettings.qml"},
        {AppOptionsGlobal::Automation, QT_TRANSLATE_NOOP("AppOptionsDialog", "Automation"),
         "flow_20_regular", "AutomationSettings.qml"},
        {AppOptionsGlobal::DeveloperOptions,
         QT_TRANSLATE_NOOP("AppOptionsDialog", "Developer Options"),
         "code_20_regular", "DeveloperSettings.qml"},
    };
}

AppOptionsDialog::AppOptionsDialog(WindowDialogs::Owner owner, OptionPageInputs inputs)
    : QuickDialogWindow(owner), m_inputs(std::move(inputs)) {
    for (const auto &contract : AutomationWire::publicToolContracts()) {
        if (contract.minimumControlLevel != AutomationWire::ControlLevel::L0)
            m_automationCustomPermissionOperationIds.append(contract.operationId);
    }
    setObjectName(QStringLiteral("AppOptionsDialog"));
    setMinimumWidth(sidebarWidth + 600);
    m_pages.resize(std::size(pages));
    connect(appOptions, &AppOptions::optionsChanged, this, [this](AppOptionsGlobal::Option option) {
        if (option == AppOptionsGlobal::All || option == AppOptionsGlobal::Appearance)
            emit animationScaleChanged();
        if (option == AppOptionsGlobal::All || option == AppOptionsGlobal::Inference)
            emit gpuRowVisibleChanged();
    });
    qApp->installEventFilter(this);
    setBodySource(QUrl(QStringLiteral("qrc:/ui/options/OptionsPanel.qml")), {
        {"panel",        QVariant::fromValue(this)},
        {"sidebarWidth", sidebarWidth             }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &AppOptionsDialog::appearanceChanged);
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, &AppOptionsDialog::searchRequested);
    setTitle(tr("Options"));
}

AppOptionsDialog::~AppOptionsDialog() {
    setBodySource({});
}

QList<QObject *> AppOptionsDialog::nativePages() const {
    return {m_pages.cbegin(), m_pages.cend()};
}

QStringList AppOptionsDialog::pageNames() const {
    QStringList names;
    for (const auto &page : pages)
        names.append(tr(page.title));
    return names;
}

QString AppOptionsDialog::pageIcon(int index) const {
    return index >= 0 && index < m_pages.size() ? QString::fromLatin1(pages[index].icon)
                                                : QString();
}

QUrl AppOptionsDialog::pageSource(int index) const {
    if (index < 0 || index >= m_pages.size())
        return {};
    return QUrl(QStringLiteral("qrc:/ui/options/") + QLatin1StringView(pages[index].source));
}

int AppOptionsDialog::pageIndex(AppOptionsGlobal::Option option) {
    if (option == AppOptionsGlobal::Appearance)
        option = AppOptionsGlobal::General;
    for (int i = 0; i < std::ssize(pages); ++i) {
        if (pages[i].option == option)
            return i;
    }
    return -1;
}

AppOptionsGlobal::Option AppOptionsDialog::currentOption() const {
    return m_currentPage < 0 ? AppOptionsGlobal::All : pages[m_currentPage].option;
}

qreal AppOptionsDialog::animationScale() const {
    const auto *settings = appOptions->appearance();
    return settings->animationEnabled ? settings->animationTimeScale : 0;
}

QString AppOptionsDialog::automationError() const {
    return qApp->property(Automation::AutomationRuntimeStatus::ErrorProperty).toString();
}

QString AppOptionsDialog::settingsWarning() const {
    switch (appOptions->loadStatus()) {
        case AppOptions::LoadStatus::UnsupportedVersion:
            return tr("These settings require a newer editor. To save changes, upgrade the editor "
                      "or move the settings file aside and restart.");
        case AppOptions::LoadStatus::Invalid:
        case AppOptions::LoadStatus::Unreadable:
            return tr("The settings file could not be read. To save changes, close the editor, "
                      "repair or move the file, then restart.");
        default:
            return {};
    }
}

void AppOptionsDialog::revealSettingsFile() const {
    QM::reveal(appOptions->configPath());
}

bool AppOptionsDialog::gpuRowVisible() const {
    return appOptions->inference()->executionProvider != QStringLiteral("CPU");
}

QFont AppOptionsDialog::controlFont() const {
    return QGuiApplication::font();
}

void AppOptionsDialog::showStandaloneDialog(const AppOptionsGlobal::Option option,
                                            WindowDialogs::Owner owner) {
    auto *dialog = new AppOptionsDialog(owner);
    dialog->selectOption(option);
    dialog->setModality(Qt::ApplicationModal);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    dialog->resize(900, 600);
    dialog->show();
    dialog->requestActivate();
}

void AppOptionsDialog::setCurrentPage(int index) {
    if (m_currentPage == index || !ensurePage(index))
        return;
    m_currentPage = index;
    emit currentPageChanged();
}

OptionPageModel *AppOptionsDialog::ensurePage(const int index) {
    if (index < 0 || index >= m_pages.size())
        return nullptr;
    if (m_pages.at(index))
        return m_pages.at(index);

    OptionPageModel *page = nullptr;
    switch (pages[index].option) {
        case AppOptionsGlobal::General:
            page = new GeneralPage(this, m_inputs.graphics);
            break;
        case AppOptionsGlobal::Editor:
            page = new EditorPage(this);
            break;
        case AppOptionsGlobal::Audio:
            page = new AudioPage(this);
            break;
        case AppOptionsGlobal::Midi:
            page = new MidiPage(this);
            break;
        case AppOptionsGlobal::Inference:
            page = new InferencePage(this, std::move(m_inputs.gpuDetector));
            break;
        case AppOptionsGlobal::FileData:
            page = new FileDataPage(this);
            break;
        case AppOptionsGlobal::Automation: {
            auto *automationPage = new AutomationPage(this);
            automationPage->setCustomPermissionOperationIds(
                m_automationCustomPermissionOperationIds);
            page = automationPage;
            break;
        }
        case AppOptionsGlobal::DeveloperOptions:
            page = new DeveloperPage(this);
            break;
        default:
            qWarning() << "Missing settings page controller for" << pages[index].option;
            return nullptr;
    }

    connect(page, &OptionPageModel::writeFailed, this,
            [this](const QString &title, const QString &message, bool modal) {
                if (!modal || !isVisible())
                    return;
                auto *dialog = new MessageDialog(title, message, this);
                dialog->setModality(Qt::WindowModal);
                dialog->addAccentButton(MessageDialog::standardButtonText("OK"),
                                        DialogCommand::Ok, DialogCommand::AcceptRole);
                connect(this, &QuickDialogWindow::closed, dialog, &MessageDialog::reject);
                connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
                dialog->show();
                dialog->requestActivate();
            });
    m_pages[index] = page;
    return page;
}

void AppOptionsDialog::selectOption(const AppOptionsGlobal::Option option) {
    const int index =
        pageIndex(option == AppOptionsGlobal::All ? AppOptionsGlobal::General : option);
    if (index < 0) {
        qWarning() << "Unknown settings page" << option;
        return;
    }
    setCurrentPage(index);
}

void AppOptionsDialog::setAutomationCustomPermissionOperationIds(QStringList operationIds) {
    m_automationCustomPermissionOperationIds = std::move(operationIds);
    const auto index = pageIndex(AppOptionsGlobal::Automation);
    if (auto *page = qobject_cast<AutomationPage *>(m_pages.value(index)))
        page->setCustomPermissionOperationIds(m_automationCustomPermissionOperationIds);
}

bool AppOptionsDialog::moveFormFocus(bool forward) {
    auto *current = activeFocusItem();
    const auto *focus = DialogFocus::of(current);
    while (current && (!focus || !focus->tabStop)) {
        current = current->parentItem();
        focus = DialogFocus::of(current);
    }
    if (!focus || focus->popupOpen)
        return false;

    QList<QQuickItem *> stops;
    const auto visit = [&](const auto &visit, QQuickItem *item) -> void {
        if (!item || !item->isVisible() || !item->isEnabled())
            return;
        if (const auto *entry = DialogFocus::of(item); entry && entry->tabStop) {
            stops.append(item);
            return;
        }
        for (auto *child : item->childItems())
            visit(visit, child);
    };
    visit(visit, bodyItem());
    const auto index = stops.indexOf(current);
    if (index < 0 || stops.size() < 2)
        return false;
    const auto next = (index + stops.size() + (forward ? 1 : -1)) % stops.size();
    stops.at(next)->forceActiveFocus(forward ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

bool AppOptionsDialog::event(QEvent *event) {
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) &&
            !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
            moveFormFocus(key->key() == Qt::Key_Tab &&
                          !key->modifiers().testFlag(Qt::ShiftModifier))) {
            event->accept();
            return true;
        }
        if (key->matches(QKeySequence::Cancel) && bodyItem()) {
            emit cancelRequested();
            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::LanguageChange) {
        setTitle(tr("Options"));
        emit pageNamesChanged();
        for (auto *page : m_pages) {
            if (page)
                emit page->labelsChanged();
        }
        engine()->retranslate();
    } else if (event->type() == QEvent::ApplicationFontChange ||
               event->type() == QEvent::ApplicationPaletteChange) {
        emit appearanceChanged();
    }
    return QuickDialogWindow::event(event);
}

bool AppOptionsDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange) {
        const auto property = static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName();
        if (property == Automation::AutomationRuntimeStatus::ErrorProperty)
            emit automationErrorChanged();
    }
    return QuickDialogWindow::eventFilter(watched, event);
}

bool AppOptionsDialog::finish() {
    for (qsizetype index = 0; index < m_pages.size(); ++index) {
        if (auto *model = m_pages.at(index); model && !model->finish()) {
            setCurrentPage(int(index));
            return false;
        }
    }
    return true;
}

void AppOptionsDialog::closeEvent(QCloseEvent *event) {
    if (finish())
        QuickDialogWindow::closeEvent(event);
    else
        event->ignore();
}

void AppOptionsDialog::showEvent(QShowEvent *event) {
    if (m_currentPage < 0)
        selectOption(AppOptionsGlobal::General);
    QuickDialogWindow::showEvent(event);
}
