#include "Model/Utils/ParamUtils.h"
#include <algorithm>

namespace {
    QString acousticModelParameterTag(const ParamInfo::Name name) {
        switch (name) {
            case ParamInfo::Energy:
                return QStringLiteral("energy");
            case ParamInfo::Breathiness:
                return QStringLiteral("breathiness");
            case ParamInfo::Voicing:
                return QStringLiteral("voicing");
            case ParamInfo::Tension:
                return QStringLiteral("tension");
            case ParamInfo::MouthOpening:
                return QStringLiteral("mouth_opening");
            case ParamInfo::Gender:
                return QStringLiteral("gender");
            case ParamInfo::Velocity:
                return QStringLiteral("velocity");
            case ParamInfo::Pitch:
            case ParamInfo::Expressiveness:
            case ParamInfo::ToneShift:
            case ParamInfo::SpeakerMix:
            case ParamInfo::Unknown:
                return {};
        }
        return {};
    }
}

ParamUtils::ParamUtils(QObject *parent) : QObject(parent) {
}

ParamUtils::~ParamUtils() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(ParamUtils)

QList<ParameterLabel> ParamUtils::labels() const {
    return {
        {ParamInfo::Pitch,          tr("Pitch")         },
        {ParamInfo::Expressiveness, tr("Expressiveness")},
        {ParamInfo::Energy,         tr("Energy")        },
        {ParamInfo::Breathiness,    tr("Breathiness")   },
        {ParamInfo::Voicing,        tr("Voicing")       },
        {ParamInfo::Tension,        tr("Tension")       },
        {ParamInfo::MouthOpening,   tr("Mouth Opening") },
        {ParamInfo::Gender,         tr("Gender")        },
        {ParamInfo::Velocity,       tr("Velocity")      },
        {ParamInfo::ToneShift,      tr("Tone Shift")    },
        {ParamInfo::SpeakerMix,     tr("Speaker Mix")   }
    };
}

QString ParamUtils::nameFromType(const ParamInfo::Name name) const {
    const auto entries = labels();
    const auto it = std::ranges::find(entries, name, &ParameterLabel::name);
    return it == entries.cend() ? QString() : it->text;
}

const ParamProperties *ParamUtils::getPropertiesByName(const ParamInfo::Name name) const {
    switch (name) {
        case ParamInfo::Pitch:
            return &pitchProperties;
        case ParamInfo::Expressiveness:
            return &exprProperties;
        case ParamInfo::Energy:
        case ParamInfo::Breathiness:
        case ParamInfo::Voicing:
            return &decibelProperties;
        case ParamInfo::Tension:
            return &tensionProperties;
        case ParamInfo::MouthOpening:
            return &mouthOpeningProperties;
        case ParamInfo::Gender:
            return &genderProperties;
        case ParamInfo::Velocity:
            return &velocityProperties;
        case ParamInfo::ToneShift:
            return &toneShiftProperties;
        case ParamInfo::SpeakerMix:
        case ParamInfo::Unknown:
            return &defaultProperties;
    }
    return &defaultProperties;
}

bool ParamUtils::isSupportedBySinger(const ParamInfo::Name name, const SingerInfo &singer) const {
    const auto &capability = singer.capability();
    switch (name) {
        case ParamInfo::Expressiveness:
            return !capability || capability->pitchUsesExpressiveness.value_or(true);
        case ParamInfo::ToneShift:
            return !capability || capability->vocoderPitchControllable.value_or(true);
        case ParamInfo::Pitch:
        case ParamInfo::SpeakerMix:
        case ParamInfo::Unknown:
            return true;
        case ParamInfo::Energy:
        case ParamInfo::Breathiness:
        case ParamInfo::Voicing:
        case ParamInfo::Tension:
        case ParamInfo::MouthOpening:
        case ParamInfo::Gender:
        case ParamInfo::Velocity:
            break;
    }

    const auto parameter = acousticModelParameterTag(name);
    if (!capability || !capability->acousticParameters)
        return true;
    return capability->acousticParameters->contains(parameter);
}
