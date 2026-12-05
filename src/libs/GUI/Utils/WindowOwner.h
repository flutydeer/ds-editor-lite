#pragma once

#include <QPointer>
#include <cstddef>

class QWidget;
class QWindow;

namespace WindowDialogs {
    // The requester of a dialog can be a document window or a control in another dialog.
    class Owner {
    public:
        Owner(std::nullptr_t = nullptr) {}
        Owner(QWidget *widget);
        Owner(QWindow *window);

        explicit operator bool() const { return !m_object.isNull(); }
        QObject *object() const { return m_object; }
        QWidget *widget() const;
        QWindow *window() const;

    private:
        QPointer<QObject> m_object;
    };

    Owner defaultOwner();
    void setDefaultOwner(Owner owner);
}
