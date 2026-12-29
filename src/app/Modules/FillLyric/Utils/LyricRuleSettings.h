#pragma once

#include "Model/AppOptions/Options/FillLyricOption.h"
#include "TextSplitter.h"
#include "TextTagger.h"
#include <QCoreApplication>

namespace FillLyric {
    // Both engines must accept the candidates before changing the running configuration.
    [[nodiscard]] inline std::function<void()> prepareRuleSettings(const FillLyricOption &value,
                                                                   QString *error = nullptr) {
        if (!TextSplitter::ensureInitialized(error) || !TextTagger::ensureInitialized(error))
            return {};
        auto splitter = TextSplitter::prepareCustomRules(value.customSplitterRules);
        auto tagger = TextTagger::prepareCustomRules(value.customTaggerRules);
        if (!splitter || !tagger) {
            if (error) {
                *error = TextTagger::validateCustomRules(value.customTaggerRules);
                if (error->isEmpty())
                    *error = QCoreApplication::translate(
                        "LyricRules",
                        "Could not load the saved lyric rules. Check the rules and dictionaries.");
            }
            return {};
        }
        return [value, splitter = std::move(splitter), tagger = std::move(tagger)] {
            TextSplitter::setBuiltinEnabled(value.builtinSplitterEnabled);
            splitter();
            TextSplitter::setRuleOrder(value.splitterOrder);
            TextTagger::setBuiltinEnabled(value.builtinTaggerEnabled);
            tagger();
            TextTagger::setRuleOrder(value.taggerOrder);
        };
    }
}
