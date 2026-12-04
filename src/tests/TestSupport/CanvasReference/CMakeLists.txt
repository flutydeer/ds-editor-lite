file(GLOB_RECURSE _sources CONFIGURE_DEPENDS UI/*.cpp UI/*.h)
add_library(EditorCanvasReference OBJECT ${_sources})
qt_add_resources(EditorCanvasReference "canvas_reference_styles"
    PREFIX "/canvas-reference" FILES lite-dark.qss lite-light.qss)
set_target_properties(EditorCanvasReference PROPERTIES AUTOMOC ON)
target_link_libraries(EditorCanvasReference PRIVATE EditorRuntime)
set(_clip_editor "${CMAKE_CURRENT_SOURCE_DIR}/../../../app/UI/Views/ClipEditor")
target_include_directories(EditorCanvasReference PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${_clip_editor}"
    "${_clip_editor}/AudioView"
    "${_clip_editor}/PianoRoll"
    "${_clip_editor}/AnchorEditor"
    "${_clip_editor}/../Common"
)
