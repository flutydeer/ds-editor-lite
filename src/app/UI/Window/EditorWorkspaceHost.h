#pragma once

#include <QPointer>
#include <QQuickWidget>
#include <array>

class QQuickItem;
class QWindow;
class TrackEditorView;

// Each document window presents its title and editor panels in one Quick scene.
// The controller widgets retain the document actions and native window bindings.
class EditorWorkspaceHost final : public QQuickWidget {
    Q_OBJECT
public:
    explicit EditorWorkspaceHost(QWidget *parent);
    ~EditorWorkspaceHost() override;
    void setTitle(QWidget *widget);
    void setTracks(QWidget *widget);
    void setEditor(QWidget *widget);
    void moveEditorTo(EditorWorkspaceHost &destination);
    QWidget *editor() const;
    [[nodiscard]] QQuickItem *titlePane() const { return m_slots[Title]; }
    [[nodiscard]] QQuickItem *editorPane() const { return m_slots[Editor]; }
    [[nodiscard]] bool tracksHaveFocus() const;
    void setPanelsVisible(bool tracks, bool editor);
    QList<int> panelSizes() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void panelsDragged(bool tracksVisible, bool editorVisible);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum Slot { Title, Tracks, Editor };
    void setWidget(Slot slot, QWidget *widget);
    void updateHints();
    void updateBackdrop();
    void updatePane(Slot slot);
    [[nodiscard]] TrackEditorView *trackEditor() const;
    bool routeTrackDrop(QEvent *event);
    void scheduleWindowHandoffFrame();
    QSize combinedHint(bool minimum) const;

    QQuickItem *m_root = nullptr;
    std::array<QQuickItem *, 3> m_slots{};
    std::array<QPointer<QWidget>, 3> m_widgets;
    QPointer<QWindow> m_pendingDisplayWindow;
};
