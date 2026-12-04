#ifndef ACTIONBUTTONSVIEW_H
#define ACTIONBUTTONSVIEW_H

#include <QObject>
#include <QVariantMap>

class QQuickItem;
class ToolTipFilter;

class ActionButtonsView final : public QObject {
    Q_OBJECT

public:
    explicit ActionButtonsView(QObject *parent = nullptr);
    [[nodiscard]] QQuickItem *rootObject() const { return m_item; }
    void retranslate();

signals:
    void saveTriggered();
    void undoTriggered();
    void redoTriggered();

public slots:
    void onUndoRedoChanged(bool canUndo, const QString &undoActionName, bool canRedo,
                           const QString &redoActionName);

private slots:
    void showHint(const QString &text);

private:
    QVariantMap labels() const;
    QVariantMap colors() const;
    void updateProperties(const QVariantMap &properties);
    QQuickItem *m_item;
    ToolTipFilter *m_hint;
    QString m_undoActionName;
    QString m_redoActionName;
};

#endif // ACTIONBUTTONSVIEW_H
