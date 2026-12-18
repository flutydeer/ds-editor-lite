#include <lite/ProjectModel/Voice/SingerInfo.h>

#include <utility>

bool SingerCapabilitySummary::operator==(const SingerCapabilitySummary &other) const {
    return mixableSpeakers == other.mixableSpeakers &&
           speakerConsistency == other.speakerConsistency &&
           speakerWarnings == other.speakerWarnings &&
           acousticParameters == other.acousticParameters &&
           pitchUsesExpressiveness == other.pitchUsesExpressiveness &&
           vocoderPitchControllable == other.vocoderPitchControllable &&
           effectivePhonemes == other.effectivePhonemes &&
           reservedPhonemes == other.reservedPhonemes &&
           phonemeConsistency == other.phonemeConsistency &&
           phonemeWarnings == other.phonemeWarnings && phonemeDegraded == other.phonemeDegraded &&
           effectiveLanguages == other.effectiveLanguages &&
           languageConsistency == other.languageConsistency &&
           languageWarnings == other.languageWarnings;
}

bool SingerCapabilitySummary::operator!=(const SingerCapabilitySummary &other) const {
    return !(*this == other);
}

QString SingerCapabilitySummary::consistencyText(int level) {
    switch (level) {
        case 0:
            return QStringLiteral("Ideal");
        case 1:
            return QStringLiteral("Degraded");
        case 2:
            return QStringLiteral("Inconsistent");
        default:
            return QStringLiteral("Unknown");
    }
}

SingerInfoData::SingerInfoData(SingerIdentifier identifier, QString name,
                               QList<SpeakerInfo> speakers, QList<LanguageInfo> languages,
                               QString defaultLanguage, QString defaultDict)
    : identifier(std::move(identifier)), name(std::move(name)), speakers(std::move(speakers)),
      languages(std::move(languages)), defaultLanguage(std::move(defaultLanguage)),
      defaultDict(std::move(defaultDict)) {
}

SingerInfoData::SingerInfoData(const SingerInfoData &other)
    : QSharedData(other), identifier(other.identifier), name(other.name), speakers(other.speakers),
      languages(other.languages), defaultLanguage(other.defaultLanguage),
      defaultDict(other.defaultDict), conversionLanguages(other.conversionLanguages),
      conversionLanguagesKnown(other.conversionLanguagesKnown),
      localizedNames(other.localizedNames), resolutionState(other.resolutionState),
      capability(other.capability) {
}

SingerInfoData::~SingerInfoData() = default;

bool SingerInfoData::operator==(const SingerInfoData &other) const {
    return identifier == other.identifier && name == other.name && speakers == other.speakers &&
           languages == other.languages && defaultLanguage == other.defaultLanguage &&
           defaultDict == other.defaultDict &&
           conversionLanguages == other.conversionLanguages &&
           conversionLanguagesKnown == other.conversionLanguagesKnown &&
           localizedNames == other.localizedNames &&
           resolutionState == other.resolutionState && capability == other.capability;
}

bool SingerInfoData::operator!=(const SingerInfoData &other) const {
    return !(*this == other);
}

bool SingerInfoData::isEmpty() const {
    return identifier.isEmpty() && name.isEmpty() && speakers.isEmpty() && languages.isEmpty() &&
           defaultLanguage.isEmpty() && defaultDict.isEmpty();
}

SingerInfo::SingerInfo() : d(new SingerInfoData()) {
}

SingerInfo::SingerInfo(SingerIdentifier identifier, QString name, QList<SpeakerInfo> speakers,
                       QList<LanguageInfo> languages, QString defaultLanguage, QString defaultDict)
    : d(new SingerInfoData(std::move(identifier), std::move(name), std::move(speakers),
                           std::move(languages), std::move(defaultLanguage),
                           std::move(defaultDict))) {
}

SingerInfo::SingerInfo(const SingerInfo &other) = default;

SingerInfo::SingerInfo(SingerInfo &&other) noexcept : d(std::move(other.d)) {
}

SingerInfo &SingerInfo::operator=(const SingerInfo &other) = default;

SingerInfo &SingerInfo::operator=(SingerInfo &&other) noexcept {
    if (this != &other) {
        swap(other);
    }
    return *this;
}

SingerIdentifier SingerInfo::identifier() const {
    return d->identifier;
}

QString SingerInfo::name() const {
    return d->name;
}

QMap<QString, QString> SingerInfo::localizedNames() const {
    return d->localizedNames;
}

QString SingerInfo::displayName(const QString &bcp47Locale) const {
    return lite::Support::lookupLocalizedText(d->localizedNames, d->name, bcp47Locale);
}

QString SingerInfo::displayName(const QStringList &bcp47Locales) const {
    return lite::Support::lookupLocalizedText(d->localizedNames, d->name, bcp47Locales);
}

QString SingerInfo::singerId() const {
    return d->identifier.singerId;
}

QString SingerInfo::packageId() const {
    return d->identifier.packageId;
}

QVersionNumber SingerInfo::packageVersion() const {
    return d->identifier.packageVersion;
}

QList<SpeakerInfo> SingerInfo::speakers() const {
    return d->speakers;
}

