project(TestEditorRendering)

lite_add_test(${PROJECT_NAME} SOURCES
    test_main.cpp tst_editor_rendering.h tst_glyph_atlas.cpp tst_geometry.cpp tst_waveforms.cpp
)
target_link_libraries(${PROJECT_NAME} PRIVATE EditorGuiCore)
lite_register_test(${PROJECT_NAME} CATEGORY gui GUI)

lite_add_test(TestCanvasSoftwareScene SOURCES tst_software_scene.cpp)
target_link_libraries(TestCanvasSoftwareScene PRIVATE EditorGuiCore)
lite_register_test(TestCanvasSoftwareScene CATEGORY gui GUI)
set_property(TEST TestCanvasSoftwareScene APPEND PROPERTY ENVIRONMENT "QT_QUICK_BACKEND=software")
