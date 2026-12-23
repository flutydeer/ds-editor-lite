#include "MidiConfigPage.h"

MidiConfigPage::MidiConfigPage(const QList<MidiImportTrackInfo> &trackInfoList, QObject *parent)
    : ProjectImportConfigPage(true, true, parent), m_codecs(MidiTextCodecConverter::availableCodecs()),
      m_codec(MidiTextCodecConverter::defaultCodec()) {
    connect(this, &ProjectImportConfigPage::currentTrackChanged, this,
            &MidiConfigPage::lyricsPreviewChanged);
    setTrackInfoList(trackInfoList);
}

QStringList MidiConfigPage::codecOptions() const {
    QStringList options;
    options.reserve(m_codecs.size());
    for (qsizetype index = 0; index < m_codecs.size(); ++index) {
        const auto &codec = m_codecs.at(index);
        const auto label = codec.identifier.compare(m_autoDetectedCodec, Qt::CaseInsensitive) == 0
                         ? tr("%1 (auto detected)").arg(codec.displayName) : codec.displayName;
        options.append(label);
    }
    return options;
}

int MidiConfigPage::selectedCodecIndex() const {
    for (int index = 0; index < m_codecs.size(); ++index) {
        if (m_codecs.at(index).identifier.compare(m_codec, Qt::CaseInsensitive) == 0)
            return index;
    }
    return -1;
}

QByteArray MidiConfigPage::selectedCodec() const {
    return m_codec;
}

void MidiConfigPage::setSelectedCodec(const QByteArray &codec) {
    if (codec.isEmpty() || m_codec == codec)
        return;
    m_codec = codec;
    updateTrackTexts();
    emit codecChanged();
    emit lyricsPreviewChanged();
}

void MidiConfigPage::detectCodec() {
    QByteArray combined;
    for (const auto &track : trackInfoList()) {
        combined.append(track.name);
        for (qsizetype index = 0; index < track.lyrics.size(); ++index) {
            if (index > 0)
                combined.append(' ');
            combined.append(track.lyrics.at(index));
        }
    }
    const auto detected = MidiTextCodecConverter::detectEncoding(combined);
    setAutoDetectedCodec(detected);
    setSelectedCodec(detected.isEmpty() ? MidiTextCodecConverter::defaultCodec() : detected);
}

void MidiConfigPage::selectCodec(int index) {
    if (index >= 0 && index < m_codecs.size())
        setSelectedCodec(m_codecs.at(index).identifier);
}

QString MidiConfigPage::lyricsPreview() const {
    if (currentTrack() < 0)
        return {};
    const auto &lyrics = trackInfoList().at(currentTrack()).lyrics;
    QStringList words;
    words.reserve(lyrics.size());
    for (const auto &word : lyrics)
        words.append(decodeBytes(word));
    return words.join(QLatin1Char(' '));
}

bool MidiConfigPage::separateMidiChannels() const {
    return m_separateMidiChannels;
}

void MidiConfigPage::setSeparateMidiChannels(bool enabled) {
    if (m_separateMidiChannels == enabled)
        return;
    m_separateMidiChannels = enabled;
    emit separateMidiChannelsChanged(enabled);
}

MidiUserInput MidiConfigPage::collectInput() const {
    MidiUserInput input;
    input.encoding.codec = selectedCodec();
    input.tracks.selectedTrackIndices = selectedTracks();
    input.channels.separateChannels = separateMidiChannels();
    input.timeline = {importTempo(), importTimeSignature()};
    return input;
}

QString MidiConfigPage::decodeTrackName(const QByteArray &name) const {
    return decodeBytes(name);
}

QString MidiConfigPage::decodeTrackLyrics(const MidiImportTrackInfo &track) const {
    QStringList words;
    words.reserve(track.lyrics.size());
    for (const auto &word : track.lyrics)
        words.append(decodeBytes(word));
    return words.join(QLatin1Char(' '));
}

QString MidiConfigPage::decodeBytes(const QByteArray &bytes) const {
    const auto text = MidiTextCodecConverter::decode(bytes, m_codec);
    return text.isEmpty() ? QString::fromUtf8(bytes) : text;
}

void MidiConfigPage::setAutoDetectedCodec(const QByteArray &codec) {
    if (m_autoDetectedCodec == codec)
        return;
    m_autoDetectedCodec = codec;
    emit codecOptionsChanged();
}
