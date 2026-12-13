#include "Modules/FillLyric/Utils/G2pService.h"

#include <QLoggingCategory>

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

#include <synthrt/G2P/LanguageService.h>

#include "Modules/FillLyric/Utils/TextTagger.h"
#include <lite/Language/G2pConvertRunner.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>
Q_LOGGING_CATEGORY(logFillG2p, "fill.g2p")

namespace FillLyric {
    namespace {
        std::vector<std::string> toStdVector(const QStringList &values) {
            std::vector<std::string> result;
            result.reserve(static_cast<size_t>(values.size()));
            for (const auto &value : values)
                result.push_back(value.toStdString());
            return result;
        }
    }

    G2pService::G2pService(SingerIdentifier singer,
                           const srt::g2p::LanguageService &languageService)
        : m_singer(std::move(singer)) {
        Q_UNUSED(languageService);
    }

    QList<G2pResult> G2pService::convert(const QList<LangNote> &notes,
                                         const LyricLanguageContext &context) const {

        // Pre-fill results: all notes default to original lyric preservation
        // (pronunciation=lyric, candidates={lyric}) per ds-session.md §206.
        // This guarantees the returned list is the same length as the input so
        // callers do not go out of bounds. G2P fallback is forbidden by
        // ds-session.md §196; on failure the host only preserves the lyric.
        QList<G2pResult> results;
        results.reserve(notes.size());
        for (const auto &note : notes) {
            G2pResult fallback;
            fallback.language = note.language;
            fallback.pronunciation = note.lyric;
            fallback.candidates = {note.lyric};
            results.append(fallback);
        }

        if (notes.isEmpty())
            return results;

        std::vector<std::string> taggerInput;
        taggerInput.reserve(notes.size());
        for (const auto &note : notes)
            taggerInput.push_back(note.lyric.toStdString());

        const auto taggerRes = TextTagger::tag(taggerInput, false, toStdVector(context.priorityLanguages()));

        if (m_singer.isEmpty()) {
            qCWarning(logFillG2p)
                << "Singer identifier is empty; keeping original lyric for all notes";
            return results;
        }

        // Group by resolved language (preserving first-seen order):
        // language -> [(noteIndex, lyricUtf8), ...].
        // lyric has its trailing '+' stripped, matching the old implementation
        // (which chopped the trailing '+' before fromRoute).
        std::map<QString, std::vector<std::pair<int, std::string>>> langGroups;
        const int commonCount = qMin(static_cast<int>(taggerRes.size()), notes.size());
        for (int i = 0; i < commonCount; i++) {
            const auto language =
                notes[i].language == QStringLiteral("unknown")
                    ? context.resolvedNoteLanguage(QString::fromStdString(taggerRes[i].language))
                    : notes[i].language;

            // The resolved language describes the intent of the lyric, not the
            // outcome of the conversion, so it is recorded before any route is
            // attempted. A route failure then keeps the declaration and only
            // preserves the raw lyric.
            results[i].language = language;

            auto lyric = notes[i].lyric;
            while (lyric.endsWith('+'))
                lyric.chop(1);

            // No language means no route, so the lyric is kept as-is instead of
            // asking the language service about an empty id.
            if (language.isEmpty())
                continue;

            langGroups[language].emplace_back(i, lyric.toStdString());
        }

        if (langGroups.empty())
            return results;

        auto &engine = SynthrtEngine::instance();
        for (const auto &[language, entries] : langGroups) {
            std::vector<srt::g2p::G2pInput> inputs;
            inputs.reserve(entries.size());
            for (const auto &entry : entries) {
                srt::g2p::G2pInput input;
                input.lyric = entry.second;
                inputs.push_back(std::move(input));
            }

            auto exp = engine.convertG2p(m_singer, language, inputs);
            if (!exp) {
                qCWarning(logFillG2p) << "Failed to convert G2P for language" << language << ":"
                                      << QString::fromStdString(exp.error().message());
                continue; // Keep original lyric for this language
            }

            const auto &outcomes = *exp;
            if (outcomes.size() != entries.size()) {
                qCWarning(logFillG2p)
                    << "convertG2p returned" << outcomes.size() << "outcomes for" << entries.size()
                    << "requests; keeping original lyric for unmatched notes";
            }

            const auto coveredCount = std::min(outcomes.size(), entries.size());
            for (size_t i = 0; i < coveredCount; i++) {
                const auto noteIdx = entries[i].first;
                auto &result = results[noteIdx];
                const auto &outcome = outcomes[i];
                result.g2pId = QString::fromStdString(outcome.g2pId);
                result.pronunciation = QString::fromStdString(outcome.pronunciation);
                result.candidates = G2pConvertRunner::pronunciationCandidates(
                    result.pronunciation, outcome.candidates);
            }
        }

        return results;
    }
} // namespace FillLyric
