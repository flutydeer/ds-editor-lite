#pragma once

#include "EditorCanvasItem.h"
#include "Model/AppOptions/AppOptions.h"

#include <lite/Support/ObjectContext.h>

inline void bindEditorCanvasDiagnostics(EditorCanvasItem &canvas) {
    const auto update = [&canvas] {
        canvas.setDiagnosticsEnabled(appOptions->developer()->enableDiagnostics);
    };
    update();
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, &canvas,
                           [update](AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::DeveloperOptions)
                                   update();
                           });
}
