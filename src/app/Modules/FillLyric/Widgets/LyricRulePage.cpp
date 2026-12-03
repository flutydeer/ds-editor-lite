#include "LyricRulePage.h"
#include "LyricStyle.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QQmlEngine>
#include <QQuickItem>

namespace FillLyric {
    LyricRulePage::LyricRulePage(QWidget *parent) : QQuickWidget(parent) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        setResizeMode(SizeRootObjectToView);
        setFocusPolicy(Qt::StrongFocus);
        installEditorQuickIcons(*engine());
        auto *theme = ThemeManager::instance();
        const auto refresh = [this, theme] {
            setClearColor(theme->semanticColor(QStringLiteral("surface.window")));
            emit colorsChanged();
        };
        connect(theme, &ThemeManager::themeChanged, this, refresh);
        refresh();
    }

    QVariantMap LyricRulePage::colors() const {
        return lyricControlColors();
    }

    void LyricRulePage::loadPage(const QString &source) {
        setInitialProperties({
            {"editor",      QVariant::fromValue(this)},
            {"controlFont", font()                   }
        });
        setSource(QUrl(source));
        if (auto *root = rootObject())
            observeQuickWidgetOrigin(
                *this, *root, [root](QPointF point) { root->setProperty("rootOrigin", point); });
    }
}
