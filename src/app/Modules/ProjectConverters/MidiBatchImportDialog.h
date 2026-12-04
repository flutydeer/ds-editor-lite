#ifndef MIDIBATCHIMPORTDIALOG_H
#define MIDIBATCHIMPORTDIALOG_H

#include "Modules/ProjectFormats/ProjectImportConfigDialog.h"

#include <QByteArray>

class MidiConfigPage;

// Import every note-bearing track using shared encoding and timeline options.
class MidiBatchImportDialog final : public ProjectImportConfigDialog {
    Q_OBJECT

public:
    explicit MidiBatchImportDialog(const QByteArray &defaultCodec, WindowDialogs::Owner parent = nullptr);

    QByteArray selectedCodec() const;
    bool importTempo() const;
    bool importTimeSignature() const;

private:
    MidiConfigPage *m_options;
};

#endif // MIDIBATCHIMPORTDIALOG_H
