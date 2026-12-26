#include "MidiNotePreview.h"

#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include <TalcsMidi/MidiMessageIntegrator.h>

MidiNotePreview::~MidiNotePreview() {
    if (m_sourceId && AudioSystem::instance())
        AudioSystem::midiSystem()->integrator()->eventCallback(
            {{}, m_sourceId, talcs::MidiInputEvent::SourceStopped});
}

void MidiNotePreview::play(int key) {
    if (key == m_key)
        return;
    stop();
    if (key < 0 || key > 127 || !AudioSystem::instance())
        return;
    if (!m_sourceId)
        m_sourceId = talcs::MidiInputEvent::createSourceId();
    m_key = key;
    AudioSystem::midiSystem()->integrator()->eventCallback(
        {talcs::MidiMessage::noteOn(1, key, 0.8f), m_sourceId});
}

void MidiNotePreview::stop() {
    if (m_key < 0)
        return;
    if (AudioSystem::instance())
        AudioSystem::midiSystem()->integrator()->eventCallback(
            {talcs::MidiMessage::noteOff(1, m_key), m_sourceId});
    m_key = -1;
}
