#ifndef TASKGLOBAL_H
#define TASKGLOBAL_H

#include <QObject>

namespace TaskGlobal {
    Q_NAMESPACE
    enum Status { Normal, Warning, Error };
    Q_ENUM_NS(Status)
}

#endif // TASKGLOBAL_H
