#include "PhonemeResolver.h"

#include <lite/ProjectModel/AppModel/NoteWordCascade.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <synthrt/S2P/LuaOnsetMarker.h>
#include <synthrt/S2P/LuaScript.h>
#include <synthrt/S2P/RuleOnsetMarker.h>

#include <QFile>

#include <algorithm>
#include <sstream>

namespace Automation {
    struct PhonemeResolver::Marker {
        std::unique_ptr<srt::s2p::RuleOnsetMarker> rule;
        std::unique_ptr<srt::s2p::LuaOnsetMarker> lua;

        std::vector<bool> mark(const std::vector<std::string> &symbols) const {
            if (rule)
                return rule->mark(symbols);
            auto result = lua->mark(symbols);
            return result ? std::move(result.value()) : std::vector<bool>{};
        }
    };

    PhonemeResolver::PhonemeResolver(const SingingClip &clip) : m_clip(clip) {
    }

    std::shared_ptr<PhonemeResolver::Marker> PhonemeResolver::markerFor(const QString &language) {
        if (const auto cached = m_markers.value(language))
            return cached;
        const auto singer = m_clip.singerInfo();
        if (singer.resolutionState() != ResolutionState::Resolved)
            return {};
        for (const auto &info : singer.languages()) {
            if (info.id() != language || info.onsetFile().isEmpty())
                continue;
            QFile file(info.onsetFile());
            if (!file.open(QIODevice::ReadOnly))
                return {};
            auto marker = std::make_shared<Marker>();
            const auto mode = info.onsetMode();
            if (mode == QStringLiteral("custom") || mode == QStringLiteral("lua")) {
                auto script = srt::s2p::LuaScript::create(file.readAll().toStdString(),
                                                          language.toStdString());
                if (!script)
                    return {};
                auto lua = srt::s2p::LuaOnsetMarker::create(*script.value());
                if (!lua)
                    return {};
                marker->lua = std::move(lua.value());
            } else {
                std::istringstream stream(file.readAll().toStdString());
                auto rule = srt::s2p::RuleOnsetMarker::create(stream);
                if (!rule)
                    return {};
                marker->rule = std::move(rule.value());
            }
            m_markers.insert(language, marker);
            return marker;
        }
        return {};
    }

    std::optional<AutomationError> PhonemeResolver::resolve(Phonemes &phonemes,
                                                            PhonemeInputMode mode,
                                                            const QString &noteLanguage,
                                                            const QString &path) {
        auto &names = phonemes.nameSeq.edited;
        const auto &offsets = phonemes.offsetSeq.edited;
        if (!offsets.isEmpty() &&
            (offsets.size() != names.size() || !std::is_sorted(offsets.cbegin(), offsets.cend()))) {
            return AutomationError::invalidArgument(
                path, QStringLiteral("Provide nondecreasing offsets for every phoneme or none"));
        }
        const auto language =
            NoteWordCascade::resolvedLanguage(noteLanguage, m_clip.fallbackLanguage());
        for (qsizetype i = 0; i < names.size(); ++i) {
            auto &name = names[i];
            name.name = name.name.trimmed();
            if (name.name.isEmpty()) {
                return AutomationError::invalidArgument(path + QStringLiteral(".%1.symbol").arg(i),
                                                        QStringLiteral("Phoneme symbol is blank"));
            }
            if (name.language.isEmpty())
                name.language = language;
            if (name.language.trimmed().isEmpty()) {
                return AutomationError::invalidArgument(
                    path + QStringLiteral(".%1.language").arg(i),
                    QStringLiteral("Specify a nonempty language for this phoneme"));
            }
        }
        if (mode == PhonemeInputMode::InferOnsets) {
            // A rule can match adjacent symbols, but cannot span a language change.
            for (qsizetype first = 0; first < names.size();) {
                const auto &id = names.at(first).language;
                std::vector<std::string> symbols;
                auto end = first;
                while (end < names.size() && names.at(end).language == id)
                    symbols.push_back(names.at(end++).name.toStdString());
                const auto marker = markerFor(id);
                const auto flags = marker ? marker->mark(symbols) : std::vector<bool>{};
                if (flags.size() != symbols.size()) {
                    return AutomationError::invalidArgument(
                        path + QStringLiteral(".%1.onset").arg(first),
                        QStringLiteral("Cannot infer onsets for language '%1' with this singer. "
                                       "Specify onset explicitly.")
                            .arg(id));
                }
                for (auto i = first; i < end; ++i)
                    names[i].isOnset = flags[i - first];
                first = end;
            }
        }
        if (std::none_of(names.cbegin(), names.cend(), [](const auto &p) { return p.isOnset; })) {
            return AutomationError::invalidArgument(
                path, QStringLiteral("Mark at least one phoneme with onset=true"));
        }
        return std::nullopt;
    }
}
