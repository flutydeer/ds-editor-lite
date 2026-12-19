#ifndef ACTIONBUTTONSVIEW_H
#define ACTIONBUTTONSVIEW_H

#include <QObject>

class HistoryManager;
class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)
class ToolTipFilter;

class ActionButtonsView final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY historyChanged)
    Q_PROPERTY(QString redoLabel READ redoLabel NOTIFY historyChanged)

public:
    explicit ActionButtonsView(QObject *parent = nullptr);
    ~ActionButtonsView() override;
    [[nodiscard]] QQuickItem *rootObject() const { return m_item; }
    Q_INVOKABLE void showHint(const QString &text, QQuickItem *source);

signals:
    void historyChanged();
    void saveTriggered();
    void undoTriggered();
    void redoTriggered();

private:
    bool canUndo() const;
    bool canRedo() const;
    QString undoLabel() const;
    QString redoLabel() const;
    HistoryManager *const m_history;
    QQuickItem *m_item;
    ToolTipFilter *m_hint;
};

#endif // ACTIONBUTTONSVIEW_H
