#include "Modules/FillLyric/Utils/TextTagger.h"

#include "Model/AppOptions/Options/FillLyricOption.h"
#include "Modules/FillLyric/Utils/TaggerRuleOrder.h"

#include "LyricRuleFiles.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <re2/re2.h>

namespace FillLyric {
    struct TaggerEntry {
        std::string type;
        std::vector<std::string> value;
        std::string tag;
        bool discard = false;
    };

    class ITaggerRule {
    public:
        virtual ~ITaggerRule() = default;
        virtual void apply(std::vector<TaggerResult> &input) const = 0;
    };

    class RegexTaggerRule : public ITaggerRule {
    public:
        RegexTaggerRule(const std::string &language, const TaggerEntry &entry)
            : m_language(language), m_entry(entry) {
            RE2::Options options;
            options.set_encoding(RE2::Options::EncodingUTF8);
            options.set_log_errors(false);
            options.set_max_mem(8 << 20);

            std::string merged;
            for (size_t i = 0; i < entry.value.size(); ++i) {
                if (i > 0)
                    merged += "|";
                merged += entry.value[i];
            }
            m_regex = std::make_unique<RE2>(merged, options);
        }

        bool valid() const {
            return m_regex->ok();
        }

        void apply(std::vector<TaggerResult> &input) const override {
            if (!m_regex || !m_regex->ok())
                return;
            for (auto &item : input) {
                if (item.language == "unknown" && RE2::FullMatch(item.lyric, *m_regex)) {
                    item.language = m_language;
                    item.tag = m_entry.tag;
                    item.discard = m_entry.discard;
                }
            }
        }

    private:
        std::string m_language;
        TaggerEntry m_entry;
        std::unique_ptr<RE2> m_regex;
    };

    class ArrayTaggerRule : public ITaggerRule {
    public:
        ArrayTaggerRule(const std::string &language, const TaggerEntry &entry)
            : m_language(language), m_entry{entry.type, {}, entry.tag, entry.discard} {
            m_set.reserve(entry.value.size());
            m_set.insert(entry.value.begin(), entry.value.end());
        }

        void apply(std::vector<TaggerResult> &input) const override {
            for (auto &item : input) {
                if (item.language == "unknown" && m_set.count(item.lyric)) {
                    item.language = m_language;
                    item.tag = m_entry.tag;
                    item.discard = m_entry.discard;
                }
            }
        }

    protected:
        std::string m_language;
        TaggerEntry m_entry;
        std::unordered_set<std::string> m_set;
    };

    struct TaggerConfig {
        std::string language;
        std::vector<std::shared_ptr<const ITaggerRule>> rules;
        QList<TaggerEntryInfo> entryInfos; // keep original info for ruleInfoList()
        bool builtin = true;
        bool enabled = true;
    };

    static std::vector<TaggerConfig> g_taggers;
    static std::filesystem::path g_dictRootDir;
    static std::recursive_mutex g_taggerMutex;

    bool TextTagger::ensureInitialized(QString *error) {
        const std::scoped_lock lock(g_taggerMutex);
        if (!g_taggers.empty())
            return true;
        const auto path = RuleFiles::directory(QStringLiteral("tagger"));
        return init(path, path, error);
    }

