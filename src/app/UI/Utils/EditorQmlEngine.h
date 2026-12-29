#pragma once

#include <QQmlEngine>

class QQuickItem;

void fillQuickPane(QQuickItem &item, QQuickItem &pane);
[[nodiscard]] QQuickItem *createEditorSceneItem(QQmlEngine &engine, QQuickItem &pane,
                                                const QUrl &source, const QVariantMap &properties);

class EditorQmlEngine final : public QQmlEngine {
    Q_OBJECT
public:
    EditorQmlEngine();
signals:
    void languageChanged();
    void interfaceFontChanged();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

// Shared by C++ editor controls that do not have an enclosing QML component.
EditorQmlEngine &sharedEditorQmlEngine();
