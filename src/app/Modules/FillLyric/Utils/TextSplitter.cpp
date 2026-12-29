#include "Modules/FillLyric/Utils/TextSplitter.h"

#include "Model/AppOptions/Options/FillLyricOption.h"
#include "LyricRuleFiles.h"

#include <mutex>
#include <memory>

#include <QJsonArray>

#include <re2/re2.h>

namespace FillLyric {
    struct SplitterConfig {
        std::string name;
        std::vector<std::shared_ptr<const RE2>> regexes;
        QStringList regexPatterns; // keep original patterns for ruleInfoList()
        bool builtin = true;
        bool enabled = true;
    };

    static std::vector<SplitterConfig> g_splitters;
    static std::recursive_mutex g_splitterMutex;

    bool TextSplitter::ensureInitialized(QString *error) {
        const std::scoped_lock lock(g_splitterMutex);
        return !g_splitters.empty() ||
               init(RuleFiles::directory(QStringLiteral("splitter")), error);
    }

    static std::vector<std::string> splitWithPattern(const std::string &text, const RE2 &regex) {
        std::vector<std::string> result;

        re2::StringPiece textPiece(text);
        re2::StringPiece match;
        size_t last_end = 0;

        while (RE2::FindAndConsume(&textPiece, regex, &match)) {
            if (match.empty()) {
                return {text};
            }

            const size_t match_start = match.data() - text.data();

            if (match_start > last_end) {
                result.emplace_back(text.data() + last_end, match_start - last_end);
            }

            result.emplace_back(match.data(), match.size());
            last_end = match_start + match.size();
        }

        if (last_end < text.size()) {
            result.emplace_back(text.data() + last_end, text.size() - last_end);
        }

        if (result.empty()) {
            result.emplace_back(text);
        }

        return result;
    }

    bool TextSplitter::init(const std::filesystem::path &configDir, QString *error) {
        std::vector<SplitterConfig> candidate;
        RE2::Options options;
        options.set_encoding(RE2::Options::EncodingUTF8);
        options.set_log_errors(false);
        options.set_max_mem(8 << 20);

        const auto parse = [&](const QString &name, const QJsonObject &obj) {
            SplitterConfig cfg;
            cfg.name = name.toStdString();
            const auto patterns = obj["regexes"].toArray();
            if (patterns.isEmpty())
                return false;
            for (const auto &item : patterns) {
                const auto pattern = item.toString();
                auto re = std::make_shared<RE2>(pattern.toStdString(), options);
                if (!re->ok() || re->NumberOfCapturingGroups() < 1)
                    return false;
                cfg.regexes.push_back(std::move(re));
                cfg.regexPatterns.append(pattern);
            }
            candidate.push_back(std::move(cfg));
            return true;
        };
        if (!RuleFiles::load(configDir, error, parse))
            return false;
        const std::scoped_lock lock(g_splitterMutex);
        g_splitters.swap(candidate);
        return true;
    }

    std::vector<std::string> TextSplitter::split(const std::string &input) {
        if (input.empty())
            return {};
        return split(std::vector<std::string>{input});
    }

    std::vector<std::string> TextSplitter::split(const std::vector<std::string> &input) {
        if (input.empty())
            return {};

        const std::scoped_lock lock(g_splitterMutex);
        if (!ensureInitialized())
            return input;

        std::vector<std::string> current = input;

        for (const auto &splitter : g_splitters) {
            if (!splitter.enabled)
                continue;

            for (const auto &regex : splitter.regexes) {
                std::vector<std::string> next;
                next.reserve(current.size() * 2);

                for (const auto &segment : current) {
                    auto parts = splitWithPattern(segment, *regex);
                    next.insert(next.end(), std::make_move_iterator(parts.begin()),
                                std::make_move_iterator(parts.end()));
                }

                current = std::move(next);
            }
        }

        return current;
    }

