#include "LyricPreviewItem.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QQuickItem>

namespace FillLyric {
    LyricPreviewItem::LyricPreviewItem(int *notesCount, const LyricTabConfig &config,
                                   LyricLanguageContextPtr languageContext, G2pService *g2pService,
                                   QQuickItem *parent)
        : LyricWrapView(ThemeManager::instance()->lyricStyleSheet(), std::move(languageContext),
                        g2pService, parent),
          m_notesCount(notesCount) {
        if (auto *root = previewForm()) {
            root->setProperty("showControls", true);
            root->setProperty("foldText", tr("Fold Left"));
            root->setProperty("countText", QStringLiteral("0/0"));
        }
        auto face = font();
        face.setPointSizeF(std::max(9.0, config.lyricExtFontSize));
        setFont(face);
        connect(this, &LyricWrapView::noteCountChanged, this, &LyricPreviewItem::onNotesCountChanged);
        connect(this, &LyricWrapView::fontSizeChanged, this, &LyricPreviewItem::modifyOption);
    }

    void LyricPreviewItem::setFoldLeftText(const QString &text) {
        if (auto *root = previewForm())
            root->setProperty("foldText", text);
    }

    void LyricPreviewItem::onNotesCountChanged(int count) {
        if (auto *root = previewForm())
            root->setProperty("countText", QStringLiteral("%L1/%L2").arg(count).arg(*m_notesCount));
    }
}
