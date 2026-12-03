#pragma once
#include "LyricRulePage.h"

namespace FillLyric {
    class RuleTestTab final : public LyricRulePage {
        Q_OBJECT
        Q_PROPERTY(QString splitOutput READ splitOutput NOTIFY resultsChanged)
        Q_PROPERTY(QString tagOutput READ tagOutput NOTIFY resultsChanged)
    public:
        explicit RuleTestTab(QWidget *parent = nullptr);
        ~RuleTestTab() override;

        QString splitOutput() const {
            return m_splitOutput;
        }

        QString tagOutput() const {
            return m_tagOutput;
        }

        Q_INVOKABLE void runTest(const QString &text);
    signals:
        void jumpToSplitterRequested();
        void jumpToTaggerRequested();
        void resultsChanged();

    private:
        QString m_splitOutput, m_tagOutput;
    };
}
