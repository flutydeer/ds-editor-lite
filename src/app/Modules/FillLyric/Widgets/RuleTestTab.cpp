#include "RuleTestTab.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"
#include "Modules/FillLyric/Utils/TextTagger.h"

namespace FillLyric {
    RuleTestTab::RuleTestTab(QWidget *parent) : LyricRulePage(parent) {
        setObjectName(QStringLiteral("RuleTestTab"));
        loadPage(QStringLiteral("qrc:/ui/LyricRuleTest.qml"));
    }

    RuleTestTab::~RuleTestTab() {
        setSource({});
    }

    void RuleTestTab::runTest(const QString &text) {
        const auto input = text.trimmed();
        m_splitOutput.clear();
        m_tagOutput.clear();
        if (!input.isEmpty()) {
            const auto split = TextSplitter::split(input.toStdString());
            QStringList tokens;
            tokens.reserve(split.size());
            for (const auto &token : split)
                tokens.append(QString::fromStdString(token));
            m_splitOutput =
                tr("Token count: %L1\n").arg(split.size()) + tokens.join(QStringLiteral(" | "));

            const auto tagged = TextTagger::tag(split);
            QStringList lines;
            lines.reserve(tagged.size());
            for (const auto &result : tagged)
                lines.append(QStringLiteral("%1  [lang=%2, tag=%3%4]")
                                 .arg(QString::fromStdString(result.lyric),
                                      QString::fromStdString(result.language),
                                      QString::fromStdString(result.tag),
                                      result.discard ? tr(", discard") : QString()));
            m_tagOutput = lines.join('\n');
        }
        emit resultsChanged();
    }
}
