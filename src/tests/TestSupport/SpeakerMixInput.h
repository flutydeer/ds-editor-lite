#pragma once

#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "QuickItems.h"
#include "WindowDialogs.h"
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace SpeakerMixInput {
    inline QQuickWindow *prompt(SpeakerMixDialog &dialog) {
        auto *window = qobject_cast<QQuickWindow *>(QGuiApplication::modalWindow());
        return window && window->transientParent() == &dialog ? window : nullptr;
    }

    inline QQuickItem *item(SpeakerMixDialog &dialog, const QString &name) {
        const auto matches = [&name](const QQuickItem *item) { return item->objectName() == name; };
        if (auto *control = TestSupport::findQuickItem(dialog.contentItem(), matches))
            return control;
        auto *window = prompt(dialog);
        return window && window->isVisible()
            ? TestSupport::findQuickItem(window->contentItem(), matches) : nullptr;
    }

    inline void click(SpeakerMixDialog &dialog, const QString &name) {
        QQuickItem *target = nullptr;
        QTRY_VERIFY((target = item(dialog, name)) && target->window() && target->isVisible() &&
                    target->isEnabled() && !target->size().isEmpty() &&
                    QRect(QPoint{}, target->window()->size()).contains(TestSupport::quickCenter(target)));
        QTest::mouseClick(target->window(), Qt::LeftButton, {}, TestSupport::quickCenter(target));
    }

    inline bool complete(SpeakerMixDialog &dialog, bool accept) {
        auto label = accept ? OKCancelDialog::tr("&OK") : OKCancelDialog::tr("&Cancel");
        return TestSupport::clickDialogButton(dialog, label.remove(u'&'));
    }
}
