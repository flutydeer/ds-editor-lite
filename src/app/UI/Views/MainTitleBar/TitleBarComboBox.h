#ifndef TITLEBARCOMBOBOX_H
#define TITLEBARCOMBOBOX_H

#include <QQuickWidget>

class ProjectPopupWindow;
class ToolTipFilter;

class TitleBarComboBox : public QQuickWidget {
    Q_OBJECT

public:
    explicit TitleBarComboBox(QWidget *parent = nullptr);
    ~TitleBarComboBox() override;

    void setTitle(const QString &title);
    // The title as it is painted at the current width: complete while the
    // selector has room for it, elided from the right once it is squeezed.
    [[nodiscard]] QString visibleTitle() const;
    [[nodiscard]] ProjectPopupWindow *popupWindow() const;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

    void showPopup(bool keyboard = false);
    void hidePopup();

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void togglePopup(bool keyboard);
    void showTitleHint(bool hovered);

private:
    ProjectPopupWindow *m_popup = nullptr;
    ToolTipFilter *m_hint = nullptr;
    QString m_title;
};

#endif // TITLEBARCOMBOBOX_H
