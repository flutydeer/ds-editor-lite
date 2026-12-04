#include "MidiConverterDialog.h"

#include "MidiConfigPage.h"

MidiConverterDialog::MidiConverterDialog(const QList<MidiImportTrackInfo> &trackInfoList,
                                         WindowDialogs::Owner parent)
    : ProjectImportConfigDialog(Variant::MidiConverter, parent),
      m_options(new MidiConfigPage(trackInfoList, this)) {
    setWindowTitle(tr("Configure MIDI Import"));
    setPage(m_options);
    resize(720, 480);
}

MidiConfigPage &MidiConverterDialog::options() const {
    return *m_options;
}
