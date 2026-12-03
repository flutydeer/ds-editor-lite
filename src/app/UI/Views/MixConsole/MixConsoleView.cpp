#include "MixConsoleView.h"
#include "MixConsoleModel.h"
#include "MixerWheelInput.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/MixerSliderItem.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QApplication>
#include <QEvent>
#include <QQuickWidget>
#include <QQmlEngine>
#include <QStyle>
#include <QPointer>
#include <QWindow>
#include <QTouchEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <qqml.h>

namespace {
    // On Cocoa WA_AcceptTouchEvents at pointer entry subscribes the NSView to raw
    // trackpad contacts. Arm just a direct screen press, leaving scroll gestures native.
    class DirectMixerTouch final : public QObject {
    public:
        explicit DirectMixerTouch(QQuickWidget *scene) : QObject(scene), m_scene(scene) {
            qApp->installEventFilter(this);
        }

    private:
        bool eventFilter(QObject *watched, QEvent *event) override {
            if (event->type() != QEvent::TouchBegin || !m_scene)
                return false;
            if (watched == m_scene) {
                disarm();
                return false;
            }
            if (m_scene->testAttribute(Qt::WA_AcceptTouchEvents) || !m_scene->isVisible() ||
                watched != m_scene->window()->windowHandle())
                return false;
            const auto *touch = static_cast<QTouchEvent *>(event);
            if (touch->deviceType() != QInputDevice::DeviceType::TouchScreen || !touch->pointCount())
                return false;
            const auto point = m_scene->window()->mapFromGlobal(touch->points().constFirst().globalPosition());
            if (m_scene->window()->childAt(point) != m_scene)
                return false;
            m_armed = true;
            m_scene->setAttribute(Qt::WA_AcceptTouchEvents);
            // If a popup intercepts this press the scene will receive no TouchBegin.
            QTimer::singleShot(0, this, [this] { disarm(); });
            return false;
        }

        void disarm() {
            if (m_armed && m_scene) {
                m_scene->setAttribute(Qt::WA_AcceptTouchEvents, false);
                m_armed = false;
            }
        }

        QPointer<QQuickWidget> m_scene;
        bool m_armed = false;
    };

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
    new DirectMixerTouch(m_scene);
    m_scene->setClearColor(Qt::transparent);
    m_scene->setInitialProperties({
        {"channels",          QVariant::fromValue(m_model)                                  },
        {"controlFont",       font()                                                        },
        {"masterBottomSpace", QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent)},
        {"colors",            mixerColors()                                                 }
    });
    m_scene->setSource(QUrl(QStringLiteral("qrc:/ui/MixConsole.qml")));
    if (auto *root = m_scene->rootObject())
        observeQuickWidgetOrigin(
            *m_scene, *root, [root](QPointF origin) { root->setProperty("windowOrigin", origin); });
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
    if (auto *root = m_scene->rootObject()) {
        root->setProperty("colors", mixerColors());
        root->setProperty("controlFont", font());
    }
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
    m_model->finishEditing();
    if (auto *root = m_scene->rootObject())
        root->setVisible(false);
    TabPanelPage::hideEvent(event);
}

void MixConsoleView::showEvent(QShowEvent *event) {
    TabPanelPage::showEvent(event);
    if (auto *root = m_scene->rootObject())
        root->setVisible(true);
}
