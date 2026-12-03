#pragma once

#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace SpeakerMixInput {
    inline QQuickWidget *view(SpeakerMixDialog &dialog) {
        return dialog.findChild<QQuickWidget *>(QStringLiteral("speakerMixForm"));
    }

    inline QQuickItem *find(QQuickItem *root, const QString &name) {
        if (!root || root->objectName() == name)
            return root;
        for (auto *child : root->childItems()) {
            if (auto *match = find(child, name))
                return match;
        }
        return nullptr;
    }

    inline QQuickItem *item(SpeakerMixDialog &dialog, const QString &name) {
        auto *host = view(dialog);
        return host ? find(host->quickWindow()->contentItem(), name) : nullptr;
    }

    inline void click(SpeakerMixDialog &dialog, const QString &name) {
        QQuickItem *target = nullptr;
        QTRY_VERIFY((target = item(dialog, name)) && target->isVisible() && target->isEnabled());
        QTest::mouseClick(view(dialog), Qt::LeftButton, {},
                          target->mapToScene(target->boundingRect().center()).toPoint());
    }
}