    void TextSplitter::setBuiltinEnabled(const QMap<QString, bool> &enabledMap) {
        const std::scoped_lock lock(g_splitterMutex);
        if (!ensureInitialized())
            return;
        for (auto &cfg : g_splitters) {
            if (!cfg.builtin)
                continue;
            const auto key = QString::fromStdString(cfg.name);
            // Missing key means enabled
            cfg.enabled = enabledMap.value(key, true);
        }
    }

    void TextSplitter::setCustomRules(const QList<CustomSplitterRule> &rules) {
        if (const auto publish = prepareCustomRules(rules))
            publish();
    }

    std::function<void()> TextSplitter::prepareCustomRules(const QList<CustomSplitterRule> &rules) {
        const std::scoped_lock lock(g_splitterMutex);
        if (!ensureInitialized())
            return {};

        RE2::Options options;
        options.set_encoding(RE2::Options::EncodingUTF8);
        options.set_log_errors(false);
        options.set_max_mem(8 << 20);

        // Separate rules by order: negative order goes before builtins, non-negative after
        std::vector<SplitterConfig> prependRules;
        std::vector<SplitterConfig> appendRules;

        for (const auto &rule : rules) {
            SplitterConfig cfg;
            cfg.name = rule.name.toStdString();
            cfg.builtin = false;
            cfg.enabled = rule.enabled;

            for (const auto &pattern : rule.regexes) {
                auto re = std::make_shared<RE2>(pattern.toStdString(), options);
                if (!re->ok() || re->NumberOfCapturingGroups() < 1)
                    return {};
                cfg.regexes.push_back(std::move(re));
                cfg.regexPatterns.append(pattern);
            }

            if (cfg.regexes.empty())
                return {};

            if (rule.order < 0)
                prependRules.push_back(std::move(cfg));
            else
                appendRules.push_back(std::move(cfg));
        }

        return [prepend = std::move(prependRules), append = std::move(appendRules)] {
            const std::scoped_lock publishLock(g_splitterMutex);
            std::erase_if(g_splitters, [](const auto &rule) { return !rule.builtin; });
            g_splitters.insert(g_splitters.begin(), prepend.begin(), prepend.end());
            g_splitters.insert(g_splitters.end(), append.begin(), append.end());
        };
    }

    QStringList TextSplitter::builtinNames() {
        const std::scoped_lock lock(g_splitterMutex);
        if (!ensureInitialized())
            return {};
        QStringList names;
        for (const auto &cfg : g_splitters) {
            if (cfg.builtin)
                names.append(QString::fromStdString(cfg.name));
        }
        return names;
    }

    void TextSplitter::setRuleOrder(const QStringList &order) {
        const std::scoped_lock lock(g_splitterMutex);
        if (order.isEmpty() || !ensureInitialized())
            return;

        std::vector<SplitterConfig> reordered;
        reordered.reserve(g_splitters.size());

        // Add rules in the specified order
        for (const auto &name : order) {
            const auto nameStd = name.toStdString();
            for (auto &cfg : g_splitters) {
                if (cfg.name == nameStd) {
                    reordered.push_back(std::move(cfg));
                    break;
                }
            }
        }

        // Append any rules not in the order list (new builtins, etc.)
        for (auto &cfg : g_splitters) {
            if (!cfg.regexes.empty()) // not moved
                reordered.push_back(std::move(cfg));
        }

        g_splitters = std::move(reordered);
    }

    QList<SplitterRuleInfo> TextSplitter::ruleInfoList() {
        const std::scoped_lock lock(g_splitterMutex);
        if (!ensureInitialized())
            return {};
        QList<SplitterRuleInfo> list;
        for (const auto &cfg : g_splitters) {
            SplitterRuleInfo info;
            info.name = QString::fromStdString(cfg.name);
            info.regexes = cfg.regexPatterns;
            info.builtin = cfg.builtin;
            info.enabled = cfg.enabled;
            list.append(info);
        }
        return list;
    }
}
