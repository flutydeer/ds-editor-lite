#ifndef WINDOWCHROMECAPTURE_H
#define WINDOWCHROMECAPTURE_H

#include <lite/GUI/Utils/WindowFrameUtils.h>

class EditorWorkspaceHost;
class DocumentWindowManager;

// CI-only screenshot harness.
//
// macOS runners cannot use screencapture(1) headlessly: the screen recording
// consent prompt is a system dialog nobody can click, and it fires for the
// second capture in a job. Capturing from inside the process avoids that
// entirely, because a window may always read its own pixels.
//
// Set LITE_CHROME_CAPTURE to a directory and the app writes title-bar-*.png
// there once the window has settled, then quits. LITE_FORCE_NATIVE_FRAME picks
// the frame mode for that run without touching the saved config.
namespace WindowChromeCapture {
    void movePointerAway(QQuickWindow &window);
    bool prepareFrame(QQuickWindow &window);
    bool save(QQuickWindow &window, const QString &filePath, const QString &module,
              const QString &caption, QString &captureMethod,
              WindowFrameUtils::CaptureBounds bounds = WindowFrameUtils::CaptureBounds::Default);
    // Arms the harness for window. Does nothing when the variable is unset.
    void armIfRequested(EditorWorkspaceHost &window, DocumentWindowManager &documents);
}

#endif // WINDOWCHROMECAPTURE_H
