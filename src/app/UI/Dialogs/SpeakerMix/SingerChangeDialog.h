#pragma once

#include "UI/Dialogs/Base/MessageDialog.h"
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>

class SingerChangeDialog final : public MessageDialog {
    Q_OBJECT
public:
    enum Choice { Cancel, Keep, Repair };
    enum class Target { Track, Clip };
    SingerChangeDialog(const LanguageCompatibility::RepairImpact &impact, Target target,
                       const SingerInfo &singer, WindowDialogs::Owner owner);
};
