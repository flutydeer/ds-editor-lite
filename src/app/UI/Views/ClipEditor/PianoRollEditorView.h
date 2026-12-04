#ifndef PIANOROLLEDITORVIEW_H
#define PIANOROLLEDITORVIEW_H

#include "Interface/EditorViewState.h"

#include <QWidget>

class SingingClip;
class ParamEditorView;
class PianoRollView;
class QQuickItem;

class PianoRollEditorView : public QWidget {
    Q_OBJECT
public:
    explicit PianoRollEditorView(QWidget *parent = nullptr);
    ~PianoRollEditorView() override;
    [[nodiscard]] PianoRollView *pianoRollView() const;
    [[nodiscard]] ParamEditorView *paramEditorView() const;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] bool regionVisible(EditorViewGlobal::Region region) const;
    void setDataContext(SingingClip *clip) const;
    bool setRegionVisibility(bool pianoRollVisible, bool parametersVisible);
    bool showRegion(EditorViewGlobal::Region region);
    bool focusRegion(EditorViewGlobal::Region region);

private:
    void ensureQuickPresentation();

    PianoRollView *m_pianoRollView;
    ParamEditorView *m_paramEditorView;
    QQuickItem *m_quickContent = nullptr;
};



#endif // PIANOROLLEDITORVIEW_H
