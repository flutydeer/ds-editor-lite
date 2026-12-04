#pragma once

#include <QQmlEngine>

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
