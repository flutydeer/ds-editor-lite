#include "AppOptionsDialog.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QPointer>
#include <QTimer>
#include <QShortcut>
#include <QStackedWidget>

#include "UI/Utils/QuickIconProvider.h"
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
}

AppOptionsDialog::AppOptionsDialog(QWidget *parent)
    : QQuickWidget(parent), m_pageContent(new QStackedWidget(this)) {
    for (const auto &contract : AutomationWire::publicToolContracts()) {
        if (contract.minimumControlLevel != AutomationWire::ControlLevel::L0)
            m_automationCustomPermissionOperationIds.append(contract.operationId);
    }
    setObjectName(QStringLiteral("AppOptionsDialog"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setMinimumWidth(sidebarWidth + 600);
    setFocusPolicy(Qt::StrongFocus);
    m_pages.resize(pageNames().size());
    m_pageContent->hide();
    installEditorQuickIcons(*engine());
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    setInitialProperties({
        {"panel",        QVariant::fromValue(this)},
        {"sidebarWidth", sidebarWidth             }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        setClearColor(ThemeManager::instance()->semanticColor(QStringLiteral("surface.input")));
        emit appearanceChanged();
    });
    setClearColor(ThemeManager::instance()->semanticColor(QStringLiteral("surface.input")));
    setSource(QUrl(QStringLiteral("qrc:/ui/options/OptionsPanel.qml")));
    if (auto *root = rootObject())
        observeQuickWidgetOrigin(*this, *root, [root](QPointF at) { root->setProperty("windowOrigin", at); });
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

QObject *AppOptionsDialog::appearancePage() const {
    return m_appearance;
}

QStringList AppOptionsDialog::pageNames() const {
    return {tr("General"),          tr("Audio"),     tr("MIDI"),
            tr("Appearance"),       tr("Inference"), tr("Automation"),
            tr("Developer Options")};
}

QVariantMap AppOptionsDialog::colors() const {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto key : {"surface.input",
                           "surface.sidebar",
                           "surface.panel",
                           "surface.popup",
                           "text.primary",
                           "text.secondary",
                           "text.accent",
                           "accent.subtle",
                           "accent.default",
                           "selection.fill",
                           "control.fill.default",
                           "control.fill.hover",
                           "control.border.default",
                           "control.foreground.default",
                           "switch.trackOn",
                           "switch.trackOff",
                           "switch.thumbOn",
                           "switch.thumbOff",
                           "border.subtle",
                           "status.error", "border.strong", "selection.textFill", "selection.text", "control.border.focus"})
        result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    return result;
}

void AppOptionsDialog::showStandaloneDialog(const AppOptionsGlobal::Option option,
                                            QWidget *parent) {
    auto *dialog = new Dialog(parent);
    auto *panel = new AppOptionsDialog(dialog);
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
    m_currentPage = index;
    if (index == int(AppOptionsGlobal::Appearance) - 1) {
        if (!m_appearance)
            m_appearance = new AppearancePage(this);
        m_pageContent->hide();
    } else if (auto *page = ensurePage(index)) {
        m_pageContent->setCurrentWidget(page);
        m_pageContent->show();
    }
    emit currentPageChanged();
}

IOptionPage *AppOptionsDialog::ensurePage(const int index) {
    if (index < 0 || index >= m_pages.size())
        return nullptr;
    if (m_pages.at(index))
        return m_pages.at(index);

    IOptionPage *page = nullptr;
    switch (static_cast<AppOptionsGlobal::Option>(index + 1)) {
        case AppOptionsGlobal::General:
            page = new GeneralPage;
            break;
        case AppOptionsGlobal::Audio:
            page = new AudioPage;
            break;
        case AppOptionsGlobal::Midi:
            page = new MidiPage;
            break;
        case AppOptionsGlobal::Inference:
            page = new InferencePage;
            break;
        case AppOptionsGlobal::Automation: {
            auto *automationPage = new AutomationPage;
            automationPage->setCustomPermissionOperationIds(
                m_automationCustomPermissionOperationIds);
            page = automationPage;
            break;
        }
        case AppOptionsGlobal::DeveloperOptions:
            page = new DeveloperPage;
            break;
        default:
            return nullptr;
    }

    m_pages[index] = page;
    m_pageContent->addWidget(page);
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
        if (m_appearance)
            emit m_appearance->labelsChanged();
        engine()->retranslate();
    } else if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange) {
        emit appearanceChanged();
    }
}

void AppOptionsDialog::resizeEvent(QResizeEvent *event) {
    QQuickWidget::resizeEvent(event);
    m_pageContent->setGeometry(sidebarWidth, 0, width() - sidebarWidth, height());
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

void AppOptionsDialog::showEvent(QShowEvent *event) {
    if (m_currentPage < 0)
        setCurrentPage(0);
    QQuickWidget::showEvent(event);
}
