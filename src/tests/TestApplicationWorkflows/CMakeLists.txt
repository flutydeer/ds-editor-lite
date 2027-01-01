project(TestApplicationWorkflows)

lite_add_test(${PROJECT_NAME} SOURCES
    test_main.cpp
    tst_application_workflows.h tst_application_workflows.cpp tst_audio_workflows.cpp
    tst_audio_import.cpp
    tst_project_files.cpp
    tst_package_catalog.cpp
    tst_clip_inference.cpp
    tst_export_presets.cpp
    tst_preferences.cpp
    tst_audio_path_update.cpp
    tst_inference_status.cpp
    ../TestSupport/ProcessFixture.cpp)
target_link_libraries(${PROJECT_NAME} PRIVATE EditorRuntime AutomationTestSupport)
add_dependencies(${PROJECT_NAME} DsEditorLite)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    LITE_TEST_APPLICATION_CONFIG_ROOT="$<TARGET_FILE_DIR:DsEditorLite>/configs")
if(APPLE)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        BUILD_RPATH "$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/Frameworks")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        LITE_TEST_APPLICATION_PLUGIN_ROOT="$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/PlugIns")
endif()
lite_register_test(${PROJECT_NAME} CATEGORY workflow TIMEOUT 180)
