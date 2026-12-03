#include "LyricExtWidget.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QQuickItem>

namespace FillLyric {
    LyricExtWidget::LyricExtWidget(int *notesCount, const LyricTabConfig &config,
                                   LyricLanguageContextPtr languageContext, G2pService *g2pService,
                                   QWidget *parent)
        : LyricWrapView(ThemeManager::instance()->lyricStyleSheet(), std::move(languageContext),
                        g2pService, parent),
          m_notesCount(notesCount) {
        if (auto *root = rootObject()) {
            root->setProperty("showControls", true);
            root->setProperty("foldText", tr("Fold Left"));
            root->setProperty("countText", QStringLiteral("0/0"));
        }
        auto face = font();
        face.setPointSizeF(std::max(9.0, config.lyricExtFontSize));
        setFont(face);
        connect(this, &LyricWrapView::noteCountChanged, this, &LyricExtWidget::onNotesCountChanged);
        connect(this, &LyricWrapView::fontSizeChanged, this, &LyricExtWidget::modifyOption);
    }

    void LyricExtWidget::setFoldLeftText(const QString &text) {
        if (auto *root = rootObject())
            root->setProperty("foldText", text);
    }

    void LyricExtWidget::onNotesCountChanged(int count) {
        if (auto *root = rootObject())
            root->setProperty("countText", QStringLiteral("%L1/%L2").arg(count).arg(*m_notesCount));
    }
}
