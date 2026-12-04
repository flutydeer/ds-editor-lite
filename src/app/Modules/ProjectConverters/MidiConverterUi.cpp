#include "MidiConverterUi.h"

#include "MidiConfigPage.h"
#include "MidiConverterDialog.h"

#include "UI/Dialogs/Base/Dialog.h"
#include "Model/AppOptions/AppOptions.h"

#include <QDialog>

bool MidiConverterUi::chooseImportOptions(const QList<MidiImportTrackInfo> &initialTracks,
                                          MidiTrackReconverter &reconverter,
                                          const bool defaultImportTempo,
                                          const bool defaultImportTimeSignature,
                                          MidiImportOptions &out) {
    MidiConverterDialog dlg(initialTracks, Dialog::globalParent());
    auto &options = dlg.options();
    options.setImportTempo(defaultImportTempo);
    options.setImportTimeSignature(defaultImportTimeSignature);
    options.detectCodec();

    QObject::connect(&options, &MidiConfigPage::separateMidiChannelsChanged, &dlg,
                     [&](bool enabled) {
                         options.setTrackInfoList(reconverter.reconvert(enabled));
                         options.detectCodec();
                     });

    if (dlg.exec() != QDialog::Accepted)
        return false;

    out.codec = options.selectedCodec();
    out.selectedTrackIndices = options.selectedTracks();
    out.importTempo = options.importTempo();
    out.importTimeSignature = options.importTimeSignature();
    return true;
}

QString MidiConverterUi::importLanguage() const {
    return appOptions->general()->defaultSingingLanguage;
}

QString MidiConverterUi::defaultLyric(const QString &language) const {
    return appOptions->general()->defaultLyricForLanguage(language);
}
