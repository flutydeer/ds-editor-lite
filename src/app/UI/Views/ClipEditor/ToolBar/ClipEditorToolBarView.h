#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <QObject>
#include <QSize>

class Clip;
class ClipEditorToolBarViewPrivate;
class SingerMenuActions;
class QQuickItem;

class ClipEditorToolBarView final : public QObject {
    Q_OBJECT
public:
    explicit ClipEditorToolBarView(QObject *parent = nullptr);
    ~ClipEditorToolBarView() override;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const;
    void setDataContext(Clip *clip);
    [[nodiscard]] ClipEditorGlobal::PianoRollEditMode editMode() const;
    [[nodiscard]] bool supportsEditMode(ClipEditorGlobal::PianoRollEditMode mode) const;
    bool setEditMode(ClipEditorGlobal::PianoRollEditMode mode);
    [[nodiscard]] QSize sizeHint() const;
    [[nodiscard]] QSize minimumSizeHint() const;
    [[nodiscard]] SingerMenuActions *singerActions() const;
signals:
    void editModeChanged(ClipEditorGlobal::PianoRollEditMode mode);
    void sizeHintsChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    ClipEditorToolBarViewPrivate *d = nullptr;
    QQuickItem *m_content = nullptr;
    QMetaObject::Connection m_screenChanged;
};
