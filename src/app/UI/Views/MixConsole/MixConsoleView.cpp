#include "MixConsoleView.h"
#include "MixConsoleModel.h"
#include "MixerWheelInput.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/MixerSliderItem.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QApplication>
#include <QEvent>
#include <QQmlComponent>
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

MixConsoleView::MixConsoleView(QWidget *parent, Presentation presentation)
    : TabPanelPage(parent), m_model(new MixConsoleModel(this)) {
    // The widget must be in the layout for the window's initial show and pointer routing.
    if (presentation == Presentation::Widget)
        createStandalonePresentation();
    auto *engine = m_standalone ? m_standalone->engine() : &sharedEditorQmlEngine();
    QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/MixConsole.qml")));
    m_content = qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"channels", QVariant::fromValue(m_model)},
        {"controlFont", font()},
        {"masterBottomSpace", QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent)},
        {"colors", mixerColors()},
    }));
    if (!m_content)
        qFatal("%s", qPrintable(component.errorString()));
    m_content->setParent(this);
    connect(m_content, &QQuickItem::windowChanged, this, [this] {
        m_content->setProperty("sceneOffset", quickRenderWindowOffset(*m_content));
    });
    connect(m_content, &QQuickItem::visibleChanged, m_model, [this] {
        if (!m_content->isVisible())
            m_model->finishEditing();
    });
    if (m_standalone) {
        observeQuickWidgetOrigin(*m_standalone, *m_content, [this](QPointF offset) {
            if (m_content->window() == m_standalone->quickWindow())
                m_content->setProperty("sceneOffset", offset);
        });
        attachQuickContent(nullptr);
    }
    setMinimumHeight(sizeHint().height());
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &MixConsoleView::refreshStyle);
}

MixConsoleView::~MixConsoleView() { delete m_content; }

QSize MixConsoleView::sizeHint() const {
    if (!m_content)
        return {};
    return {qCeil(m_content->implicitWidth()) + 2, qCeil(m_content->implicitHeight()) + 2};
}

void MixConsoleView::createStandalonePresentation() {
    m_standalone = new QQuickWidget(this);
    m_standalone->setObjectName(QStringLiteral("mixConsoleScene"));
    m_standalone->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_standalone->setFocusPolicy(Qt::StrongFocus);
    // Cocoa delivers indirect trackpad gestures as wheel and native gesture events.
    if (QGuiApplication::platformName() != QStringLiteral("cocoa"))
        m_standalone->setAttribute(Qt::WA_AcceptTouchEvents);
    enableQuickWidgetDirectTouch(*m_standalone);
    m_standalone->setClearColor(Qt::transparent);
    auto *root = new QQuickItem;
    root->setParent(m_standalone);
    m_standalone->setContent({}, nullptr, root);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->addWidget(m_standalone);
    setFocusProxy(m_standalone);
}

void MixConsoleView::refreshStyle() {
    if (m_content) {
        m_content->setProperty("colors", mixerColors());
        m_content->setProperty("controlFont", font());
    }
}

void MixConsoleView::attachQuickContent(QQuickItem *slot) {
    const bool standalone = !slot && m_standalone;
    m_content->setProperty("contentInset", standalone ? 0 : 1);
    m_content->setParentItem(standalone ? m_standalone->rootObject() : slot);
    m_content->setVisible(slot || isVisible());
    if (m_standalone)
        m_standalone->setVisible(standalone);
}

void MixConsoleView::changeEvent(QEvent *event) {
    TabPanelPage::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        m_model->retranslate();
        if (auto *engine = m_content ? qmlEngine(m_content) : nullptr)
            engine->retranslate();
    } else if (event->type() == QEvent::FontChange) {
        refreshStyle();
    }
}

void MixConsoleView::hideEvent(QHideEvent *event) {
    if (m_standalone && m_content->parentItem() == m_standalone->rootObject())
        m_content->setVisible(false);
    TabPanelPage::hideEvent(event);
}

void MixConsoleView::showEvent(QShowEvent *event) {
    TabPanelPage::showEvent(event);
    if (m_standalone && m_content->parentItem() == m_standalone->rootObject())
        m_content->setVisible(true);
}
