#pragma once

#include <QObject>
#include <QString>

struct DialogCommand {
    Q_GADGET
    Q_PROPERTY(int id MEMBER id)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(ButtonRole role MEMBER role)
    Q_PROPERTY(bool accent MEMBER accent)
    Q_PROPERTY(bool enabled MEMBER enabled)
    Q_PROPERTY(QString toolTip MEMBER toolTip)

public:
    enum ButtonRole {
        InvalidRole,
        AcceptRole,
        RejectRole,
        DestructiveRole,
        ActionRole,
        YesRole,
        NoRole
    };
    Q_ENUM(ButtonRole)

    enum StandardId { Ok, Cancel, Close, Discard };

    // Desktop Linux follows the GNOME order on all window managers.
    enum ButtonLayout {
        WinLayout,
        MacLayout,
        GnomeLayout,
#ifdef Q_OS_MACOS
        NativeLayout = MacLayout
#elif defined(Q_OS_LINUX)
        NativeLayout = GnomeLayout
#else
        NativeLayout = WinLayout
#endif
    };
    Q_ENUM(ButtonLayout)

    int id = -1;
    QString text;
    ButtonRole role = InvalidRole;
    bool accent = false;
    bool enabled = true;
    QString toolTip;

    bool operator==(const DialogCommand &) const = default;
};
