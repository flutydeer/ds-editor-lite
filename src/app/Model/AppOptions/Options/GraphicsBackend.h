#pragma once

#include "Global/AppOptionsGlobal.h"

#include <QString>
#include <QtGui/qtguiglobal.h>
#include <optional>

namespace GraphicsBackends {
    using AppOptionsGlobal::GraphicsBackend;

    struct Choice {
        GraphicsBackend backend;
        QLatin1StringView id;
        const char *label;
    };

    // The preferences file and command line share the same stable IDs.
    inline constexpr Choice choices[] = {
        {GraphicsBackend::Automatic, QLatin1StringView("auto"),
         QT_TRANSLATE_NOOP("AppearancePage", "Automatic")},
#ifdef Q_OS_WIN
        {GraphicsBackend::Direct3D11, QLatin1StringView("d3d11"), "Direct3D 11"},
        {GraphicsBackend::Direct3D12, QLatin1StringView("d3d12"), "Direct3D 12"},
#endif
#if QT_CONFIG(metal)
        {GraphicsBackend::Metal, QLatin1StringView("metal"), "Metal"},
#endif
#if QT_CONFIG(opengl)
        {GraphicsBackend::OpenGL, QLatin1StringView("opengl"), "OpenGL"},
#endif
#if QT_CONFIG(vulkan) && !defined(Q_OS_MACOS)
        {GraphicsBackend::Vulkan, QLatin1StringView("vulkan"), "Vulkan"},
#endif
        {GraphicsBackend::Software, QLatin1StringView("software"),
         QT_TRANSLATE_NOOP("AppearancePage", "Software")},
    };

    inline std::optional<GraphicsBackend> fromId(QStringView id) {
        for (const auto &choice : choices)
            if (choice.id == id)
                return choice.backend;
        return std::nullopt;
    }

    inline const Choice &choiceFor(GraphicsBackend backend) {
        for (const auto &choice : choices)
            if (choice.backend == backend)
                return choice;
        return choices[0];
    }

    inline QString id(GraphicsBackend backend) {
        return choiceFor(backend).id.toString();
    }
}
