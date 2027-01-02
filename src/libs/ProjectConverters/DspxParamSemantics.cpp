#include <lite/ProjectConverters/DspxParamSemantics.h>

#include <opendspx/anchornode.h>
#include <opendspx/clip.h>
#include <opendspx/model.h>
#include <opendspx/param.h>
#include <opendspx/paramcurveanchor.h>
#include <opendspx/paramcurvefree.h>
#include <opendspx/params.h>
#include <opendspx/singingclip.h>
#include <opendspx/track.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {
    constexpr double kStandardScale = 8064000.0;

    struct ParamKey {
        ParamInfo::Name name;
        const char *standardKey;
        const char *legacyKey;
    };

    constexpr std::array<ParamKey, 10> kParamKeys{{
        {ParamInfo::Pitch, "pitch", "pitch"},
        {ParamInfo::Expressiveness, "expressiveness", "expressiveness"},
        {ParamInfo::Energy, "energy", "energy"},
        {ParamInfo::Breathiness, "breathiness", "breathiness"},
        {ParamInfo::Voicing, "voicing", "voicing"},
        {ParamInfo::Tension, "tension", "tension"},
        {ParamInfo::MouthOpening, "mouth_opening", "mouthOpening"},
        {ParamInfo::Gender, "gender", "gender"},
        {ParamInfo::Velocity, "velocity", "velocity"},
        {ParamInfo::ToneShift, "tone_shift", "toneShift"},
    }};

    int roundedToInt(const double value) {
        return static_cast<int>(std::llround(value));
    }

    bool fitsLegacyRange(const ParamInfo::Name name, const int value) {
        const auto spec = ParamInfo::valueSpec(name);
        return value >= spec.minimum && value <= spec.maximum;
    }

    bool fitsLegacyRange(const opendspx::ParamCurve &curve, const ParamInfo::Name name) {
        if (curve.type == opendspx::ParamCurve::Type::Free) {
            const auto &freeCurve = static_cast<const opendspx::ParamCurveFree &>(curve);
            return std::ranges::all_of(freeCurve.values, [name](const int value) {
                return fitsLegacyRange(name, value);
            });
        }
        if (curve.type == opendspx::ParamCurve::Type::Anchor) {
            const auto &anchorCurve = static_cast<const opendspx::ParamCurveAnchor &>(curve);
            return std::ranges::all_of(anchorCurve.nodes, [name](const auto &node) {
                return fitsLegacyRange(name, node.y);
            });
        }
        return true;
    }

    bool fitsLegacyRange(const std::vector<opendspx::ParamCurveRef> &curves,
                         const ParamInfo::Name name) {
        return std::ranges::all_of(curves, [name](const auto &curve) {
            return !curve || fitsLegacyRange(*curve, name);
        });
    }

    bool fitsLegacyRange(const opendspx::Param &param, const ParamInfo::Name name) {
        return fitsLegacyRange(param.original, name) &&
               fitsLegacyRange(param.edited, name) &&
               fitsLegacyRange(param.transform, name);
    }
}

bool dspxParamValuesExceedLegacyRange(const opendspx::Model &model) {
    for (const auto &track : model.content.tracks) {
        for (const auto &clip : track.clips) {
            if (!clip || clip->type != opendspx::Clip::Type::Singing)
                continue;
            const auto singingClip = std::static_pointer_cast<opendspx::SingingClip>(clip);
            for (const auto &binding : kParamKeys) {
                for (const char *key : {binding.standardKey, binding.legacyKey}) {
                    const auto it = singingClip->params.find(key);
                    if (it != singingClip->params.end() &&
                        !fitsLegacyRange(it->second, binding.name))
                        return true;
                }
            }
        }
    }
    return false;
}

DspxParamSemantics dspxParamLoadSemantics(const opendspx::Model &model,
                                          const DspxParamConversionOptions &options) {
    if (options.autoDetectOnLoad)
        return dspxParamValuesExceedLegacyRange(model) ? DspxParamSemantics::Standard
                                                       : DspxParamSemantics::Compatible;
    return options.semantics == DspxParamSemantics::Compatible
               ? DspxParamSemantics::Compatible
               : DspxParamSemantics::Standard;
}

int dspxParamValueFromFile(const int storedValue, const ParamInfo::Name name,
                           const DspxParamSemantics semantics) {
    if (semantics == DspxParamSemantics::Compatible)
        return storedValue;

    const double x = std::clamp(static_cast<double>(storedValue) / kStandardScale, 0.0, 1.0);
    switch (name) {
        // Internal pitch is in cents. Standard covers the full 12800-cent range.
        case ParamInfo::Pitch:
            return roundedToInt(x * 12800.0);
        case ParamInfo::Expressiveness:
        case ParamInfo::MouthOpening:
            return roundedToInt(x * 1000.0);
        case ParamInfo::Energy:
        case ParamInfo::Breathiness:
        case ParamInfo::Voicing:
            return roundedToInt(-96000.0 * std::pow(1.0 - x, 0.8));
        case ParamInfo::Tension: {
            const double s = 2.0 * x - 1.0;
            const double magnitude = 1.0 - std::pow(1.0 - std::abs(s), 0.7);
            return roundedToInt(10000.0 * std::copysign(magnitude, s));
        }
        // Gender and velocity are linear here; velocity is stored in the signed exponent domain.
        case ParamInfo::Gender:
        case ParamInfo::Velocity:
            return roundedToInt((2.0 * x - 1.0) * 1000.0);
        case ParamInfo::ToneShift:
            return roundedToInt(2400.0 * x - 1200.0);
        default:
            return storedValue;
    }
}

int dspxParamValueToFile(const int internalValue, const ParamInfo::Name name,
                         const DspxParamSemantics semantics) {
    if (semantics == DspxParamSemantics::Compatible)
        return internalValue;

    switch (name) {
        case ParamInfo::Pitch: {
            const double cents = std::clamp(static_cast<double>(internalValue), 0.0, 12800.0);
            return roundedToInt(cents / 12800.0 * kStandardScale);
        }
        case ParamInfo::Expressiveness:
        case ParamInfo::MouthOpening: {
            const double value = std::clamp(static_cast<double>(internalValue), 0.0, 1000.0);
            return roundedToInt(value / 1000.0 * kStandardScale);
        }
        case ParamInfo::Energy:
        case ParamInfo::Breathiness:
        case ParamInfo::Voicing: {
            const double decibels =
                std::clamp(static_cast<double>(internalValue) / 1000.0, -96.0, 0.0);
            const double x = 1.0 - std::pow(-decibels / 96.0, 1.25);
            return roundedToInt(x * kStandardScale);
        }
        case ParamInfo::Tension: {
            const double value =
                std::clamp(static_cast<double>(internalValue) / 10000.0, -1.0, 1.0);
            const double magnitude =
                1.0 - std::pow(1.0 - std::abs(value), 1.0 / 0.7);
            const double x = 0.5 + 0.5 * std::copysign(magnitude, value);
            return roundedToInt(x * kStandardScale);
        }
        case ParamInfo::Gender:
        case ParamInfo::Velocity: {
            const double value = std::clamp(static_cast<double>(internalValue), -1000.0, 1000.0);
            return roundedToInt((value + 1000.0) / 2000.0 * kStandardScale);
        }
        case ParamInfo::ToneShift: {
            const double cents = std::clamp(static_cast<double>(internalValue), -1200.0, 1200.0);
            return roundedToInt((cents + 1200.0) / 2400.0 * kStandardScale);
        }
        default:
            return internalValue;
    }
}
