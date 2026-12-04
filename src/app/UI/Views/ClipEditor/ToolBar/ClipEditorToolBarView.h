#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <QQuickWidget>

class Clip;
class ClipEditorToolBarViewPrivate;
class SingerMenuActions;
class QuickWidgetPresentation;

class ClipEditorToolBarView final : public QQuickWidget {
    Q_OBJECT
public:
    explicit ClipEditorToolBarView(QWidget *parent = nullptr);
    ~ClipEditorToolBarView() override;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const;
    void setDataContext(Clip *clip);
    [[nodiscard]] ClipEditorGlobal::PianoRollEditMode editMode() const;
    [[nodiscard]] bool supportsEditMode(ClipEditorGlobal::PianoRollEditMode mode) const;
    bool setEditMode(ClipEditorGlobal::PianoRollEditMode mode);
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;
    [[nodiscard]] SingerMenuActions *singerActions() const;
signals:
    void editModeChanged(ClipEditorGlobal::PianoRollEditMode mode);
    void sizeHintsChanged();

protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    ClipEditorToolBarViewPrivate *d = nullptr;
    QuickWidgetPresentation *m_presentation = nullptr;
};
