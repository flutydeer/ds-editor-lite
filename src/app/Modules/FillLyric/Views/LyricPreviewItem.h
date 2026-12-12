#pragma once
#include "Modules/FillLyric/Controls/LyricWrapView.h"
#include "Modules/FillLyric/LyricTabConfig.h"

namespace FillLyric {
    class LyricPreviewItem final : public LyricWrapView {
        Q_OBJECT
    public:
        explicit LyricPreviewItem(int *notesCount, const LyricTabConfig &config,
                                LyricLanguageContextPtr languageContext, G2pService *g2pService,
                                QQuickItem *parent = nullptr);

        double fontSize() const {
            return font().pointSizeF();
        }

        void setFoldLeftText(const QString &text);
    signals:
        void modifyOption() const;
    public slots:
        void onNotesCountChanged(int count);

    private:
        int *m_notesCount;
    };
}
