#ifndef PARAMUTILS_H
#define PARAMUTILS_H

#define paramUtils ParamUtils::instance()

#include <lite/ProjectModel/AppModel/Params.h>
#include <lite/Core/Singleton.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>

#include <QObject>

struct ParameterLabel {
    Q_GADGET
    Q_PROPERTY(QString text MEMBER text CONSTANT)
    Q_PROPERTY(int value READ value CONSTANT)
public:
    ParamInfo::Name name = ParamInfo::Unknown;
    QString text;

    int value() const {
        return int(name);
    }

    bool operator==(const ParameterLabel &) const = default;
};

class ParamUtils final : public QObject {
    Q_OBJECT

private:
    explicit ParamUtils(QObject *parent = nullptr);
    ~ParamUtils() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(ParamUtils)
    Q_DISABLE_COPY_MOVE(ParamUtils)

public:
    [[nodiscard]] QList<ParameterLabel> labels() const;
    [[nodiscard]] QString nameFromType(ParamInfo::Name name) const;
    [[nodiscard]] const ParamProperties *getPropertiesByName(ParamInfo::Name name) const;
    [[nodiscard]] bool isSupportedBySinger(ParamInfo::Name name, const SingerInfo &singer) const;

private:
    const ParamProperties defaultProperties;
    const PitchParamProperties pitchProperties;
    const ExprParamProperties exprProperties;
    const DecibelParamProperties decibelProperties;
    const TensionParamProperties tensionProperties;
    const MouthOpeningParamProperties mouthOpeningProperties;
    const GenderParamProperties genderProperties;
    const VelocityParamProperties velocityProperties;
    const ToneShiftParamProperties toneShiftProperties;
};


#endif // PARAMUTILS_H
