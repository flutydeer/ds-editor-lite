#pragma once

#include <QPoint>
#include <QString>

class MainWindow;
class TrackListView;
class QQuickItem;

namespace TestSupport {
    enum class MenuInput { Pointer, Action };

    void activateMainMenuAction(MainWindow &window, const char *text, const char *submenu = nullptr,
                                MenuInput input = MenuInput::Pointer);
    QQuickItem *trackNameLabel(TrackListView *trackList);
    void replaceInlineText(QQuickItem *target, QPoint position, const QString &text);
    void typeTrackName(MainWindow &window, const QString &text);
}
