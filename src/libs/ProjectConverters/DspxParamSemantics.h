#ifndef DSPXPARAMSEMANTICS_H
#define DSPXPARAMSEMANTICS_H

#include <lite/ProjectModel/AppModel/Params.h>

namespace opendspx {
    struct Model;
}

// Parameter values inside the editor keep their original integer scales.
// These modes only describe how values stored in a DSPX file are interpreted.
enum class DspxParamSemantics {
    Compatible,
    Standard,
};

struct DspxParamConversionOptions {
    DspxParamSemantics semantics = DspxParamSemantics::Standard;
    bool autoDetectOnLoad = true;
};

// Resolves the semantics used for a model being loaded. With auto-detection
// enabled, values outside the editor's parameter ranges select Standard and
// in-range values select Compatible. Without auto-detection the configured
// semantics are used as-is.
[[nodiscard]] DspxParamSemantics
    dspxParamLoadSemantics(const opendspx::Model &model,
                           const DspxParamConversionOptions &options);

[[nodiscard]] bool dspxParamValuesExceedLegacyRange(const opendspx::Model &model);

// Compatible conversion is the identity. Standard converts between DiffScope's
// normalized 0..8064000 file scale and the editor's internal integer scales.
[[nodiscard]] int dspxParamValueFromFile(int storedValue, ParamInfo::Name name,
                                         DspxParamSemantics semantics);
[[nodiscard]] int dspxParamValueToFile(int internalValue, ParamInfo::Name name,
                                       DspxParamSemantics semantics);

#endif // DSPXPARAMSEMANTICS_H
