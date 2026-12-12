#ifndef DS_EDITOR_LITE_DSPXCONFIGPAGE_H
#define DS_EDITOR_LITE_DSPXCONFIGPAGE_H

#include "Modules/ProjectFormats/ProjectImportConfigPage.h"
#include "Modules/ProjectFormats/UserInput.h"

class DspxConfigPage final : public ProjectImportConfigPage {
    Q_OBJECT

public:
    explicit DspxConfigPage(const QList<MidiImportTrackInfo> &trackInfoList, QObject *parent = nullptr);
    DspxUserInput collectInput() const;
};

#endif // DS_EDITOR_LITE_DSPXCONFIGPAGE_H
