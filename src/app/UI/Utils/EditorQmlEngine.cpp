#include "EditorQmlEngine.h"

#include <QCoreApplication>
#include <QQmlEngine>
#include <memory>

namespace {
    std::unique_ptr<QQmlEngine> engine;
    void releaseEngine() {
        engine.reset();
    }
}

QQmlEngine &sharedEditorQmlEngine() {
    if (!engine) {
        engine = std::make_unique<QQmlEngine>();
        // The image reader quits via a deferred event. Its dispatcher still
        // needs the application when the engine joins the reader thread.
        qAddPostRoutine(releaseEngine);
    }
    return *engine;
}
