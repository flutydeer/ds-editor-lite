#pragma once

#include "EditorCanvasItem.h"
#include "Model/AppOptions/AppOptions.h"

#include <lite/Support/ObjectContext.h>
#include <utility>

inline void bindEditorCanvasDiagnostics(EditorCanvasItem &canvas, QString tag) {
    canvas.setDiagnosticsTag(std::move(tag));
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
