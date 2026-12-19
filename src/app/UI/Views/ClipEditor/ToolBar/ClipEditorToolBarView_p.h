#pragma once

#include "Automation/LanguageRepair.h"
#include "UI/Utils/QuickMenuActions.h"
#include "ClipEditorToolBarLayout.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <lite/Core/SingletonRegistry.h>
#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include <QObject>
#include <QPointer>
#include <QVariant>
#include <functional>

class Clip;
class SingingClip;
class SingerInfo;
class SingerMenuActions;
class ClipEditorToolBarView;
class ToolTipFilter;
class QuickInlineTextEdit;
class QQuickItem;
class QShortcut;
class QWindow;

class ClipEditorToolBarViewPrivate final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QList<ClipToolBar::ControlSpec> controls READ controls NOTIFY languageChanged)
    Q_PROPERTY(QStringList quantizes READ quantizes NOTIFY languageChanged)
    Q_PROPERTY(QString clipName READ clipName NOTIFY clipNameChanged)
    Q_PROPERTY(QString singerLabel READ singerLabel NOTIFY singerChanged)
    Q_PROPERTY(bool singerAvailable READ singerAvailable NOTIFY singerChanged)
    Q_PROPERTY(int mode READ currentMode NOTIFY modeChanged)
    Q_PROPERTY(int quantizeIndex READ quantizeIndex NOTIFY quantizeChanged)
    Q_PROPERTY(bool pageTurning READ pageTurning NOTIFY pageTurnChanged)
    Q_PROPERTY(bool pageTurnAvailable READ pageTurnAvailable NOTIFY pageTurnChanged)
    Q_PROPERTY(ClipToolBar::Layout layout READ layout NOTIFY layoutChanged)
public:
    explicit ClipEditorToolBarViewPrivate(ClipEditorToolBarView *owner);
    ~ClipEditorToolBarViewPrivate() override;
    void setClip(Clip *clip);
    void measure();
    void arrange();
    void updateShortcuts();
    void bindShortcuts(QWindow *window);
    void retranslate();
    void setMode(ClipEditorGlobal::PianoRollEditMode mode);

    int currentMode() const {
        return int(m_editMode);
    }

    QList<ClipToolBar::ControlSpec> controls() const;
    QStringList quantizes() const;
    int quantizeIndex() const;
    bool pageTurning() const;
    bool pageTurnAvailable() const;
    QString clipName() const;
    QString singerLabel() const;
    bool singerAvailable() const;

    const ClipToolBar::Layout &layout() const {
        return m_layout;
    }

    Q_INVOKABLE void activate(int index);
    Q_INVOKABLE void chooseQuantize(int index);
    Q_INVOKABLE void rename(QQuickItem *item, bool leftRounded, bool rightRounded);
    Q_INVOKABLE QList<QuickMenuEntry> singerEntries();
    Q_INVOKABLE void showHint(QQuickItem *source, const QString &title, const QString &description,
                              const QString &key);
    Q_INVOKABLE void cancelHint(QQuickItem *source);
    Q_INVOKABLE qreal overflowPopupOffset(QQuickItem *anchor, qreal height, qreal margin) const;
    Q_INVOKABLE void ownPopup(QQuickItem *content);
    void finishEditing();
    void closePopups();
    void refreshSingerComboPresentation();
    void onSingerEdited();
    void onPresetApplied(const SingerInfo &singer, const SpeakerMixModel::SpeakerMixData &mix);
    void onManagePresetsAction(const SingerInfo &singerInfo);

    SingerMenuActions *singers() const {
        return m_cbSinger;
    }

signals:
    void languageChanged();
    void clipNameChanged();
    void modeChanged();
    void quantizeChanged();
    void pageTurnChanged();
    void singerChanged();
    void layoutChanged();
    void closeRequested();
    void relocatingGroup(int group);

private:
    void confirmLanguageRepair(const SingerInfo &targetSinger,
                               std::function<void(Automation::LanguageRepair)> apply);
    template <typename Dialog>
    void closeWhenClipChanges(Dialog &dialog);
    void restorePopupFocus(bool visible);

    ClipEditorToolBarView *q_ptr;
    SingletonRegistry::Context m_context;
    QPointer<Clip> m_clip;
    QPointer<SingingClip> m_singingClip;
    QPointer<Clip> m_edited;
    QPointer<QQuickItem> m_fieldHost;
    QPointer<QuickInlineTextEdit> m_editor;
    ClipEditorGlobal::PianoRollEditMode m_editMode = ClipEditorGlobal::Select;
    SingerMenuActions *m_cbSinger;
    ToolTipFilter *m_hint;
    QList<QPointer<QShortcut>> m_shortcuts;
    ClipToolBar::Measurements m_measurements;
    ClipToolBar::Layout m_layout;
};
