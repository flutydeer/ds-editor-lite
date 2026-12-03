#pragma once

#include <QPointer>
#include <QWidget>
#include <array>

class QQuickItem;
class QQuickWidget;
class QWindow;

// QWidget panels share the geometry of the corresponding native Quick slots
// until their content can be parented directly into the window's Quick scene.
class EditorWorkspaceHost final : public QWidget {
    Q_OBJECT
public:
    explicit EditorWorkspaceHost(QWidget *parent);
    void setTitle(QWidget *widget);
    void setTracks(QWidget *widget);
    void setEditor(QWidget *widget);
    QWidget *takeEditor();
    void moveEditorTo(EditorWorkspaceHost &destination);
    QWidget *editor() const;
    void setPanelsVisible(bool tracks, bool editor);
    QList<int> panelSizes() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void panelsDragged(bool tracksVisible, bool editorVisible);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    enum Slot { Title, Tracks, Editor };
    void setWidget(Slot slot, QWidget *widget);
    void updateHints();
    void updateBackdrop();
    void updatePane(Slot slot);
    void scheduleWindowHandoffFrame();
    QSize combinedHint(bool minimum) const;

    QQuickWidget *m_view;
    QQuickItem *m_root = nullptr;
    std::array<QQuickItem *, 3> m_slots{};
    std::array<QPointer<QWidget>, 3> m_widgets;
    QPointer<QWindow> m_pendingDisplayWindow;
};
