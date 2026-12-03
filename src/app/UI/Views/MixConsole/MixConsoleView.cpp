#include "MixConsoleView.h"
#include "MixConsoleModel.h"
#include "MixerWheelInput.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"
#include <lite/GUI/Controls/MixerSliderItem.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QApplication>
#include <QEvent>
#include <QQuickWidget>
#include <QQmlEngine>
#include <QStyle>
#include <QVBoxLayout>
#include <qqml.h>

namespace {
    void registerMixer() {
        qmlRegisterUncreatableType<MixConsoleModel>("DsEditor.Mixer", 1, 0, "MixConsoleModel",
                                                    "Provided by the project");
        qmlRegisterUncreatableType<ChannelView>("DsEditor.Mixer", 1, 0, "MixerChannel",
                                                "Provided by the mix console");
        qmlRegisterType<MixerWheelInput>("DsEditor.Mixer", 1, 0, "MixerWheelInput");
        qmlRegisterType<MixerSliderItem>("DsEditor.Mixer", 1, 0, "MixerSliderItem");
    }

    QVariantMap mixerColors() {
        QVariantMap result;
        const auto *theme = ThemeManager::instance();
        for (const char *key : {"surface.panel",
                                "surface.sunken",
                                "surface.popup",
                                "border.subtle",
                                "text.primary",
                                "control.border.default",
                                "control.foreground.disabled",
                                "control.fill.default",
                                "control.fill.hover",
                                "control.fill.pressed",
                                "control.fill.disabled",
                                "button.mute.checked.foreground",
                                "button.mute.checked.fill",
                                "button.mute.checkedHover.fill",
                                "button.mute.checkedPressed.fill",
                                "button.solo.checked.foreground",
                                "button.solo.checked.fill",
                                "button.solo.checkedHover.fill",
                                "button.solo.checkedPressed.fill",
                                "mix.fader.trackInactive",
                                "mix.fader.thumbFill",
                                "mix.fader.thumbBorder",
                                "meter.dimmed",
                                "meter.clipped",
                                "meter.safe",
                                "meter.warning",
                                "meter.critical",
                                "meter.readout",
                                "meter.peakHold",
                                "meter.readoutBack",
                                "scrollbar.handle",
                                "scrollbar.handleHover",
                                "scrollbar.handlePressed"}) {
            const auto name = QString::fromLatin1(key);
            result.insert(name, theme->semanticColor(name));
        }
        return result;
    }
}
Q_COREAPP_STARTUP_FUNCTION(registerMixer)

QString MixConsoleView::tabId() const {
    return QStringLiteral("MixConsole");
}

QString MixConsoleView::tabName() const {
    return tr("Mix");
}

AppGlobal::PanelType MixConsoleView::panelType() const {
    return AppGlobal::Generic;
}

QWidget *MixConsoleView::toolBar() {
    return m_placeHolder;
}

QWidget *MixConsoleView::content() {
    return this;
}

bool MixConsoleView::isToolBarVisible() const {
    return true;
}

MixConsoleView::MixConsoleView(QWidget *parent)
    : TabPanelPage(parent), m_scene(new QQuickWidget(this)), m_model(new MixConsoleModel(this)),
      m_placeHolder(new QWidget(this)) {
    m_scene->setObjectName(QStringLiteral("mixConsoleScene"));
    m_scene->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_scene->setFocusPolicy(Qt::StrongFocus);
    // Cocoa delivers indirect trackpad gestures as wheel and native gesture events.
    if (QGuiApplication::platformName() != QStringLiteral("cocoa"))
        m_scene->setAttribute(Qt::WA_AcceptTouchEvents);
    enableQuickWidgetDirectTouch(*m_scene);
    m_scene->setClearColor(Qt::transparent);
    m_presentation = new QuickWidgetPresentation(*m_scene, QUrl(QStringLiteral("qrc:/ui/MixConsole.qml")), {
        {"channels",          QVariant::fromValue(m_model)                                  },
        {"controlFont",       font()                                                        },
        {"masterBottomSpace", QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent)},
        {"colors",            mixerColors()                                                 }
    });
    auto *root = m_presentation->content();
    observeQuickWidgetOrigin(*m_scene, *root, [scene = m_scene, root](QPointF offset) {
        if (root->window() == scene->quickWindow())
            root->setProperty("sceneOffset", offset);
    });
    connect(root, &QQuickItem::windowChanged, root, [root] {
        root->setProperty("sceneOffset", quickRenderWindowOffset(*root));
    });
    connect(root, &QQuickItem::visibleChanged, m_model, [root, model = m_model] {
        if (!root->isVisible())
            model->finishEditing();
    });
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->addWidget(m_scene);
    m_placeHolder->hide();
    setFocusProxy(m_scene);
    setMinimumHeight(320);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &MixConsoleView::refreshStyle);
}

void MixConsoleView::refreshStyle() {
    if (auto *root = m_presentation ? m_presentation->content() : nullptr) {
        root->setProperty("colors", mixerColors());
        root->setProperty("controlFont", font());
    }
}

void MixConsoleView::attachQuickContent(QQuickItem *slot) {
    m_presentation->attach(slot, slot ? QMarginsF(1, 1, 1, 1) : QMarginsF());
    m_presentation->content()->setVisible(slot || isVisible());
}

QQuickItem *MixConsoleView::quickContent() const {
    return m_presentation->content();
}

void MixConsoleView::changeEvent(QEvent *event) {
    TabPanelPage::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        m_model->retranslate();
        m_scene->engine()->retranslate();
    } else if (event->type() == QEvent::FontChange) {
        refreshStyle();
    }
}

void MixConsoleView::hideEvent(QHideEvent *event) {
    if (!m_presentation->isExternal())
        m_presentation->content()->setVisible(false);
    TabPanelPage::hideEvent(event);
}

void MixConsoleView::showEvent(QShowEvent *event) {
    TabPanelPage::showEvent(event);
    if (!m_presentation->isExternal())
        m_presentation->content()->setVisible(true);
}
