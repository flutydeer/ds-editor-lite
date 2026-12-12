#pragma once

#include <QtQml/qqml.h>
#include <optional>

// Attached only to controls that participate in dialog keyboard navigation.
class DialogFocus final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool tabStop MEMBER tabStop)
    Q_PROPERTY(bool popupOpen MEMBER popupOpen)
    Q_PROPERTY(int command READ commandId WRITE setCommand)

public:
    using QObject::QObject;
    static DialogFocus *qmlAttachedProperties(QObject *item) { return new DialogFocus(item); }
    static const DialogFocus *of(QObject *item);

    int commandId() const { return command.value_or(-1); }
    void setCommand(int id) { command = id; }

    bool tabStop = false;
    bool popupOpen = false;
    std::optional<int> command;
};

QML_DECLARE_TYPEINFO(DialogFocus, QML_HAS_ATTACHED_PROPERTIES)

inline const DialogFocus *DialogFocus::of(QObject *item) {
    return item ? qobject_cast<DialogFocus *>(qmlAttachedPropertiesObject<DialogFocus>(item, false))
                : nullptr;
}
