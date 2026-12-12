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
        setFoldLeftText(tr("Fold Left"));
        setCountText(QStringLiteral("0/0"));
        auto face = font();
        face.setPointSizeF(std::max(9.0, config.lyricExtFontSize));
        setFont(face);
        connect(this, &LyricWrapView::noteCountChanged, this, &LyricPreviewItem::onNotesCountChanged);
        connect(this, &LyricWrapView::fontSizeChanged, this, &LyricPreviewItem::modifyOption);
    }

    void LyricPreviewItem::onNotesCountChanged(int count) {
        setCountText(QStringLiteral("%L1/%L2").arg(count).arg(*m_notesCount));
    }
}
