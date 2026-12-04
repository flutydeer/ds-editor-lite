#ifndef MIDICONVERTERDIALOG_H
#define MIDICONVERTERDIALOG_H

#include "Modules/ProjectFormats/ProjectImportConfigDialog.h"
#include <lite/ProjectConverters/MidiConverter.h>

class MidiConfigPage;

class MidiConverterDialog final : public ProjectImportConfigDialog {
    Q_OBJECT

public:
    explicit MidiConverterDialog(const QList<MidiImportTrackInfo> &trackInfoList,
                                 WindowDialogs::Owner parent = nullptr);
    MidiConfigPage &options() const;

private:
    MidiConfigPage *m_options;
};

#endif // MIDICONVERTERDIALOG_H
