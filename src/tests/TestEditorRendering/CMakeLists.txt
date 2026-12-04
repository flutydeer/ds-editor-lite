project(TestEditorRendering)

lite_add_test(${PROJECT_NAME} SOURCES
    test_main.cpp tst_editor_rendering.h tst_glyph_atlas.cpp tst_geometry.cpp tst_waveforms.cpp
    tst_software_scene.cpp
)
target_link_libraries(${PROJECT_NAME} PRIVATE EditorGuiCore)
qt_add_resources(${PROJECT_NAME} "rendering_references" PREFIX "/rendering-references"
    BASE "references" FILES references/clip-edges.png references/pitch-dashes.png)
lite_register_test(${PROJECT_NAME} CATEGORY gui GUI)

set_property(TEST ${PROJECT_NAME} APPEND PROPERTY ENVIRONMENT "QT_QUICK_BACKEND=software")
