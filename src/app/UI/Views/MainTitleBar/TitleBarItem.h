#pragma once

#include "UI/Utils/EditorQmlEngine.h"
#include <QQmlComponent>
#include <QQuickItem>

inline QQuickItem *createTitleBarItem(const QUrl &source, QObject &owner,
                                      const QVariantMap &properties = {}) {
    QQmlComponent component(&sharedEditorQmlEngine(), source);
    auto *item = qobject_cast<QQuickItem *>(component.createWithInitialProperties(properties));
    if (!item)
        qFatal("Could not load %s: %s", qPrintable(source.toString()),
               qPrintable(component.errorString()));
    item->setParent(&owner);
    return item;
}
