find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Quick Svg GuiPrivate)
find_path(INTERVAL_TREE_INCLUDE_DIRS "interval-tree/interval_tree.hpp" REQUIRED)

add_library(EditorGuiCore STATIC
    ../Bootstrap/D3D11Prewarm.cpp
    ../Controller/EditorViewController.cpp
    ../Controller/UndoRedoController.cpp
    ../Model/AppStatus/AppStatus.cpp
    Quick/ContextMenuTarget.cpp
    Quick/DirectScrollInput.cpp
    Quick/FocusTapObserver.cpp
    Quick/PixelAlignment.cpp
    Quick/ControlStyle.cpp
    Quick/PopupWindowStyle.cpp
    Quick/TextContextTarget.cpp
    Utils/EditorQmlEngine.cpp
    Utils/QuickIconSource.cpp
    Utils/QuickMenu.cpp
    Utils/WaveformMesh.cpp
    Utils/WaveformRenderUtils.cpp
    Views/ClipEditor/PianoRoll/PianoRollCoord.cpp
    Views/Common/AudioLoadHint.cpp
    Views/Common/EdgeAutoScroller.cpp
    Views/Common/EditorCanvasItem.cpp
    Views/Common/EditorCanvasRaster.cpp
    Views/Common/EditorFocus.cpp
    Views/Common/EditorGlyphAtlas.cpp
    Views/Common/EditorPanGlide.cpp
    Views/Common/EditorGeometry.cpp
    Views/Common/EditorRoundedRect.cpp
    Views/Common/EditorSceneNodes.cpp
    Views/Common/EditorStrokeRasterizer.cpp
    Views/Common/EditorTouchGesture.cpp
    Views/Common/EditorTouchTarget.cpp
    Views/Common/EditorTouchpadGestureLock.cpp
    Views/Common/EditorTouchpadMotion.cpp
    Views/Common/EditorTouchpadPointerSource.cpp
    Views/Common/EditorPenStroke.cpp
    Views/Common/EditorPenTarget.cpp
    Views/Common/EditorScrollBars.cpp
    Views/Common/EditorViewportAnimation.cpp
    Views/Common/EditorViewportController.cpp
    Views/Common/ElasticScroll.cpp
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
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Quick Qt6::Svg Qt6::GuiPrivate
)

if(WIN32)
    target_link_libraries(EditorGuiCore PRIVATE ninput.lib d3d11)
endif()

qt_add_shaders(EditorGuiCore "editor_canvas_shaders"
    BATCHABLE
    BASE Views/Common/shaders
    PREFIX "/editor_canvas"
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
    Quick/ContextMenuTarget.h
    Quick/DialogFocus.h
    Quick/DirectScrollInput.h
    Quick/FocusTapObserver.h
    Quick/PixelAlignment.h
    Quick/ControlStyle.h
    Quick/PopupWindowStyle.h
    Quick/TextContextTarget.h
    Utils/EditorQmlEngine.h
    Utils/QuickIconSource.h
    Utils/QuickMenu.h
    Views/Common/EdgeAutoScroller.h
    Views/Common/EditorScrollBars.h
    Views/Common/EditorViewportController.h
)
