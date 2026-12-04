find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Quick QuickWidgets Svg GuiPrivate)
find_path(INTERVAL_TREE_INCLUDE_DIRS "interval-tree/interval_tree.hpp" REQUIRED)

add_library(EditorGuiCore STATIC
    ../Controller/EditorViewController.cpp
    ../Controller/UndoRedoController.cpp
    ../Model/AppStatus/AppStatus.cpp
    Controls/SingerMenuActions.cpp
    Dialogs/Base/DialogTitleBar.cpp
    Quick/ScreenControlRaster.cpp
    Utils/EditorQmlEngine.cpp
    Utils/QuickMenu.cpp
    Utils/WaveformRenderUtils.cpp
    Views/ClipEditor/PianoRoll/PianoRollCoord.cpp
    Views/Common/AudioLoadHint.cpp
    Views/Common/EdgeAutoScroller.cpp
    Views/Common/EditorCanvasItem.cpp
    Views/Common/EditorCanvasRaster.cpp
    Views/Common/EditorGlyphAtlas.cpp
    Views/Common/EditorRhiGeometry.cpp
    Views/Common/EditorStrokeRasterizer.cpp
    Views/Common/EditorTouchGesture.cpp
    Views/Common/EditorTouchTarget.cpp
    Views/Common/EditorPenStroke.cpp
    Views/Common/EditorPenTarget.cpp
    Views/Common/EditorScrollBars.cpp
    Views/Common/EditorViewportAnimation.cpp
    Views/Common/EditorViewportController.cpp
    Views/MainTitleBar/SystemWindowButton.cpp
    Views/MainTitleBar/WindowCaptionHost.cpp
    Views/MainTitleBar/WindowControlAppearance.cpp
    Views/TrackEditor/SingingClipPreviewLayout.cpp
    Views/TrackEditor/TrackClipPaintCache.cpp
    ../Resources/lite_res.qrc
)
set_target_properties(EditorGuiCore PROPERTIES AUTOMOC OFF AUTORCC ON)
target_compile_features(EditorGuiCore PUBLIC cxx_std_20)
target_compile_definitions(EditorGuiCore PRIVATE NOMINMAX QT_MESSAGELOGCONTEXT)
target_include_directories(EditorGuiCore PUBLIC
    ..
    "${LITE_BUILD_INCLUDE_DIR}"
    ${INTERVAL_TREE_INCLUDE_DIRS}
)
target_link_libraries(EditorGuiCore PUBLIC
    EditorAutomationCore EditorPreferencesCore
    lite::GUI lite::PackageManager
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Quick Qt6::QuickWidgets Qt6::Svg Qt6::GuiPrivate
)

qt_add_shaders(EditorGuiCore "editor_rhi_shaders"
    BATCHABLE
    BASE Views/Common/shaders
    PREFIX "/editor_rhi"
    FILES
        Views/Common/shaders/solid.vert
        Views/Common/shaders/solid.frag
        Views/Common/shaders/texture.vert
        Views/Common/shaders/texture.frag
        Views/Common/shaders/roundedrect.vert
        Views/Common/shaders/roundedrect.frag
)

# Separate moc objects let component consumers link without the application-bound controllers.
qt6_wrap_cpp(EditorGuiCore
    Views/Common/EditorCanvasItem.h
    ../Controller/EditorViewController.h
    ../Controller/UndoRedoController.h
    ../Model/AppStatus/AppStatus.h
    Controls/SingerMenuActions.h
    Dialogs/Base/DialogTitleBar.h
    Quick/ScreenControlRaster.h
    Utils/EditorQmlEngine.h
    Utils/QuickMenu.h
    Views/MainTitleBar/SystemWindowButton.h
    Views/Common/EdgeAutoScroller.h
    Views/Common/EditorScrollBars.h
    Views/Common/EditorViewportController.h
)
