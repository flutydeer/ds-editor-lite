#include "ParamEditorInfoArea.h"
#include "ParamValueAxis.h"
#include "../QuickSlotLayout.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <qqml.h>

static void registerParameterAxis() {
    qmlRegisterType<ParamValueAxis>("DsEditor.Parameters", 1, 0, "ParameterValueAxis");
}
Q_COREAPP_STARTUP_FUNCTION(registerParameterAxis)

ParamEditorInfoArea::ParamEditorInfoArea(QObject *parent) : QObject(parent) {
    const auto *theme = ThemeManager::instance();
    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/ParameterValueLabels.qml")));
    m_axis = qobject_cast<ParamValueAxis *>(component.createWithInitialProperties({
        {"panelColor", theme->semanticColor("surface.panel")              },
        {"textColor",  theme->semanticColor("control.foreground.disabled")},
        {"labelFont",  QGuiApplication::font()                           }
    }));
    if (!m_axis)
        qFatal("%s", qPrintable(component.errorString()));
    m_axis->setParent(this);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this, [this] {
        m_axis->setProperty("labelFont", QGuiApplication::font());
    });
    connect(theme, &ThemeManager::themeChanged, this, &ParamEditorInfoArea::updateTheme);
}

void ParamEditorInfoArea::attachQuickPresentation(QQuickItem *slot) {
    fillQuickSlot(*m_axis, *slot);
}

void ParamEditorInfoArea::syncQuickOrigin() {
    if (m_axis->window())
        setOrigin(quickItemWindowOrigin(*m_axis));
}

void ParamEditorInfoArea::setOrigin(QPointF origin) {
    const auto *surface = m_axis->window();
    const qreal dpr = qreal(float(surface->effectiveDevicePixelRatio()));
    const auto pixels = origin * dpr;
    m_axis->setProperty("pixelOffset", (pixels - QPointF(pixels.toPoint())) / dpr);
}

void ParamEditorInfoArea::setParamProperties(const ParamProperties &properties) {
    if (auto *axis = m_axis) {
        axis->setProperty("upperValue", properties.valueToString(properties.maximum, true, 1));
        axis->setProperty("lowerValue", properties.valueToString(properties.minimum, true, 1));
    }
}

void ParamEditorInfoArea::clearParamProperties() {
    if (auto *axis = m_axis) {
        axis->setProperty("upperValue", QString());
        axis->setProperty("lowerValue", QString());
    }
}

void ParamEditorInfoArea::updateTheme() {
    if (auto *axis = m_axis) {
        const auto *theme = ThemeManager::instance();
        axis->setProperty("panelColor", theme->semanticColor("surface.panel"));
        axis->setProperty("textColor", theme->semanticColor("control.foreground.disabled"));
    }
}
