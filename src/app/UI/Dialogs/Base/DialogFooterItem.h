#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <functional>

class Button;
class PlatformDialogButtonBox;

class DialogFooterItem final : public QQuickItem {
    Q_OBJECT
public:
    DialogFooterItem(PlatformDialogButtonBox &box, QQuickItem &root);
    void setBackdrop(std::function<QImage()> backdrop);
    void setWindowOrigin(QPointF origin);
    void addButton(Button &command);
    void removeButton(Button &command);
    QQuickItem *control(const Button &command) const;

private slots:
    void invalidate();
    void pressCommand(QObject *command);
    void activateDefault();
    void cancel();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void updatePolish() override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void synchronizeControl(const Button &button, QQuickItem &item);
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    struct Control {
        QPointer<QQuickItem> item;
        QString text;
        qint64 iconKey = 0;
        bool isDefault = false;
        bool noSystemBackground = false;
    };
    PlatformDialogButtonBox &m_box;
    QHash<const Button *, Control> m_controls;
    std::function<QImage()> m_backdrop;
    QPointF m_windowOrigin;
    QImage m_frame;
};
