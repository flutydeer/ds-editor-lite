#include "EditorQmlEngine.h"

#include <QCoreApplication>
#include <QEvent>
#include <QQmlComponent>
#include <QQuickItem>
#include <QPointer>
#include <memory>

namespace {
    std::unique_ptr<EditorQmlEngine> engine;
    void releaseEngine() {
        engine.reset();
    }
}

void fillQuickPane(QQuickItem &item, QQuickItem &pane) {
    item.setParentItem(&pane);
    const auto resize = [&item, &pane] { item.setSize(pane.size()); };
    QObject::connect(&pane, &QQuickItem::widthChanged, &item, resize);
    QObject::connect(&pane, &QQuickItem::heightChanged, &item, resize);
    resize();
}

QQuickItem *createEditorSceneItem(QQmlEngine &engine, QQuickItem &pane, const QUrl &source,
                                  const QVariantMap &properties) {
    QQmlComponent component(&engine, source, QQmlComponent::PreferSynchronous);
    if (component.isReady()) {
        QPointer<QObject> object = component.beginCreate(engine.rootContext());
        if (object) {
            auto *item = qobject_cast<QQuickItem *>(object.data());
            if (item) {
                item->setParent(&pane);
                fillQuickPane(*item, pane);
                component.setInitialProperties(item, properties);
            }
            component.completeCreate();
            if (object && item && !component.isError())
                return item;
            delete object.data();
        }
    }
    qWarning() << "Could not create editor scene item" << source << component.errorString();
    return nullptr;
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
