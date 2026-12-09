#ifndef DSNOTE_H
#define DSNOTE_H

#include <lite/MusicBase/MusicTime.h>
#include <lite/ADT/Overlappable.h>
#include <lite/Core/UniqueObject.h>
#include <lite/ProjectModel/AppModel/Phonemes.h>
#include <lite/ProjectModel/AppModel/Pronunciation.h>

#include <QObject>
#include <QPointer>

class SingingClip;

/// Whether the note declares a conversion language at all.
///
/// There are only two states: the document stores user intent and nothing else.
/// A failed language detection is an unspecified note, not a third state.
enum class NoteLanguageState {
    /// The stored language is empty. Inference resolves it from the current
    /// singer's conversion routes.
    Unspecified,
    /// The note declares a language. It is kept even when the singer cannot
    /// route it, so the conflict stays visible instead of being rewritten.
    Specified,
};

class Note : public QObject, public Overlappable, public UniqueObject, public ISerializable {
    Q_OBJECT
public:
    enum WordPropertyType { Original, Edited };

    explicit Note(SingingClip *context = nullptr, QObject *parent = nullptr);
    SingingClip *clip() const;
    void setClip(SingingClip *clip);

    int globalStart() const;
    void setGlobalStart(int start);
    int localStart() const;
    void setLocalStart(int rStart);

    int length() const;
    void setLength(int length);
    int keyIndex() const;
    void setKeyIndex(int keyIndex);
    int centShift() const;
    void setCentShift(int keyIndex);

    QString lyric() const;
    void setLyric(const QString &lyric);

    Pronunciation pronunciation() const;
    void setPronunciation(const Pronunciation &pronunciation);
    void setPronunciation(WordPropertyType type, const QString &text);

    QStringList pronCandidates() const;
    void setPronCandidates(const QStringList &pronCandidates);

    const Phonemes &phonemes() const;
    void setPhonemes(const Phonemes &phonemes);

    const PhonemeNameSeq &phonemeNameSeq() const;
    void setPhonemeNameSeq(const PhonemeNameSeq &info);
    void setPhonemeNameSeq(WordPropertyType wordType, const QList<PhonemeName> &nameSeq);

    const PhonemeOffsetSeq &phonemeOffsetSeq() const;
    void setPhonemeOffsetSeq(const PhonemeOffsetSeq &info);
    void setPhonemeOffsetSeq(WordPropertyType wordType, const QList<int> &offsetSeq);

    QString language() const;
    /// Stores the declared language. Empty (and the legacy "unknown" marker)
    /// mean unspecified.
    void setLanguage(const QString &language);
    [[nodiscard]] NoteLanguageState languageState() const;
    /// Word-level language used for conversion. A specified note returns its
    /// declaration even when the singer cannot route it, so a non-empty result
    /// does not mean inference can start. An unspecified note returns the
    /// current singer's route language, or empty when no route is available.
    [[nodiscard]] QString resolvedLanguage() const;
    bool lineFeed() const;
    void setLineFeed(const bool &lineFeed);
    static bool isSlurLyric(const QString &lyric);
    bool isSlur() const;
    static int trailingSyllabificationCount(const QString &lyric);
    static bool isSyllabificationLyric(const QString &lyric);
    bool isSyllabification() const;
    bool isReservedPhoneme() const;
    bool canEditPhonemes() const;

    QMap<QString, QJsonObject> workspace() const;
    void setWorkspace(const QMap<QString, QJsonObject> &workspace);

    int compareTo(const Note *obj) const;
    std::tuple<qsizetype, qsizetype> interval() const override;

    QJsonObject serialize() const override;
    bool deserialize(const QJsonObject &obj) override;

    class WordProperties {
    public:
        QString lyric;
        QString language;
        Pronunciation pronunciation;
        QStringList pronCandidates;
        // PhonemeInfo phonemes;
        Phonemes phonemes;

        static WordProperties fromNote(const Note &note);
    };

private:
    QMap<QString, QJsonObject> m_workspace;
    QPointer<SingingClip> m_clip;
    int m_rStart = 0;
    int m_length = MusicTime::ticksPerQuarterNote;
    int m_keyIndex = 60;
    int m_centShift = 0;

    QString m_lyric;
    QString m_language;

    Pronunciation m_pronunciation;
    QStringList m_pronCandidates;
    // PhonemeInfo m_phonemes;
    Phonemes m_phonemeInfo;
    bool m_lineFeed = false;
};

#endif // DSNOTE_H
