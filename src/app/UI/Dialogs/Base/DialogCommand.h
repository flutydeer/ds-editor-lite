#pragma once

#include <qpa/qplatformdialoghelper.h>

struct DialogCommand {
    Q_GADGET
    Q_PROPERTY(int id MEMBER id)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(QPlatformDialogHelper::ButtonRole role MEMBER role)
    Q_PROPERTY(bool accent MEMBER accent)
    Q_PROPERTY(bool enabled MEMBER enabled)
    Q_PROPERTY(QString toolTip MEMBER toolTip)

public:
    int id = -1;
    QString text;
    QPlatformDialogHelper::ButtonRole role = QPlatformDialogHelper::InvalidRole;
    bool accent = false;
    bool enabled = true;
    QString toolTip;

    bool operator==(const DialogCommand &) const = default;
};
