#pragma once

#include <QImage>
#include <QString>

class QWidget;

QImage capturePresentedClient(QWidget &window, QString &reason);
