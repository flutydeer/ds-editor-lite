#pragma once

#include <QImage>
#include <QString>

class QWindow;

QImage capturePresentedClient(QWindow &window, QString &reason);
