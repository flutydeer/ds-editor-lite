#include "AudioExportFormWindow.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include "UI/Utils/QuickIconSource.h"
#include <QApplication>
#include <QEvent>
#include <QQuickItem>
#include <QStyle>
#include <QtMath>

namespace Audio::Internal {
    QQuickItem *AudioExportFormWindow::setExportFormSource(const QUrl &source,
                                                         QVariantMap properties) {
        properties.insert("dialog", QVariant::fromValue(this));
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &AudioExportFormWindow::warningIconChanged, Qt::UniqueConnection);
        return setFormSource(source, properties);
    }

    void AudioExportFormWindow::updateMinimumFormHeight() {
        setMinimumHeight(chromeHeight() + contentMinimum().height());
    }

    QUrl AudioExportFormWindow::warningIcon() const {
        const auto icon = QApplication::style()->standardIcon(QStyle::SP_MessageBoxWarning);
        return QUrl(quickIconSource(icon, QSize(16, 16), devicePixelRatio(), QIcon::Normal));
    }

    bool AudioExportFormWindow::event(QEvent *event) {
        if (event->type() == QEvent::DevicePixelRatioChange && formItem())
            emit warningIconChanged();
        return QuickFormDialog::event(event);
    }
}
