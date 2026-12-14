#include "ParamEditorInfoArea.h"
#include "ParamValueAxis.h"
#include "../QuickSlotLayout.h"
#include "UI/Utils/EditorQmlEngine.h"

#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <QCoreApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <qqml.h>

static void registerParameterAxis() {
    qmlRegisterType<ParamValueAxis>("DsEditor.Parameters", 1, 0, "ParameterValueAxis");
}
Q_COREAPP_STARTUP_FUNCTION(registerParameterAxis)

ParamEditorInfoArea::ParamEditorInfoArea(QObject *parent) : QObject(parent) {
    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/ParameterValueLabels.qml")));
    m_axis = qobject_cast<ParamValueAxis *>(component.create());
    if (!m_axis)
        qFatal("%s", qPrintable(component.errorString()));
    m_axis->setParent(this);
}

void ParamEditorInfoArea::attachQuickPresentation(QQuickItem *slot) {
    fillQuickSlot(*m_axis, *slot);
}

void ParamEditorInfoArea::setParamProperties(const ParamProperties &properties) {
    m_axis->setValues(properties.valueToString(properties.maximum, true, 1),
                      properties.valueToString(properties.minimum, true, 1));
}

void ParamEditorInfoArea::clearParamProperties() {
    m_axis->setValues({}, {});
}
