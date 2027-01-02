#ifndef DSPXPROJECTCONVERTER_H
#define DSPXPROJECTCONVERTER_H

#include <lite/ProjectConverters/DspxParamSemantics.h>
#include <lite/ProjectConverters/IProjectConverter.h>

#include <lite/ProjectModel/AppModel/LoopSettings.h>

namespace opendspx {
    struct Model;
}

class SingerInfo;
struct SingerIdentifier;

using ImportMode = IProjectConverter::ImportMode;

class DspxProjectConverter : public IProjectConverter {
public:
    explicit DspxProjectConverter(DspxParamConversionOptions paramOptions = {});

    bool load(const QString &path, AppModel *model, QString &errMsg, ImportMode mode) override;
    bool loadParsedProject(const opendspx::Model &dspxModel, AppModel *model,
                           LoopSettings &loopSettings, QString &errMsg, ImportMode mode);
    bool save(const QString &path, AppModel *model, QString &errMsg) override;
    // The intended save path anchors relative audio references in the encoded project.
    opendspx::Model encodeProject(const QString &path, const AppModel *model) const;

protected:
    // Resolves external singer metadata while the converter owns file decoding.
    virtual SingerInfo resolveSinger(const SingerIdentifier &identifier) const;

    // Publishes the loaded project's loop region to the host after a complete load.
    virtual void applyLoadedLoopSettings(const LoopSettings &loopSettings) {
        Q_UNUSED(loopSettings);
    }

    // Supplies the host-owned loop snapshot to persist on save.
    virtual LoopSettings loopSettingsToSave() const {
        return {};
    }

private:
    DspxParamConversionOptions m_paramOptions;
};

#endif // DSPXPROJECTCONVERTER_H
