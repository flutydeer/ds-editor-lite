#pragma once

#include <QPointer>
#include <QQuickView>
#include <array>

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

    void setTitleBar(MainTitleBar *bar, bool nativeFrame);
    void setTracks(TrackEditorView *tracks);
    void setEditor(BottomPanelView *editor);
    void moveEditorTo(EditorWorkspaceHost &destination);
    MainTitleBar *titleBar() const { return m_titleBar; }
    TrackEditorView *tracks() const { return m_tracks; }
    BottomPanelView *editor() const { return m_editor; }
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
    virtual void dragEnterEvent(QDragEnterEvent *event) = 0;
    virtual void dropEvent(QDropEvent *event) = 0;

private:
    enum Slot { Title, Tracks, Editor };
    void updateHints();
    void updateBackdrop();
    QSize combinedHint(bool minimum) const;

    QQuickItem *m_root = nullptr;
    std::array<QQuickItem *, 3> m_slots{};
    MainTitleBar *m_titleBar = nullptr;
    TrackEditorView *m_tracks = nullptr;
    BottomPanelView *m_editor = nullptr;
    QMetaObject::Connection m_editorHints;
    bool m_nativeFrame = true;
};
