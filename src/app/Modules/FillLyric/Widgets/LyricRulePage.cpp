#include "LyricRulePage.h"
#include "LyricStyle.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickItem>
#include <QtMath>

namespace FillLyric {
    LyricRulePage::LyricRulePage(QWindow *owner) : QObject(owner) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &LyricRulePage::colorsChanged);
    }

    QVariantMap LyricRulePage::colors() const {
        return lyricControlColors();
    }

    void LyricRulePage::showWarning(const QString &title, const QString &message) {
        auto *owner = qobject_cast<QWindow *>(parent());
        QuickFormDialog dialog(owner, QuickDialogWindow::Frame::Native);
        dialog.setObjectName(QStringLiteral("lyricRuleWarning"));
        dialog.setTitle(title);
        dialog.setModality(Qt::WindowModal);
        dialog.setFormMargins({});
        auto *form = dialog.setFormSource(QUrl(QStringLiteral("qrc:/ui/LyricRuleWarning.qml")),
            {{"dialog", QVariant::fromValue(&dialog)}, {"controlFont", QGuiApplication::font()},
             {"message", message}});
        connect(form, SIGNAL(acknowledged()), &dialog, SLOT(accept()));
        if (owner) {
            connect(owner, &QWindow::visibleChanged, &dialog, [&dialog](bool visible) {
                if (!visible)
                    dialog.reject();
            });
        }
        const int width = qCeil(form->implicitWidth());
        dialog.rootObject()->setWidth(width);
        const QSize size(width, qCeil(form->implicitHeight()) + dialog.chromeHeight());
        dialog.setMinimumSize(size);
        dialog.setMaximumSize(size);
        dialog.resize(size);
        form->forceActiveFocus();
        dialog.exec();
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
