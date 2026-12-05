#include "DspxConfigPage.h"

DspxConfigPage::DspxConfigPage(const QList<MidiImportTrackInfo> &trackInfoList, QObject *parent)
    : ProjectImportConfigPage(false, false, parent) {
    setTrackInfoList(trackInfoList);
}

DspxUserInput DspxConfigPage::collectInput() const {
    DspxUserInput input;
    input.tracks.selectedTrackIndices = selectedTracks();
    input.timeline = {importTempo(), importTimeSignature()};
    return input;
}
