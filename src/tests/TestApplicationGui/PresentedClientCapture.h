#pragma once

#include <QImage>
#include <QString>

class QWidget;
class QWindow;

QImage capturePresentedClient(QWidget &window, QString &reason);
QImage capturePresentedClient(QWindow &window, QString &reason);
