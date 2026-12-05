#include "MidiBatchImportDialog.h"

#include "MidiConfigPage.h"

MidiBatchImportDialog::MidiBatchImportDialog(const QByteArray &defaultCodec,
                                             WindowDialogs::Owner parent)
    : ProjectImportConfigDialog(Variant::BatchMidi, parent), m_options(new MidiConfigPage({}, this)) {
    m_options->selectCodec(0);
    if (!defaultCodec.isEmpty()) {
        m_options->setSelectedCodec(defaultCodec);
        if (m_options->selectedCodecIndex() < 0)
            m_options->selectCodec(0);
    }
    setPage(m_options);
    resize(QSize(360, 200).expandedTo(minimumSize()));
}

QByteArray MidiBatchImportDialog::selectedCodec() const {
    return m_options->selectedCodec();
}

bool MidiBatchImportDialog::importTempo() const {
    return m_options->importTempo();
}

bool MidiBatchImportDialog::importTimeSignature() const {
    return m_options->importTimeSignature();
}
