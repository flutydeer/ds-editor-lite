#ifndef PARAMS_H
#define PARAMS_H

#include <QList>
#include <QString>

#include <lite/ProjectModel/AppModel/Curve.h>

class Param {
public:
    enum Type { Original, Edited, Envelope, Unknown };

    Param() = default;
    Param(Param &&) noexcept = default;
    Param &operator=(Param other) noexcept;
    ~Param();
    [[nodiscard]] const QList<Curve *> &curves(Type type) const;
    // Both operations take ownership of a fresh set. A swap returns ownership of the old set.
    void setCurves(Type type, QList<Curve *> curves, SingingClip *clip);
    void swapCurves(Type type, QList<Curve *> &curves, SingingClip *clip);

private:
    QList<Curve *> m_original;
    QList<Curve *> m_edited;
    QList<Curve *> m_envelope;
    QList<Curve *> m_unknown;
};

class ParamInfo {
public:
    enum Name {
        Pitch,
        Expressiveness,
        Energy,
        Breathiness,
        Voicing,
        Tension,
        MouthOpening,
        Gender,
        Velocity,
        ToneShift,
        SpeakerMix,
        Unknown
    };

    struct ValueSpec {
        int minimum = 0;
        int maximum = 1000;
        int step = 1;
        QString unit;
    };

    explicit ParamInfo(SingingClip *clip);

    Param pitch;
    Param expressiveness;
    Param energy;
    Param breathiness;
    Param voicing;
    Param tension;
    Param mouthOpening;
    Param gender;
    Param velocity;
    Param toneShift;

    Param *getParamByName(Name name);
    const Param *getParamByName(Name name) const;
    static bool hasOriginalParam(Name name);
    static ValueSpec valueSpec(Name name);

private:
    QPointer<SingingClip> m_clip;
};



#endif // PARAMS_H
