#include "ParamEditorInfoArea.h"
#include "ParamValueAxis.h"
#include "UI/Utils/QuickWidgetOrigin.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <QCoreApplication>
#include <QEvent>
#include <QQuickItem>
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
    setInitialProperties({
        {"panelColor", theme->semanticColor("surface.panel")              },
        {"textColor",  theme->semanticColor("control.foreground.disabled")},
        {"labelFont",  font()                                             }
    });
    setSource(QUrl(QStringLiteral("qrc:/ui/ParameterValueLabels.qml")));
    if (auto *axis = qobject_cast<ParamValueAxis *>(rootObject())) {
        axis->setHostBackground(
            observeQuickWidgetBackground(*this, *axis, [this, axis](QPointF origin) {
                const qreal dpr = qreal(float(devicePixelRatioF()));
                const auto pixels = origin * dpr;
                axis->setProperty("pixelOffset", (pixels - QPointF(pixels.toPoint())) / dpr);
            }));
    }
    connect(theme, &ThemeManager::themeChanged, this, &ParamEditorInfoArea::updateTheme);
}

void ParamEditorInfoArea::setParamProperties(const ParamProperties &properties) {
    if (auto *axis = rootObject()) {
        axis->setProperty("upperValue", properties.valueToString(properties.maximum, true, 1));
        axis->setProperty("lowerValue", properties.valueToString(properties.minimum, true, 1));
    }
}

void ParamEditorInfoArea::clearParamProperties() {
    if (auto *axis = rootObject()) {
        axis->setProperty("upperValue", QString());
        axis->setProperty("lowerValue", QString());
    }
}

void ParamEditorInfoArea::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange && rootObject())
        rootObject()->setProperty("labelFont", font());
}

void ParamEditorInfoArea::updateTheme() {
    if (auto *axis = rootObject()) {
        const auto *theme = ThemeManager::instance();
        axis->setProperty("panelColor", theme->semanticColor("surface.panel"));
        axis->setProperty("textColor", theme->semanticColor("control.foreground.disabled"));
    }
}
