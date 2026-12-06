#include "AppOptionsDialog.h"

#include <QApplication>
#include <QEvent>
#include <QCloseEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QShortcut>
#include <QStyle>
#include <QStyleOption>
#include "Model/AppOptions/AppOptions.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/AutomationWire/PublicToolContract.h>

#include "Pages/AppearancePage.h"
#include "Pages/AutomationPage.h"
#include "Pages/AudioPage.h"
#include "Pages/DeveloperPage.h"
#include "Pages/GeneralPage.h"
#include "Pages/InferencePage.h"
#include "Pages/MidiPage.h"

namespace {
    constexpr int sidebarWidth = 176;
}

AppOptionsDialog::AppOptionsDialog(WindowDialogs::Owner owner, InferencePage::GpuDetector gpuDetector)
    : QuickDialogWindow(owner), m_gpuDetector(std::move(gpuDetector)) {
    for (const auto &contract : AutomationWire::publicToolContracts()) {
        if (contract.minimumControlLevel != AutomationWire::ControlLevel::L0)
            m_automationCustomPermissionOperationIds.append(contract.operationId);
    }
    setObjectName(QStringLiteral("AppOptionsDialog"));
    setMinimumWidth(sidebarWidth + 600);
    m_pages.resize(pageNames().size());
    connect(appOptions, &AppOptions::optionsChanged, this, [this](AppOptionsGlobal::Option option) {
        if (option == AppOptionsGlobal::All || option == AppOptionsGlobal::Appearance)
            emit animationScaleChanged();
    });
    setBodySource(QUrl(QStringLiteral("qrc:/ui/options/OptionsPanel.qml")), {
        {"panel",        QVariant::fromValue(this)},
        {"sidebarWidth", sidebarWidth             }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &AppOptionsDialog::appearanceChanged);
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, [this] {
        if (auto *root = bodyItem())
            QMetaObject::invokeMethod(root, "openSearch");
    });
    setTitle(tr("Options"));
}

AppOptionsDialog::~AppOptionsDialog() {
    setBodySource({});
}

QVariantList AppOptionsDialog::nativePages() const {
    QVariantList pages;
    for (auto *page : m_pages)
        pages.append(QVariant::fromValue<QObject *>(page));
    return pages;
}

QStringList AppOptionsDialog::pageNames() const {
    return {tr("General"),          tr("Audio"),     tr("MIDI"),
            tr("Appearance"),       tr("Inference"), tr("Automation"),
            tr("Developer Options")};
}

qreal AppOptionsDialog::animationScale() const {
    const auto *settings = appOptions->appearance();
    return settings->animationEnabled ? settings->animationTimeScale : 0;
}

QFont AppOptionsDialog::controlFont() const {
    return QGuiApplication::font();
}

int AppOptionsDialog::categoryContentHeight(const QString &text, const QFont &font,
                                           const int iconSize) const {
    QStyleOptionViewItem item;
    item.features = QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration;
    item.state = QStyle::State_Enabled;
    item.font = font;
    item.fontMetrics = QFontMetrics(font);
    item.text = text;
    item.decorationSize = QSize(iconSize, iconSize);
    return QApplication::style()->sizeFromContents(QStyle::CT_ItemViewItem, &item, {}).height();
}

QVariantMap AppOptionsDialog::colors() const {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto key : {"slider.track.inactive",
                           "slider.track.active",
                           "slider.thumb.fill",
                           "slider.thumb.border",
                           "surface.raised",
                           "text.emphasis",
                           "icon.secondary",
                           "control.border.hover",
                           "control.border.pressed",
                           "surface.window",
                           "surface.input",
                           "surface.sidebar",
                           "surface.panel",
                           "surface.popup",
                           "tooltip.background",
                           "tooltip.border",
                           "tooltip.text",
                           "scrollbar.handle",
                           "scrollbar.handleHover",
                           "scrollbar.handlePressed",
                           "text.primary",
                           "text.secondary",
                           "text.accent",
                           "accent.subtle",
                           "accent.default",
                           "selection.fill",
                           "control.fill.default",
                           "control.fill.hover",
                           "control.fill.pressed",
                           "control.fill.disabled",
                           "control.foreground.disabled",
                           "control.border.default",
                           "control.foreground.default",
                           "control.foreground.pressed",
                           "switch.trackOn.disabled",
                           "switch.trackOff.disabled",
                           "switch.thumbOn.disabled",
                           "switch.thumbOff.disabled",
                           "switch.trackOn",
                           "switch.trackOff",
                           "switch.thumbOn",
                           "switch.thumbOff",
                           "border.subtle",
                           "status.error",
                           "border.strong",
                           "selection.textFill",
                           "selection.text",
                           "control.border.focus"})
        result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    return result;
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
    if (index < 0 || index >= m_pages.size() || m_currentPage == index)
        return;
    ensurePage(index);
    m_currentPage = index;
    emit currentPageChanged();
}

OptionPageModel *AppOptionsDialog::ensurePage(const int index) {
    if (index < 0 || index >= m_pages.size())
        return nullptr;
    if (m_pages.at(index))
        return m_pages.at(index);

    OptionPageModel *page = nullptr;
    switch (static_cast<AppOptionsGlobal::Option>(index + 1)) {
        case AppOptionsGlobal::General:
            page = new GeneralPage(this);
            break;
        case AppOptionsGlobal::Appearance:
            page = new AppearancePage(this);
            break;
        case AppOptionsGlobal::Audio:
            page = new AudioPage(this);
            break;
        case AppOptionsGlobal::Midi:
            page = new MidiPage(this);
            break;
        case AppOptionsGlobal::Inference:
            page = new InferencePage(this, std::move(m_gpuDetector));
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
            return nullptr;
    }

    m_pages[index] = page;
    return page;
}

void AppOptionsDialog::selectOption(const AppOptionsGlobal::Option option) {
    setCurrentPage(option >= 1 ? option - 1 : 0);
}

void AppOptionsDialog::setAutomationCustomPermissionOperationIds(QStringList operationIds) {
    m_automationCustomPermissionOperationIds = std::move(operationIds);
    const auto pageIndex = static_cast<int>(AppOptionsGlobal::Automation) - 1;
    if (pageIndex < 0 || pageIndex >= m_pages.size())
        return;
    if (auto *page = qobject_cast<AutomationPage *>(m_pages.at(pageIndex)))
        page->setCustomPermissionOperationIds(m_automationCustomPermissionOperationIds);
}

bool AppOptionsDialog::moveFormFocus(bool forward) {
    auto *current = activeFocusItem();
    while (current && !current->property("settingsTabStop").toBool())
        current = current->parentItem();
    if (!current)
        return false;
    auto *popup = current->property("popup").value<QObject *>();
    if (popup && popup->property("visible").toBool())
        return false;

    QList<QQuickItem *> stops;
    const auto visit = [&](const auto &visit, QQuickItem *item) -> void {
        if (!item || !item->isVisible() || !item->isEnabled())
            return;
        if (item->property("settingsTabStop").toBool()) {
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
            bool dismissed = false;
            QMetaObject::invokeMethod(bodyItem(), "dismissTransient", Q_RETURN_ARG(bool, dismissed));
            if (!dismissed)
                close();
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
        setCurrentPage(0);
    QuickDialogWindow::showEvent(event);
}
