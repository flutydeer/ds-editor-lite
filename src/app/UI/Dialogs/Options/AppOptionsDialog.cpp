#include "AppOptionsDialog.h"

#include <QEvent>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QPointer>
#include <QTimer>
#include <QShortcut>
#include "Model/AppOptions/AppOptions.h"

#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/AutomationWire/PublicToolContract.h>

#include "Pages/AppearancePage.h"
#include "Pages/AutomationPage.h"
#include "Pages/AudioPage.h"
#include "Pages/DeveloperPage.h"
#include "Pages/GeneralPage.h"
#include "Pages/InferencePage.h"
#include "Pages/MidiPage.h"
#include "UI/Dialogs/Base/Dialog.h"

namespace {
    constexpr int sidebarWidth = 176;

    class OptionsWindow final : public Dialog {
    public:
        explicit OptionsWindow(WindowDialogs::Owner parent)
            : Dialog(parent), panel(new AppOptionsDialog(this)) {
        }

        AppOptionsDialog *const panel;

        void done(int result) override {
            if (panel->finish())
                Dialog::done(result);
        }
    };
}

AppOptionsDialog::AppOptionsDialog(QWidget *parent, InferencePage::GpuDetector gpuDetector)
    : QQuickWidget(parent), m_gpuDetector(std::move(gpuDetector)) {
    for (const auto &contract : AutomationWire::publicToolContracts()) {
        if (contract.minimumControlLevel != AutomationWire::ControlLevel::L0)
            m_automationCustomPermissionOperationIds.append(contract.operationId);
    }
    setObjectName(QStringLiteral("AppOptionsDialog"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setMinimumWidth(sidebarWidth + 600);
    setFocusPolicy(Qt::StrongFocus);
    enableQuickWidgetDirectTouch(*this);
    m_pages.resize(pageNames().size());
    connect(appOptions, &AppOptions::optionsChanged, this, [this](AppOptionsGlobal::Option option) {
        if (option == AppOptionsGlobal::All || option == AppOptionsGlobal::Appearance)
            emit animationScaleChanged();
    });
    installEditorQuickIcons(*engine());
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    setInitialProperties({
        {"panel",        QVariant::fromValue(this)},
        {"sidebarWidth", sidebarWidth             }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        setClearColor(ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
        emit appearanceChanged();
    });
    setClearColor(ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
    setSource(QUrl(QStringLiteral("qrc:/ui/options/OptionsPanel.qml")));
    if (auto *root = rootObject())
        observeQuickWidgetOrigin(*this, *root,
                                 [root](QPointF at) { root->setProperty("windowOrigin", at); });
    auto *find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, this, [this] {
        setFocus(Qt::ShortcutFocusReason);
        if (auto *root = rootObject())
            QMetaObject::invokeMethod(root, "openSearch");
    });
    window()->setWindowTitle(tr("Options"));
}

AppOptionsDialog::~AppOptionsDialog() {
    setSource({});
}

void AppOptionsDialog::focusChoice(QQuickItem *choice) {
    if (auto *owner = window()->windowHandle(); owner && owner != QGuiApplication::focusWindow())
        owner->requestActivate();
    setFocus(Qt::PopupFocusReason);
    if (choice)
        choice->forceActiveFocus(Qt::PopupFocusReason);
}

void AppOptionsDialog::choiceClosed(QQuickItem *content) {
    const QPointer<QQuickWindow> popup = content ? content->window() : nullptr;
    QTimer::singleShot(0, this, [this, popup] {
        if (popup && !popup->isVisible() && QGuiApplication::focusWindow() == popup &&
            window()->isActiveWindow() && window()->windowHandle())
            window()->windowHandle()->requestActivate();
    });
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
                                            WindowDialogs::Owner parent) {
    auto *dialog = new OptionsWindow(parent);
    auto *panel = dialog->panel;
    panel->selectOption(option);

    dialog->setModal(true);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    // The Dialog base leaves a 12px inset around the body; the options layout
    // is flush by design (sidebar owns its background, pages carry their own
    // 16px content margins), so drop it here.
    dialog->body()->setContentsMargins({});
    const auto bodyLayout = new QHBoxLayout(dialog->body());
    bodyLayout->setContentsMargins({});
    bodyLayout->setSpacing(0);
    bodyLayout->addWidget(panel);

    dialog->resize(900, 600);
    dialog->show();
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

void AppOptionsDialog::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        window()->setWindowTitle(tr("Options"));
        emit pageNamesChanged();
        for (auto *page : m_pages) {
            if (page)
                emit page->labelsChanged();
        }
        engine()->retranslate();
    } else if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange) {
        emit appearanceChanged();
    }
}

bool AppOptionsDialog::moveFormFocus(bool forward) {
    auto *current = quickWindow() ? quickWindow()->activeFocusItem() : nullptr;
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
    visit(visit, rootObject());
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
    }
    return QQuickWidget::event(event);
}

void AppOptionsDialog::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && rootObject()) {
        bool dismissed = false;
        QMetaObject::invokeMethod(rootObject(), "dismissTransient", Q_RETURN_ARG(bool, dismissed));
        if (dismissed) {
            event->accept();
            return;
        }
        if (auto *dialog = qobject_cast<QDialog *>(window())) {
            dialog->reject();
            event->accept();
            return;
        }
    }
    QQuickWidget::keyPressEvent(event);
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
        QQuickWidget::closeEvent(event);
    else
        event->ignore();
}

void AppOptionsDialog::showEvent(QShowEvent *event) {
    if (m_currentPage < 0)
        setCurrentPage(0);
    QQuickWidget::showEvent(event);
}
