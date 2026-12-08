#include "AudioExportFormWindow.h"

#include "UI/Quick/TaskAppearance.h"
#include "UI/Utils/QuickIconSource.h"
#include <QApplication>
#include <QEvent>
#include <QQuickItem>
#include <QStyle>
#include <QtMath>

namespace Audio::Internal {
    QQuickItem *AudioExportFormWindow::setExportFormSource(const QUrl &source,
                                                         QVariantMap properties) {
        auto *appearance = new TaskAppearance(*this);
        properties.insert({{"colors", exportColors()},
                           {"controlFont", QGuiApplication::font()},
                           {"warningIcon", warningIcon()},
                           {"motionDuration", appearance->motionDuration()}});
        auto *form = setFormSource(source, properties);
        connect(this, &QuickFormDialog::dialogColorsChanged, form, [this, form] {
            form->setProperty("colors", exportColors());
            form->setProperty("warningIcon", warningIcon());
        });
        connect(appearance, &TaskAppearance::motionChanged, form, [form, appearance] {
            form->setProperty("motionDuration", appearance->motionDuration());
        });
        return form;
    }

    void AudioExportFormWindow::updateMinimumFormHeight() {
        const int contentHeight = qCeil(formItem()->property("minimumContentHeight").toReal());
        setMinimumHeight(chromeHeight() + contentHeight);
    }

    QVariantMap AudioExportFormWindow::exportColors() const {
        auto colors = dialogColors();
        const auto *theme = ThemeManager::instance();
        for (const auto *token : {"icon.primary", "border.subtle", "status.info", "status.warning",
                                  "status.error", "status.warning.surface", "status.warning.border",
                                  "status.warning.text", "switch.trackOff", "switch.trackOn",
                                  "switch.thumbOff", "switch.thumbOn", "tooltip.background",
                                  "tooltip.text", "tooltip.border"}) {
            const auto key = QString::fromLatin1(token);
            colors.insert(key, theme->semanticColor(key));
        }
        return colors;
    }

    QUrl AudioExportFormWindow::warningIcon() const {
        const auto icon = QApplication::style()->standardIcon(QStyle::SP_MessageBoxWarning);
        return QUrl(quickIconSource(icon, QSize(16, 16), devicePixelRatio(), QIcon::Normal));
    }

    bool AudioExportFormWindow::event(QEvent *event) {
        if (event->type() == QEvent::DevicePixelRatioChange && formItem())
            formItem()->setProperty("warningIcon", warningIcon());
        return QuickFormDialog::event(event);
    }
}
