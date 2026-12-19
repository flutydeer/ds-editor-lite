#pragma once

#include <QPointer>
#include <QWindow>

namespace WindowDialogs {
    using Owner = QPointer<QWindow>;

    Owner defaultOwner();
    void setDefaultOwner(Owner owner);
}
