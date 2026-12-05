#pragma once

#include "ParamEditorEditMode.h"

#include <QObject>
#include <QPointer>

class ToolTipFilter;
class QQuickItem;
class QWindow;

enum class SpeakerMixDynamicUiState { Unavailable, NotEnabled, Active, Bypassed };

class ParamEditorToolBarView final : public QObject {
    Q_OBJECT
public:
    explicit ParamEditorToolBarView(QObject *parent = nullptr);
    ~ParamEditorToolBarView() override;
    void attachQuickPresentation(QQuickItem *slot);

    void setSpeakers(const QStringList &names, const QList<QColor> &colors);
    void setSpeakerMixDynamicState(SpeakerMixDynamicUiState state);

    [[nodiscard]] ParamInfo::Name foreground() const {
        return m_foreground;
    }

    [[nodiscard]] ParamInfo::Name background() const {
        return m_background;
    }

    [[nodiscard]] ParamEditorEditMode editMode() const {
        return m_mode;
    }

    [[nodiscard]] bool supportsEditMode(ParamEditorEditMode mode) const;
    bool setForeground(ParamInfo::Name name);
    bool setBackground(ParamInfo::Name name);
    bool setParameterPair(ParamInfo::Name foreground, ParamInfo::Name background);
    bool setEditMode(ParamEditorEditMode mode);

public slots:
    bool swapParameters();

signals:
    void foregroundChanged(ParamInfo::Name name);
    void backgroundChanged(ParamInfo::Name name);
    void editModeChanged(ParamEditorEditMode mode);
    void previousKeyframe();
    void nextKeyframe();
    void bypassDynamicMix();
    void resumeDynamicMix();
    void stopDynamicMix();

private slots:
    void chooseForeground(int index);
    void chooseBackground(int index);
    void chooseEditMode(int mode);
    void showHint(const QString &text);
    void bindPopupWindow(QQuickItem *content);
    void openSelectorPopup(QQuickItem *selector);
    void popupVisibilityChanged(bool visible);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    [[nodiscard]] QWindow *popupOwner() const;
    void placeSelectorPopup(QQuickItem *selector);
    void refreshSelection();
    void updateMetrics();
    void updateTheme();
    ParamInfo::Name m_foreground;
    ParamInfo::Name m_background;
    ParamEditorEditMode m_mode = ParamEditorEditMode::Draw;
    ToolTipFilter *m_hint;
    QQuickItem *m_strip = nullptr;
    QPointer<QQuickItem> m_openSelector;
    QPointer<QWindow> m_openPopup;
};
