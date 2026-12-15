#include "LevelMeterItem.h"

#include <lite/GUI/Utils/VolumeUtils.h>

void LevelMeterItem::bindTo(LevelMeterViewModel *model) {
    if (m_viewModel == model)
        return;
    if (m_viewModel)
        disconnect(m_viewModel, nullptr, this, nullptr);
    m_viewModel = model;
    if (model)
        connect(model, &QObject::destroyed, this, &LevelMeterItem::viewModelChanged);
    emit viewModelChanged();
}

QString LevelMeterItem::gainText(qreal linear) const {
    return VolumeUtils::gainText(VolumeUtils::linearTodB(linear));
}
