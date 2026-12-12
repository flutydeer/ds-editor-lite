#pragma once

#include "ParamEditorEditMode.h"

#include <QFont>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

class ToolTipFilter;
class QQuickItem;
class QWindow;

enum class SpeakerMixDynamicUiState { Unavailable, NotEnabled, Active, Bypassed };

class ParamEditorToolBarView final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap colors MEMBER m_colors NOTIFY colorsChanged)
    Q_PROPERTY(QFont controlFont MEMBER m_font NOTIFY metricsChanged)
    Q_PROPERTY(QStringList foregroundNames MEMBER m_foregroundNames NOTIFY metricsChanged)
    Q_PROPERTY(QStringList backgroundNames MEMBER m_backgroundNames NOTIFY metricsChanged)
    Q_PROPERTY(int foregroundWidth MEMBER m_foregroundWidth NOTIFY metricsChanged)
    Q_PROPERTY(int backgroundWidth MEMBER m_backgroundWidth NOTIFY metricsChanged)
    Q_PROPERTY(int optionHeight MEMBER m_optionHeight NOTIFY metricsChanged)
    Q_PROPERTY(int optionTextTop MEMBER m_optionTextTop NOTIFY metricsChanged)
    Q_PROPERTY(int optionPadding MEMBER m_optionPadding NOTIFY metricsChanged)
    Q_PROPERTY(bool systemPopupBorder READ systemPopupBorder CONSTANT)
    Q_PROPERTY(int foregroundIndex READ foregroundIndex NOTIFY selectionChanged)
    Q_PROPERTY(int backgroundIndex READ backgroundIndex NOTIFY selectionChanged)
    Q_PROPERTY(int currentMode READ currentMode NOTIFY selectionChanged)
    Q_PROPERTY(QList<int> availableModes READ availableModes NOTIFY selectionChanged)
    Q_PROPERTY(bool mixMode READ mixMode NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList speakers MEMBER m_speakers NOTIFY speakersChanged)
    Q_PROPERTY(bool hasDynamic READ hasDynamic NOTIFY mixStateChanged)
    Q_PROPERTY(bool bypassed READ bypassed NOTIFY mixStateChanged)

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
    void chooseForeground(int index);
    void chooseBackground(int index);
    void chooseEditMode(int mode);
    void bindPopupWindow(QQuickItem *content);
    void openSelectorPopup(QQuickItem *selector);

signals:
    void colorsChanged();
    void metricsChanged();
    void selectionChanged();
    void speakersChanged();
    void mixStateChanged();
    void foregroundChanged(ParamInfo::Name name);
    void backgroundChanged(ParamInfo::Name name);
    void editModeChanged(ParamEditorEditMode mode);
    void previousKeyframe();
    void nextKeyframe();
    void bypassDynamicMix();
    void resumeDynamicMix();
    void stopDynamicMix();

private slots:
    void popupVisibilityChanged(bool visible);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    [[nodiscard]] QWindow *popupOwner() const;
    void placeSelectorPopup(QQuickItem *selector);
    bool systemPopupBorder() const;
    int foregroundIndex() const { return int(m_foreground) - int(ParamInfo::Expressiveness); }
    int backgroundIndex() const { return m_background == ParamInfo::Unknown ? 0 : int(m_background); }
    int currentMode() const { return int(m_mode); }
    bool mixMode() const { return m_foreground == ParamInfo::SpeakerMix; }
    bool hasDynamic() const;
    bool bypassed() const { return m_mixState == SpeakerMixDynamicUiState::Bypassed; }
    QList<int> availableModes() const;
    void refreshSelection();
    void updateMetrics();
    void updateTheme();

    QVariantMap m_colors;
    QFont m_font;
    QStringList m_foregroundNames;
    QStringList m_backgroundNames;
    int m_foregroundWidth = 0;
    int m_backgroundWidth = 0;
    int m_optionHeight = 0;
    int m_optionTextTop = 0;
    int m_optionPadding = 0;
    QVariantList m_speakers;
    SpeakerMixDynamicUiState m_mixState = SpeakerMixDynamicUiState::Unavailable;
    ParamInfo::Name m_foreground;
    ParamInfo::Name m_background;
    ParamEditorEditMode m_mode = ParamEditorEditMode::Draw;
    ToolTipFilter *m_hint;
    QQuickItem *m_strip = nullptr;
    QPointer<QQuickItem> m_openSelector;
    QPointer<QWindow> m_openPopup;
};
