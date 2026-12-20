#ifndef TITLEBARCOMBOBOX_H
#define TITLEBARCOMBOBOX_H

#include <QFont>
#include <QObject>
#include <QSize>

class ProjectPopupWindow;
class QQuickItem;
class ToolTipFilter;

class TitleBarComboBox : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString title MEMBER m_title NOTIFY titleChanged)
    Q_PROPERTY(QFont labelFont READ font NOTIFY fontChanged)
    Q_PROPERTY(bool expanded READ expanded NOTIFY expandedChanged)

public:
    explicit TitleBarComboBox(QObject *parent = nullptr);
    ~TitleBarComboBox() override;

    void setTitle(const QString &title);
    void setFont(const QFont &font);
    const QFont &font() const { return m_font; }
    [[nodiscard]] QQuickItem *rootObject() const { return m_item; }
    // The title as it is painted at the current width: complete while the
    // selector has room for it, elided from the right once it is squeezed.
    [[nodiscard]] QString visibleTitle() const;
    [[nodiscard]] ProjectPopupWindow *popupWindow() const;
    [[nodiscard]] QSize sizeHint() const;
    [[nodiscard]] QSize minimumSizeHint() const;

    void showPopup(bool keyboard = false);
    void hidePopup();
    bool expanded() const;

signals:
    void fontChanged();

    void titleChanged();
    void expandedChanged();

public slots:
    void togglePopup(bool keyboard);
    void showTitleHint(bool hovered);

private:
    QQuickItem *m_item = nullptr;
    ProjectPopupWindow *m_popup = nullptr;
    bool m_ignoreNextToggle = false;
    ToolTipFilter *m_hint = nullptr;
    QString m_title;
    QFont m_font;
};

#endif // TITLEBARCOMBOBOX_H