    static std::filesystem::path findDictFile(const std::filesystem::path &dictRootDir,
                                              const QString &filename) {
        const auto native = StringUtils::qstr_to_path(filename);
        std::error_code ec;
        for (std::filesystem::recursive_directory_iterator it(dictRootDir, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (it->path().filename() == native && it->is_regular_file(ec))
                return it->path();
        }
        return {};
    }

    static bool appendRule(TaggerConfig &config, const TaggerEntryInfo &info,
                           const std::filesystem::path &dictionaryRoot) {
        if (info.values.isEmpty())
            return false;
        TaggerEntry entry;
        entry.type = info.type.toStdString();
        entry.tag = info.tag.toStdString();
        entry.discard = info.discard;
        if (info.type == QStringLiteral("dict")) {
            for (const auto &filename : info.values) {
                const auto path = findDictFile(dictionaryRoot, filename);
                if (path.empty())
                    return false;
                std::ifstream file(path);
                const auto before = entry.value.size();
                std::string line;
                while (std::getline(file, line)) {
                    const auto tab = line.find('\t');
                    if (tab != std::string::npos && tab > 0)
                        entry.value.push_back(line.substr(0, tab));
                }
                if (file.bad() || !file.eof() || entry.value.size() == before)
                    return false;
            }
        } else {
            for (const auto &value : info.values)
                entry.value.push_back(value.toStdString());
        }
        if (entry.type == "regex") {
            auto rule = std::make_shared<RegexTaggerRule>(config.language, entry);
            if (!rule->valid())
                return false;
            config.rules.push_back(std::move(rule));
        } else if (entry.type == "array" || entry.type == "dict") {
            config.rules.push_back(std::make_shared<ArrayTaggerRule>(config.language, entry));
        } else {
            return false;
        }
        config.entryInfos.append(info);
        return true;
    }

    bool TextTagger::init(const std::filesystem::path &configDir,
                          const std::filesystem::path &dictRootDir, QString *error) {
        std::vector<TaggerConfig> candidate;
        const auto parse = [&](const QString &, const QJsonObject &obj) {
            TaggerConfig cfg;
            cfg.language = obj["language"].toString().toStdString();
            const auto rules = obj["tagger"].toArray();
            if (cfg.language.empty() || rules.isEmpty())
                return false;
            for (const auto &item : rules) {
                const auto object = item.toObject();
                if (!object["tag"].isString() ||
                    (object.contains("discard") && !object["discard"].isBool()))
                    return false;
                TaggerEntryInfo info;
                info.type = object["type"].toString();
                info.tag = object["tag"].toString();
                info.discard = object["discard"].toBool();
                const auto values = object["value"].toArray();
                for (const auto &value : values) {
                    if (!value.isString())
                        return false;
                    info.values.append(value.toString());
                }
                if (!appendRule(cfg, info, dictRootDir))
                    return false;
            }
            candidate.push_back(std::move(cfg));
            return true;
        };
        if (!RuleFiles::load(configDir, error, parse))
            return false;
        const std::scoped_lock lock(g_taggerMutex);
        g_dictRootDir = dictRootDir;
        g_taggers.swap(candidate);
        return true;
    }

    std::vector<TaggerResult> TextTagger::tag(const std::vector<std::string> &input, bool discard,
                                              const std::vector<std::string> &priorityLanguages) {
        if (input.empty())
            return {};

        const std::scoped_lock lock(g_taggerMutex);
        ensureInitialized();

        std::vector<TaggerResult> result;
        result.reserve(input.size());
        for (const auto &lyric : input)
            result.emplace_back(lyric);

        std::vector<size_t> order;
        order.reserve(g_taggers.size());

        std::unordered_set<size_t> added;
        for (const auto &lang : priorityLanguages) {
            for (size_t i = 0; i < g_taggers.size(); ++i) {
                if (g_taggers[i].language == lang && added.find(i) == added.end()) {
                    order.push_back(i);
                    added.insert(i);
                }
            }
        }
        for (size_t i = 0; i < g_taggers.size(); ++i) {
            if (added.find(i) == added.end())
                order.push_back(i);
        }

        for (const auto idx : order) {
            if (!g_taggers[idx].enabled)
                continue;
            for (const auto &rule : g_taggers[idx].rules) {
                rule->apply(result);
            }
        }

        if (discard) {
            result.erase(std::remove_if(result.begin(), result.end(),
                                        [](const TaggerResult &r) { return r.discard; }),
                         result.end());
        }

        return result;
    }

    void TextTagger::setBuiltinEnabled(const QMap<QString, bool> &enabledMap) {
        const std::scoped_lock lock(g_taggerMutex);
        if (!ensureInitialized())
            return;
        for (auto &cfg : g_taggers) {
            if (!cfg.builtin)
                continue;
            const auto key = QString::fromStdString(cfg.language);
            cfg.enabled = enabledMap.value(key, true);
        }
    }

    QString TextTagger::validateCustomRules(const QList<CustomTaggerRule> &rules) {
        const std::scoped_lock lock(g_taggerMutex);
        QString error;
        if (!ensureInitialized(&error))
            return error;

        for (const auto &rule : rules) {
            for (const auto &entry : rule.entries) {
                if (entry.type != QStringLiteral("dict"))
                    continue;
                for (const auto &filename : entry.value) {
                    if (findDictFile(g_dictRootDir, filename).empty()) {
                        return QCoreApplication::translate("TextTagger",
                                                           "Tagger dictionary was not found: %1")
                            .arg(filename);
                    }
                }
            }
        }
        return {};
    }

    bool TextTagger::setCustomRules(const QList<CustomTaggerRule> &rules) {
        const auto publish = prepareCustomRules(rules);
        if (!publish)
            return false;
        publish();
        return true;
    }

    std::function<void()> TextTagger::prepareCustomRules(const QList<CustomTaggerRule> &rules) {
        const std::scoped_lock lock(g_taggerMutex);
        if (!ensureInitialized())
            return {};

        std::vector<TaggerConfig> customTaggers;
        customTaggers.reserve(static_cast<size_t>(rules.size()));

        for (const auto &rule : rules) {
            TaggerConfig cfg;
            cfg.language = rule.language.toStdString();
            cfg.builtin = false;
            cfg.enabled = rule.enabled;

            for (const auto &entry : rule.entries) {
                if (!appendRule(cfg, {entry.type, entry.tag, entry.value, entry.discard},
                                g_dictRootDir))
                    return {};
            }

            if (cfg.rules.empty())
                return {};
            customTaggers.push_back(std::move(cfg));
        }

        return [custom = std::move(customTaggers)] {
            const std::scoped_lock publishLock(g_taggerMutex);
            std::erase_if(g_taggers, [](const auto &rule) { return !rule.builtin; });
            g_taggers.insert(g_taggers.end(), custom.begin(), custom.end());
        };
    }

    QStringList TextTagger::builtinLanguages() {
        const std::scoped_lock lock(g_taggerMutex);
        if (!ensureInitialized())
            return {};
        QStringList languages;
        for (const auto &cfg : g_taggers) {
            if (cfg.builtin)
                languages.append(QString::fromStdString(cfg.language));
        }
        return languages;
    }

    void TextTagger::setRuleOrder(const QStringList &order) {
        const std::scoped_lock lock(g_taggerMutex);
        if (order.isEmpty() || !ensureInitialized())
            return;

        QList<TaggerRuleIdentity> identities;
        identities.reserve(static_cast<qsizetype>(g_taggers.size()));
        for (const auto &config : g_taggers) {
            identities.append({
                .language = QString::fromStdString(config.language),
                .builtin = config.builtin,
            });
        }

        std::vector<TaggerConfig> reordered;
        reordered.reserve(g_taggers.size());
        for (const int index : TaggerRuleOrder::resolve(order, identities))
            reordered.push_back(std::move(g_taggers[static_cast<size_t>(index)]));

        g_taggers = std::move(reordered);
    }

    QList<TaggerRuleInfo> TextTagger::ruleInfoList() {
        const std::scoped_lock lock(g_taggerMutex);
        if (!ensureInitialized())
            return {};
        QList<TaggerRuleInfo> list;
        for (const auto &cfg : g_taggers) {
            TaggerRuleInfo info;
            info.language = QString::fromStdString(cfg.language);
            info.builtin = cfg.builtin;
            info.enabled = cfg.enabled;
            info.entries = cfg.entryInfos;
            list.append(info);
        }
        return list;
    }
}
