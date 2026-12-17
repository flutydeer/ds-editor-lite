#ifndef DEVELOPERPAGE_H
#define DEVELOPERPAGE_H

#include "IOptionPage.h"

class SwitchButton;
class ComboBox;
class Button;

class DeveloperPage : public IOptionPage {
    Q_OBJECT

public:
    explicit DeveloperPage(QWidget *parent = nullptr);

protected:
    void modifyOption() override;
    QWidget *createContentWidget() override;

private:
    bool applyOptions();

    Button *m_btnOpenConfigFolder;
    Button *m_btnOpenLogFolder;
    Button *m_btnOpenDumpFolder;
    Button *m_btnOpenRecoveryFolder;
    ComboBox *m_cbxRecoveryRetention;
    SwitchButton *m_swEnableDiagnostics;
    SwitchButton *m_swShowLogWindow;
    SwitchButton *m_swShowTimelineDebugInfo;
    SwitchButton *m_swShowClipDebugInfo;
    SwitchButton *m_swLogTouchEvents;
    SwitchButton *m_swEnablePanelDetach;
    SwitchButton *m_swHideMainMenuInWindow;
    ComboBox *m_cbxEditorRenderBackend;
};


#endif // DEVELOPERPAGE_H