QList<LanguageInfo> SingerInfo::languages() const {
    return d->languages;
}

QString SingerInfo::g2pId(const QString &language) const {
    for (const auto &lang : d->languages) {
        if (language == lang.id())
            return lang.g2p();
    }
    return QStringLiteral("unknown");
}

QString SingerInfo::defaultLyricForLanguage(const QString &language) const {
    for (const auto &lang : d->languages) {
        if (language == lang.id())
            return lang.defaultLyric();
    }
    return {};
}

QString SingerInfo::defaultLanguage() const {
    return d->defaultLanguage;
}

QString SingerInfo::defaultG2pId() const {
    return this->g2pId(this->defaultLanguage());
}

QString SingerInfo::defaultDict() const {
    return d->defaultDict;
}

bool SingerInfo::hasConversionLanguages() const {
    return d->conversionLanguagesKnown;
}

QStringList SingerInfo::conversionLanguages() const {
    return d->conversionLanguages;
}

void SingerInfo::setConversionLanguages(const QStringList &languages) {
    d->conversionLanguages = languages;
    d->conversionLanguagesKnown = true;
}

ResolutionState SingerInfo::resolutionState() const {
    return d->resolutionState;
}

const std::optional<SingerCapabilitySummary> &SingerInfo::capability() const {
    return d->capability;
}

void SingerInfo::setCapability(std::optional<SingerCapabilitySummary> cap) {
    d->capability = std::move(cap);
}

void SingerInfo::setIdentifier(const SingerIdentifier &identifier) {
    d->identifier = identifier;
}

void SingerInfo::setName(const QString &name) {
    d->name = name;
}

void SingerInfo::setLocalizedNames(const QMap<QString, QString> &names) {
    d->localizedNames = names;
}

void SingerInfo::setSpeakers(const QList<SpeakerInfo> &speakers) {
    d->speakers = speakers;
}

void SingerInfo::setLanguages(const QList<LanguageInfo> &languages) {
    d->languages = languages;
}

void SingerInfo::setDefaultLanguage(const QString &defaultLanguage) {
    d->defaultLanguage = defaultLanguage;
}

void SingerInfo::setDefaultDict(const QString &defaultDict) {
    d->defaultDict = defaultDict;
}

void SingerInfo::setResolutionState(ResolutionState state) {
    d->resolutionState = state;
}

void SingerInfo::addSpeaker(const SpeakerInfo &speaker) {
    d->speakers.append(speaker);
}

void SingerInfo::addLanguage(const LanguageInfo &language) {
    d->languages.append(language);
}

bool SingerInfo::isEmpty() const {
    return d->isEmpty();
}

bool SingerInfo::isShared() const {
    return d->ref.loadRelaxed() != 1;
}

void SingerInfo::swap(SingerInfo &other) noexcept {
    qSwap(d, other.d);
}

bool SingerInfo::operator==(const SingerInfo &other) const {
    return d == other.d || *d == *other.d;
}

bool SingerInfo::operator!=(const SingerInfo &other) const {
    return !(*this == other);
}

QString SingerInfo::toString() const {
    QStringList speakers;
    speakers.reserve(d->speakers.size());
    for (const SpeakerInfo &speaker : d->speakers) {
        speakers.append(speaker.toString());
    }
    QStringList languages;
    languages.reserve(d->languages.size());
    for (const LanguageInfo &language : d->languages) {
        languages.append(language.toString());
    }

    static const char *stateStr[] = {"Resolved", "Pending", "Missing"};
    const auto stateIdx = static_cast<int>(d->resolutionState);
    const auto stateName = (stateIdx >= 0 && stateIdx <= 2)
                               ? QString::fromLatin1(stateStr[stateIdx])
                               : QStringLiteral("Unknown");

    QString capStr = QStringLiteral("(none)");
    if (d->capability) {
        capStr =
            QStringLiteral("mixableSpeakers=[%1], speakerConsistency=%2, acousticParameters=[%3], "
                           "effectivePhonemesCount=%4, phonemeConsistency=%5, phonemeDegraded=%6")
                .arg(d->capability->mixableSpeakers.join(", "))
                .arg(SingerCapabilitySummary::consistencyText(d->capability->speakerConsistency))
                .arg(d->capability->acousticParameters.value_or(QStringList()).join(", "))
                .arg(d->capability->effectivePhonemes.size())
                .arg(SingerCapabilitySummary::consistencyText(d->capability->phonemeConsistency))
                .arg(d->capability->phonemeDegraded);
    }

    return QString("SingerInfo(name=%1, identifier=%2, speakers=[%3], "
                   "languages=[%4], defaultLanguage=%5, defaultDict=%6, "
                   "conversionLanguages=[%9], resolutionState=%7, "
                   "capability=%8)")
        .arg(d->name)
        .arg(d->identifier.singerId)
        .arg(speakers.join(", "))
        .arg(languages.join(", "))
        .arg(d->defaultLanguage)
        .arg(d->defaultDict)
        .arg(stateName)
        .arg(capStr)
        .arg(d->conversionLanguages.join(", "));
}

void swap(SingerInfo &first, SingerInfo &second) noexcept {
    first.swap(second);
}
