#include <lite/Language/G2pConvertRunner.h>
#include <algorithm>

std::vector<srt::g2p::G2pRes>
    G2pConvertRunner::convert(const srt::g2p::LanguageService &service,
                              const std::vector<srt::g2p::G2pInput> &requests) {
    return service.convertLyric(requests);
}

QStringList G2pConvertRunner::pronunciationCandidates(const QString &pronunciation,
                                                     const std::vector<std::string> &raw) {
    QStringList candidates;
    candidates.reserve(static_cast<qsizetype>(raw.size()));
    for (const auto &value : raw)
        candidates.append(QString::fromStdString(value));

    const auto tokens = pronunciation.split(u' ', Qt::SkipEmptyParts);
    if (tokens.isEmpty())
        return candidates;
    for (auto &candidate : candidates)
        candidate = candidate.trimmed();
    candidates.removeAll(QString());

    // Some dictionaries return the phonemes of one reading as separate candidates.
    if (!candidates.isEmpty() && std::ranges::all_of(candidates, [&](const QString &candidate) {
            return candidate == pronunciation || tokens.contains(candidate);
        }))
        return {pronunciation};
    return candidates;
}
