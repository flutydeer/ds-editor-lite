#include "MixConsoleView.h"
#include "MixConsoleModel.h"
#include "MixerWheelInput.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/GUI/Controls/MixerSliderItem.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQmlEngine>
#include <QStyle>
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

MixConsoleView::MixConsoleView(QObject *parent)
    : TabPanelPage(parent), m_model(new MixConsoleModel(this)) {
    auto &engine = sharedEditorQmlEngine();
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/MixConsole.qml")));
    m_content = qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"channels", QVariant::fromValue(m_model)},
        {"controlFont", QGuiApplication::font()},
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
    connect(&engine, &EditorQmlEngine::languageChanged, m_model, &MixConsoleModel::retranslate);
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, &MixConsoleView::refreshStyle);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &MixConsoleView::refreshStyle);
}

MixConsoleView::~MixConsoleView() { delete m_content; }

QSize MixConsoleView::sizeHint() const {
    if (!m_content)
        return {};
    return {qCeil(m_content->implicitWidth()) + 2, qCeil(m_content->implicitHeight()) + 2};
}

void MixConsoleView::refreshStyle() {
    if (m_content) {
        m_content->setProperty("colors", mixerColors());
        m_content->setProperty("controlFont", QGuiApplication::font());
    }
}

void MixConsoleView::attachQuickContent(QQuickItem *slot) {
    m_content->setParentItem(slot);
    m_content->setVisible(slot != nullptr);
}
