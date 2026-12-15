#ifndef PIANOROLLEDITORVIEW_H
#define PIANOROLLEDITORVIEW_H

#include "Interface/EditorViewState.h"

#include <QObject>

class SingingClip;
class ParamEditorView;
class PianoRollView;
class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)

class PianoRollEditorView : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasClip MEMBER m_hasClip NOTIFY hasClipChanged)
    Q_PROPERTY(bool showPiano MEMBER m_showPiano NOTIFY regionsChanged)
    Q_PROPERTY(bool showParameters MEMBER m_showParameters NOTIFY regionsChanged)
public:
    explicit PianoRollEditorView(QObject *parent = nullptr);
    ~PianoRollEditorView() override;
    [[nodiscard]] PianoRollView *pianoRollView() const;
    [[nodiscard]] ParamEditorView *paramEditorView() const;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] bool regionVisible(EditorViewGlobal::Region region) const;
    void setDataContext(SingingClip *clip);
    Q_INVOKABLE void attachRegions(QQuickItem *piano, QQuickItem *parameters);
    Q_INVOKABLE bool setRegionVisibility(bool pianoRollVisible, bool parametersVisible);
    bool showRegion(EditorViewGlobal::Region region);
    bool focusRegion(EditorViewGlobal::Region region);

signals:
    void hasClipChanged();
    void regionsChanged();

private:
    void ensureQuickPresentation();

    PianoRollView *m_pianoRollView;
    ParamEditorView *m_paramEditorView;
    QQuickItem *m_quickContent = nullptr;
    bool m_hasClip = false;
    bool m_showPiano = true;
    bool m_showParameters = true;
};

#endif // PIANOROLLEDITORVIEW_H
