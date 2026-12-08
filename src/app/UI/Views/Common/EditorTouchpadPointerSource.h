#ifndef EDITORTOUCHPADPOINTERSOURCE_H
#define EDITORTOUCHPADPOINTERSOURCE_H

class QWidget;

// Precision touchpad navigation for the editor views.
//
// Windows folds the pad's two-finger gestures into wheel messages unless the
// window asks for the raw frames, so this source marks the editor windows as
// touchpad capable, consumes the pad's own pointer messages, and hands the
// measured pan and zoom to the views as the wheel and native gesture events
// their controllers already handle. Single contact motion on the pad stays
// untouched: it is the cursor, and the platform keeps delivering it as mouse
// input.
//
// The other platforms deliver a pad's contacts or its pinch themselves, so
// there is nothing to translate there and addWidget does nothing.
namespace EditorTouchpadPointerSource {

    // Registers one editor view. Idempotent, and safe to call before the widget
    // has a native window: the registration follows the window on show.
    void addWidget(QWidget *widget);

} // namespace EditorTouchpadPointerSource

#endif // EDITORTOUCHPADPOINTERSOURCE_H
