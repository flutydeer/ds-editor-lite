#include "LyricRulePage.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <QQmlEngine>
#include <QQuickItem>
#include <QtMath>

namespace FillLyric {
    LyricRulePage::LyricRulePage(QWindow *owner) : QObject(owner) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    }

    void LyricRulePage::showWarning(const QString &title, const QString &message) {
        auto *owner = qobject_cast<QWindow *>(parent());
        QuickFormDialog dialog(owner, QuickDialogWindow::Frame::Native);
        dialog.setObjectName(QStringLiteral("lyricRuleWarning"));
        dialog.setTitle(title);
        dialog.setModality(Qt::WindowModal);
        dialog.setFormMargins({});
        auto *form = dialog.setFormSource(QUrl(QStringLiteral("qrc:/ui/LyricRuleWarning.qml")),
            {{"dialog", QVariant::fromValue(&dialog)},
             {"message", message}});
        if (!dialog.sceneReady()) {
            dialog.showSceneError();
            return;
        }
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
