#pragma once

#include <QPointer>
#include <QQuickView>
#include <array>
#include <memory>

class QWidget;
class MainTitleBar;
class TrackEditorView;
class BottomPanelView;
class QDragEnterEvent;
class QDropEvent;

class EditorWorkspaceHost : public QQuickView {
    Q_OBJECT
public:
    EditorWorkspaceHost();
    ~EditorWorkspaceHost() override;

    // Existing document commands and widget dialogs use this non-presented owner.
    QWidget *controls() const { return m_controls.get(); }
    void setTitleBar(MainTitleBar *bar, bool nativeFrame);
    void setTracks(TrackEditorView *tracks);
    void setEditor(BottomPanelView *editor);
    void moveEditorTo(EditorWorkspaceHost &destination);
    QWidget *editor() const;
    QQuickItem *titlePane() const { return m_slots[Title]; }
    QQuickItem *editorPane() const { return m_slots[Editor]; }
    bool tracksHaveFocus() const;
    void setPanelsVisible(bool tracks, bool editor);
    QList<int> panelSizes() const;
    QSize sizeHint() const;
    QSize minimumSizeHint() const;

signals:
    void panelsDragged(bool tracksVisible, bool editorVisible);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    virtual void dragEnterEvent(QDragEnterEvent *event) = 0;
    virtual void dropEvent(QDropEvent *event) = 0;

private:
    enum Slot { Title, Tracks, Editor };
    void setWidget(Slot slot, QWidget *widget);
    void updateHints();
    void updatePane(Slot slot);
    void updateBackdrop();
    QSize combinedHint(bool minimum) const;

    std::unique_ptr<QWidget> m_controls;
    QQuickItem *m_root = nullptr;
    std::array<QQuickItem *, 3> m_slots{};
    std::array<QPointer<QWidget>, 3> m_widgets;
    bool m_nativeFrame = true;
};
