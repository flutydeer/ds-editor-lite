#include "DspxProjectConverterUi.h"

#include "Model/AppOptions/AppOptions.h"

#include <utility>

DspxParamConversionOptions dspxParamConversionOptionsFromSettings() {
    const auto *general = appOptions->general();
    return {
        .semantics = general->dspxParamSemantics,
        .autoDetectOnLoad = general->dspxParamAutoDetect,
    };
}

DspxProjectConverterUi::DspxProjectConverterUi(LoopSettings loopSettings,
                                               DspxParamConversionOptions paramOptions)
    : DspxProjectConverter(paramOptions), m_loopSettings(std::move(loopSettings)) {
}

void DspxProjectConverterUi::applyLoadedLoopSettings(const LoopSettings &loopSettings) {
    m_loopSettings = loopSettings;
}

LoopSettings DspxProjectConverterUi::loopSettingsToSave() const {
    return m_loopSettings;
}
