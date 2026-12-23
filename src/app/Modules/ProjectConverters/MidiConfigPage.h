#ifndef DS_EDITOR_LITE_MIDICONFIGPAGE_H
#define DS_EDITOR_LITE_MIDICONFIGPAGE_H

#include "Modules/ProjectFormats/ProjectImportConfigPage.h"
#include "Modules/ProjectFormats/UserInput.h"
#include <lite/ProjectConverters/MidiTextCodecConverter.h>

class MidiConfigPage final : public ProjectImportConfigPage {
    Q_OBJECT
    Q_PROPERTY(QStringList codecOptions READ codecOptions NOTIFY codecOptionsChanged)
    Q_PROPERTY(int selectedCodecIndex READ selectedCodecIndex NOTIFY codecChanged)
    Q_PROPERTY(bool separateMidiChannels READ separateMidiChannels WRITE setSeparateMidiChannels
                   NOTIFY separateMidiChannelsChanged)
    Q_PROPERTY(QString lyricsPreview READ lyricsPreview NOTIFY lyricsPreviewChanged)

public:
    explicit MidiConfigPage(const QList<MidiImportTrackInfo> &trackInfoList, QObject *parent = nullptr);

    QStringList codecOptions() const;
    int selectedCodecIndex() const;
    QByteArray selectedCodec() const;
    void setSelectedCodec(const QByteArray &codec);
    void detectCodec();
    Q_INVOKABLE void selectCodec(int index);
    QString lyricsPreview() const;
    bool separateMidiChannels() const;
    void setSeparateMidiChannels(bool enabled);
    MidiUserInput collectInput() const;

signals:
    void codecOptionsChanged();
    void codecChanged();
    void separateMidiChannelsChanged(bool enabled);
    void lyricsPreviewChanged();

private:
    QString decodeTrackName(const QByteArray &name) const override;
    QString decodeTrackLyrics(const MidiImportTrackInfo &track) const override;
    QString decodeBytes(const QByteArray &bytes) const;
    void setAutoDetectedCodec(const QByteArray &codec);

    const QList<MidiTextCodecConverter::CodecInfo> m_codecs;
    QByteArray m_codec;
    QByteArray m_autoDetectedCodec;
    bool m_separateMidiChannels = true;
};

#endif // DS_EDITOR_LITE_MIDICONFIGPAGE_H
