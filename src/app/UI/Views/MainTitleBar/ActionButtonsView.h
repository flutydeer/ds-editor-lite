#ifndef ACTIONBUTTONSVIEW_H
#define ACTIONBUTTONSVIEW_H

#include <QQuickWidget>

class ToolTipFilter;

class ActionButtonsView final : public QQuickWidget {
    Q_OBJECT

public:
    explicit ActionButtonsView(QWidget *parent = nullptr);

signals:
    void saveTriggered();
    void undoTriggered();
    void redoTriggered();

public slots:
    void onUndoRedoChanged(bool canUndo, const QString &undoActionName, bool canRedo,
                           const QString &redoActionName);

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private slots:
    void showHint(const QString &text);

private:
    QVariantMap labels() const;
    QVariantMap colors() const;
    void updateProperties(const QVariantMap &properties);
    ToolTipFilter *m_hint;
    QString m_undoActionName;
    QString m_redoActionName;
};

#endif // ACTIONBUTTONSVIEW_H
