#include "ParamEditorInfoArea.h"
#include "ParamValueAxis.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <QCoreApplication>
#include <QEvent>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <qqml.h>

static void registerParameterAxis() {
    qmlRegisterType<ParamValueAxis>("DsEditor.Parameters", 1, 0, "ParameterValueAxis");
}
Q_COREAPP_STARTUP_FUNCTION(registerParameterAxis)

ParamEditorInfoArea::ParamEditorInfoArea(QWidget *parent) : QQuickWidget(parent) {
    setFocusPolicy(Qt::NoFocus);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    const auto *theme = ThemeManager::instance();
    QQmlComponent component(engine(), QUrl(QStringLiteral("qrc:/ui/ParameterValueLabels.qml")));
    m_axis = qobject_cast<ParamValueAxis *>(component.createWithInitialProperties({
        {"panelColor", theme->semanticColor("surface.panel")              },
        {"textColor",  theme->semanticColor("control.foreground.disabled")},
        {"labelFont",  font()                                             }
    }));
    if (auto *axis = m_axis) {
        m_presentation = new QuickWidgetPresentation(*this, *axis);
        axis->setHostBackground(
            observeEmbeddedQuickWidgetBackground(*this, *axis, [this](QPointF origin) {
                setOrigin(m_presentation->isExternal() ? quickItemWindowOrigin(*m_axis) : origin);
            }));
    } else {
        qWarning() << component.errors();
    }
    connect(theme, &ThemeManager::themeChanged, this, &ParamEditorInfoArea::updateTheme);
}

void ParamEditorInfoArea::attachQuickPresentation(QQuickItem *slot) {
    if (m_presentation)
        m_presentation->attach(slot);
}

void ParamEditorInfoArea::syncQuickOrigin() {
    if (m_axis && m_presentation->isExternal())
        setOrigin(quickItemWindowOrigin(*m_axis));
}

void ParamEditorInfoArea::setOrigin(QPointF origin) {
    const auto *surface = m_axis->window();
    const qreal dpr = qreal(float(surface ? surface->effectiveDevicePixelRatio()
                                          : devicePixelRatioF()));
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

void ParamEditorInfoArea::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange && m_axis)
        m_axis->setProperty("labelFont", font());
}

void ParamEditorInfoArea::updateTheme() {
    if (auto *axis = m_axis) {
        const auto *theme = ThemeManager::instance();
        axis->setProperty("panelColor", theme->semanticColor("surface.panel"));
        axis->setProperty("textColor", theme->semanticColor("control.foreground.disabled"));
    }
}
