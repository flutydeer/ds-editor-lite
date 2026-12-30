#ifndef GUICOMPONENTTESTS_H
#define GUICOMPONENTTESTS_H

#include <QObject>

class GuiComponentTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void validColorsAndSubstitution();
    void invalidDefinitions_data();
    void invalidDefinitions();
    void invalidPlaceholders_data();
    void invalidPlaceholders();
    void appearanceThemePreference();
    void bundledStyleSheets();
    void externalThemeRoot_data();
    void externalThemeRoot();
    void bundledThemeLoadingAndFallback();
    void singleVariantFamilyResolution();
    void brokenVariantFallsBackWithinFamily();
    void iconPalette_data();
    void iconPalette();
    void systemThemeNotificationsPublishColorsAndStyles();
    void failedThemeKeepsSemanticColors();
    void reachesTarget_data();
    void reachesTarget();
    void replacingTargetChangesDestination();
    void meterPeaksHoldDecayAndKeepClippingLatched();
    void aNewMeterPeakInterruptsDecay();
    void toastContextLifetime_data();
    void toastContextLifetime();
    void tooltipHoverRestoresUpdatedContent();
    void tooltipHoverFitsNearScreenEdge();
    void tooltipPointerAnchorsFollowContentAndVisibility_data();
    void tooltipPointerAnchorsFollowContentAndVisibility();
    void tooltipYieldsToPopups();
    void mixerSliderDragsCommitAndDoubleClickResets_data();
    void mixerSliderDragsCommitAndDoubleClickResets();
    void adaptiveToolbarSolverExactFit_data();
    void adaptiveToolbarSolverExactFit();
};

#endif
