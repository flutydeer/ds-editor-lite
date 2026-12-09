#ifndef SINGERINFO_H
#define SINGERINFO_H

#include <QString>
#include <QList>
#include <QStringList>
#include <QMap>
#include <QSharedData>
#include <QSharedDataPointer>
#include <QVariant>
#include <optional>

#include <lite/ProjectModel/Voice/SpeakerInfo.h>
#include <lite/ProjectModel/Voice/LanguageInfo.h>
#include <lite/ProjectModel/AppModel/SingerIdentifier.h>
#include <lite/Support/LocalizedTextUtils.h>

class SingerInfoData;

// SingerInfo 解析状态（显式 pending 状态）
// - Resolved: 完整元数据，G2P 可路由（PackageManager 命中）
// - Pending: 待补全，G2P 暂不可路由（dspx fallback 构造，PackageManager 未就绪）
// - Missing: 声库未安装/版本不匹配，永久不可路由（异步补全后仍未命中）
// 注：运行期状态，不持久化到 dspx
enum class ResolutionState {
    Resolved,
    Pending,
    Missing,
};

/// SingerCapabilitySummary - lite-side mirror of synthrt SingerCapabilityReport.
///
/// nullopt for pure G2P packages or legacy singers without inference.
/// Carries parse-time stage capabilities and mixable speakers / effective
/// phonemes / languages analysis so the host UI can surface support at
/// voicebank load time (without running inference).
///
/// consistency fields use int (0=Ideal, 1=Degraded, 2=Inconsistent) to avoid
/// cross-DLL enum export coupling with synthrt ConsistencyLevel.
struct SingerCapabilitySummary {
    QList<QString> mixableSpeakers; ///< singer-domain speaker names allowed to mix
    int speakerConsistency = 0;     ///< 0=Ideal, 1=Degraded, 2=Inconsistent
    QStringList speakerWarnings;

    std::optional<QStringList> acousticParameters; ///< nullopt when support cannot be determined
    std::optional<bool> pitchUsesExpressiveness;
    std::optional<bool> vocoderPitchControllable;

    QList<QString> effectivePhonemes; ///< non-vocoder stage intersection
    QStringList reservedPhonemes; ///< singer-specific rest / breath markers
    int phonemeConsistency = 0;
    QStringList phonemeWarnings;
    bool phonemeDegraded = false;

    QList<QString> effectiveLanguages; ///< non-vocoder stage intersection
    int languageConsistency = 0;
    QStringList languageWarnings;

    bool operator==(const SingerCapabilitySummary &other) const;
    bool operator!=(const SingerCapabilitySummary &other) const;

    static QString consistencyText(int level);
};

class SingerInfo {
public:
    SingerInfo();
    explicit SingerInfo(SingerIdentifier identifier, QString name = {},
                        QList<SpeakerInfo> speakers = {}, QList<LanguageInfo> languages = {},
                        QString defaultLanguage = {}, QString defaultDict = {});
    SingerInfo(const SingerInfo &other);
    SingerInfo(SingerInfo &&other) noexcept;
    SingerInfo &operator=(const SingerInfo &other);
    SingerInfo &operator=(SingerInfo &&other) noexcept;

    SingerIdentifier identifier() const;
    QString name() const;
    QMap<QString, QString> localizedNames() const;
    [[nodiscard]] QString displayName(const QString &bcp47Locale) const;
    [[nodiscard]] QString displayName(const QStringList &bcp47Locales) const;
    QString singerId() const;
    QString packageId() const;
    QVersionNumber packageVersion() const;
    QList<SpeakerInfo> speakers() const;
    QList<LanguageInfo> languages() const;
    QString g2pId(const QString &language) const;

    /// Linguist-declared default lyric metadata for the language, empty when unspecified.
    QString defaultLyricForLanguage(const QString &language) const;
    QString defaultLanguage() const;
    QString defaultG2pId() const;
    QString defaultDict() const;

    /// True when `conversionLanguages()` reflects the language service for this
    /// singer, including the case where it is empty because no declared
    /// language has a usable route. False means the projection was never
    /// populated (a document round trip, a fixture), so callers may fall back to
    /// the declared languages.
    [[nodiscard]] bool hasConversionLanguages() const;
    /// Addressable conversion (word-level) routes, in declaration order.
    ///
    /// The language service route metadata projected for this exact singer and
    /// package version, restricted to the candidate languages the package
    /// declares. This is the only authority for resolving an unspecified note
    /// language and for word-level conflict checks. It is unrelated to the
    /// model phoneme/language tables in capability().
    QStringList conversionLanguages() const;
    void setConversionLanguages(const QStringList &languages);

    ResolutionState resolutionState() const;

    /// Parse-time capability summary (mixable speakers / effective phonemes /
    /// languages). nullopt for pure G2P packages or legacy singers.
    const std::optional<SingerCapabilitySummary> &capability() const;
    void setCapability(std::optional<SingerCapabilitySummary> cap);

    void setIdentifier(const SingerIdentifier &identifier);
    void setName(const QString &name);
    void setLocalizedNames(const QMap<QString, QString> &names);
    void setSpeakers(const QList<SpeakerInfo> &speakers);
    void setLanguages(const QList<LanguageInfo> &languages);
    void setDefaultLanguage(const QString &defaultLanguage);
    void setDefaultDict(const QString &defaultDict);
    void setResolutionState(ResolutionState state);

    void addSpeaker(const SpeakerInfo &speaker);
    void addLanguage(const LanguageInfo &language);

    bool isEmpty() const;

    bool isShared() const;

    void swap(SingerInfo &other) noexcept;

    QString toString() const;

    bool operator==(const SingerInfo &other) const;
    bool operator!=(const SingerInfo &other) const;

private:
    QSharedDataPointer<SingerInfoData> d;
};

class SingerInfoData : public QSharedData {
public:
    explicit SingerInfoData(SingerIdentifier identifier = {}, QString name = {},
                            QList<SpeakerInfo> speakers = {}, QList<LanguageInfo> languages = {},
                            QString defaultLanguage = {}, QString defaultDict = {});
    SingerInfoData(const SingerInfoData &other);
    ~SingerInfoData();

    SingerIdentifier identifier;
    QString name;
    QMap<QString, QString> localizedNames;
    QList<SpeakerInfo> speakers;
    QList<LanguageInfo> languages;
    QString defaultLanguage;
    QString defaultDict;
    QStringList conversionLanguages;
    bool conversionLanguagesKnown = false;
    // 默认 Pending：未经验证的 SingerInfo 不应被标记为已解析。
    // PackageManager 加载成功后显式 setResolutionState(Resolved)。
    ResolutionState resolutionState = ResolutionState::Pending;

    std::optional<SingerCapabilitySummary> capability;

    bool operator==(const SingerInfoData &other) const;
    bool operator!=(const SingerInfoData &other) const;

    bool isEmpty() const;
};

void swap(SingerInfo &first, SingerInfo &second) noexcept;

Q_DECLARE_METATYPE(SingerInfo)

#endif // SINGERINFO_H
