#ifndef LYRIC_TAB_LYRIC_TAB_H
#define LYRIC_TAB_LYRIC_TAB_H

#include "Modules/FillLyric/LangCommon.h"
#include "Modules/FillLyric/LyricTabConfig.h"

#include "Modules/FillLyric/Views/LyricInputItem.h"
#include "Modules/FillLyric/Views/LyricPreviewItem.h"
#include "Modules/FillLyric/Utils/G2pService.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"

namespace FillLyric {
    class LyricTab final : public QQuickItem {
        Q_OBJECT

    public:
        explicit LyricTab(const QList<LangNote> &langNotes, SingerIdentifier singer,
                          const srt::g2p::LanguageService &languageService,
                          LyricLanguageContextPtr languageContext,
                          const LyricTabConfig &config = {}, QQuickItem *parent = nullptr);
        ~LyricTab() override;

        void setLangNotes(bool warn = true);

        bool isReady() const {
            return m_input->isEnabled() && m_preview->isEnabled();
        }

        QList<QList<LangNote>> exportLangNotes() const;
        QList<QList<LangNote>> modelExport() const;

        bool exportSkipSlur() const;
        static int paneSpacing();

    Q_SIGNALS:
        void shrinkWindowRight();
        void expandWindowRight();
        void modifyOptionSignal(const FillLyric::LyricTabConfig &config);
        void languageChoiceChanged();

    public Q_SLOTS:
        void onBtnInsertTextClicked();
        void onBtnToTableClicked();

    protected:
        void geometryChange(const QRectF &geometry, const QRectF &previous) override;

    private:
        void layoutPanes();
        void ensureOriginalNotesG2p();
        void resetOriginalNotesG2p();
        void initializeOriginalNotesPreview();
        void modifyOption();
        void onLanguageChoiceChanged();
        void confirm(const QString &question, bool defaultYes, std::function<void(bool)> answer);
        [[nodiscard]] bool previewHasRevisions() const;
        [[nodiscard]] const LyricLanguageContext &languageContext() const;

        LyricLanguageContextPtr m_languageContext;
        G2pService m_g2pService;

        QList<LangNote *> m_langNotes;
        // The language each note declared before the first conversion replaced it.
        QStringList m_declaredLanguages;

        LyricInputItem *m_input;
        LyricPreviewItem *m_preview;

        int m_notesCount = 0;
        bool m_inputVisible;
        bool m_previewVisible;
        bool m_previewInitialized = false;
        bool m_originalNotesG2pReady = false;

    };

} // namespace FillLyric

#endif // LYRIC_TAB_LYRIC_TAB_H
