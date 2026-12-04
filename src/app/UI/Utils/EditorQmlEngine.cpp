#include "EditorQmlEngine.h"

#include <QCoreApplication>
#include <QEvent>
#include <memory>

namespace {
    std::unique_ptr<EditorQmlEngine> engine;
    void releaseEngine() {
        engine.reset();
    }
}

EditorQmlEngine::EditorQmlEngine() {
    QCoreApplication::instance()->installEventFilter(this);
}

bool EditorQmlEngine::eventFilter(QObject *watched, QEvent *event) {
    if (watched == QCoreApplication::instance()) {
        if (event->type() == QEvent::LanguageChange) {
            retranslate();
            emit languageChanged();
        } else if (event->type() == QEvent::ApplicationFontChange) {
            emit interfaceFontChanged();
        }
    }
    return QQmlEngine::eventFilter(watched, event);
}

EditorQmlEngine &sharedEditorQmlEngine() {
    if (!engine) {
        engine = std::make_unique<EditorQmlEngine>();
        // The image reader quits via a deferred event. Its dispatcher still
        // needs the application when the engine joins the reader thread.
        qAddPostRoutine(releaseEngine);
    }
    return *engine;
}
