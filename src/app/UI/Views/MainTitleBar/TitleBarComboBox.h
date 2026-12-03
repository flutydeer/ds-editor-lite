#ifndef TITLEBARCOMBOBOX_H
#define TITLEBARCOMBOBOX_H

#include <QQuickWidget>

class FilePopupWidget;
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
    [[nodiscard]] FilePopupWidget *popupWidget() const;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

    void showPopup();
    void hidePopup();

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void togglePopup();
    void showTitleHint(bool hovered);

private:
    void setPopupVisible(bool visible);

    FilePopupWidget *m_popup = nullptr;
    ToolTipFilter *m_hint = nullptr;
    QString m_title;
    bool m_ignoreNextShow = false;
    bool m_hidingPopupFromCombo = false;
};

#endif // TITLEBARCOMBOBOX_H
