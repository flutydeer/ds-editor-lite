#pragma once

#include <QPointer>
#include <QQuickView>
#include <QQuickItem>

class MainTitleBar;
class TrackEditorView;
class BottomPanelView;
class QDragEnterEvent;
class QDropEvent;

class EditorWorkspaceHost : public QQuickView {
    Q_OBJECT
    Q_PROPERTY(int panelInset READ panelInset CONSTANT)
    Q_PROPERTY(int dividerHeight READ dividerHeight CONSTANT)
    Q_PROPERTY(bool hasTracks READ hasTracks NOTIFY layoutHintsChanged)
    Q_PROPERTY(bool hasEditor READ hasEditor NOTIFY layoutHintsChanged)
    Q_PROPERTY(int titleHeight READ titleHeight NOTIFY layoutHintsChanged)
    Q_PROPERTY(int minimumTrackHeight READ minimumTrackHeight NOTIFY layoutHintsChanged)
    Q_PROPERTY(int minimumEditorHeight READ minimumEditorHeight NOTIFY layoutHintsChanged)
    Q_PROPERTY(int preferredTrackHeight READ preferredTrackHeight NOTIFY layoutHintsChanged)

public:
    EditorWorkspaceHost();
    ~EditorWorkspaceHost() override;

    Q_INVOKABLE void attachPanes(QQuickItem *title, QQuickItem *tracks, QQuickItem *editor);
    void setTitleBar(MainTitleBar *bar, bool nativeFrame);
    void setTracks(TrackEditorView *tracks);
    void setEditor(BottomPanelView *editor);
    void moveEditorTo(EditorWorkspaceHost &destination);
    MainTitleBar *titleBar() const { return m_titleBar; }
    TrackEditorView *tracks() const { return m_tracks; }
    BottomPanelView *editor() const { return m_editor; }
    QQuickItem *titlePane() const { return m_titlePane; }
    QQuickItem *editorPane() const { return m_editorPane; }
    bool tracksHaveFocus() const;
    void setPanelsVisible(bool tracks, bool editor);
    QList<int> panelSizes() const;
    QSize sizeHint() const;
    QSize minimumSizeHint() const;

signals:
    void layoutHintsChanged();
    void panelVisibilityRequested(bool tracks, bool editor);
    void panelsDragged(bool tracksVisible, bool editorVisible);

protected:
    bool event(QEvent *event) override;
    virtual void dragEnterEvent(QDragEnterEvent *event) = 0;
    virtual void dropEvent(QDropEvent *event) = 0;

private:
    static constexpr int panelInset() { return 6; }
    static constexpr int dividerHeight() { return 6; }
    bool hasTracks() const { return m_tracks != nullptr; }
    bool hasEditor() const { return m_editor != nullptr; }
    int titleHeight() const;
    int minimumTrackHeight() const;
    int minimumEditorHeight() const;
    int preferredTrackHeight() const;
    void updateBackdrop();
    QSize combinedHint(bool minimum) const;

    QQuickItem *m_titlePane = nullptr;
    QQuickItem *m_trackPane = nullptr;
    QQuickItem *m_editorPane = nullptr;
    MainTitleBar *m_titleBar = nullptr;
    TrackEditorView *m_tracks = nullptr;
    BottomPanelView *m_editor = nullptr;
    QMetaObject::Connection m_editorHints;
    bool m_nativeFrame = true;
};
