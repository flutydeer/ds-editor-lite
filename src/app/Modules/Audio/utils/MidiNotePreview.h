#pragma once

#include <QtGlobal>

// Each input holds one key on the shared MIDI synthesizer. Separate sources
// let a gesture release its key while another input holds the same pitch.
class MidiNotePreview {
public:
    MidiNotePreview() = default;
    ~MidiNotePreview();
    Q_DISABLE_COPY_MOVE(MidiNotePreview)

    void play(int key);
    void stop();

private:
    quint64 m_sourceId = 0;
    int m_key = -1;
};
