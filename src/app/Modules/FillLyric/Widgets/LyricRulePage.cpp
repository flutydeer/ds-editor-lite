#include "LyricRulePage.h"
#include "LyricStyle.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QDialog>
#include <QQmlEngine>
#include <QQuickItem>
#include <QVBoxLayout>

namespace FillLyric {
    LyricRulePage::LyricRulePage(QWidget *parent) : QQuickWidget(&sharedEditorQmlEngine(), parent) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        setResizeMode(SizeRootObjectToView);
        setFocusPolicy(Qt::StrongFocus);
        enableQuickWidgetDirectTouch(*this);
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

    void LyricRulePage::loadPage(const QString &source, QVariantMap properties) {
        properties.insert(QStringLiteral("editor"), QVariant::fromValue(this));
        properties.insert(QStringLiteral("controlFont"), font());
        setInitialProperties(properties);
        setSource(QUrl(source));
        if (auto *root = rootObject())
            observeQuickWidgetOrigin(
                *this, *root, [root](QPointF point) { root->setProperty("rootOrigin", point); });
    }

    void LyricRulePage::showWarning(const QString &title, const QString &message) {
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("lyricRuleWarning"));
        dialog.setWindowTitle(title);
        dialog.setWindowModality(Qt::WindowModal);
        auto *layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins({});
        layout->setSizeConstraint(QLayout::SetFixedSize);
        auto *view = new LyricRulePage(&dialog);
        view->loadPage(QStringLiteral("qrc:/ui/LyricRuleWarning.qml"),
                       {{QStringLiteral("message"), message}});
        if (auto *root = view->rootObject())
            connect(root, SIGNAL(acknowledged()), &dialog, SLOT(accept()));
        layout->addWidget(view);
        view->setFocus();
        WindowDialogs::exec(dialog);
    }

    QStringList LyricRulePage::ruleLines(const QString &text) {
        QStringList lines;
        for (const auto &line : text.split(u'\n', Qt::SkipEmptyParts)) {
            const auto trimmed = line.trimmed();
            if (!trimmed.isEmpty())
                lines.append(trimmed);
        }
        return lines;
    }
}
