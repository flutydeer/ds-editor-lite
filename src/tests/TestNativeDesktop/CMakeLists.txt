project(TestNativeDesktop)
find_package(RtMidi CONFIG REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)

lite_add_test(${PROJECT_NAME} SOURCES
    test_main.cpp tst_native_desktop.h tst_splitter.cpp tst_animation_settings.cpp
    PianoEditorFixture.h PianoEditorFixture.cpp
    tst_editor.cpp
    tst_piano_navigation.cpp
    tst_note_gestures.cpp
    tst_pitch_editing.cpp
    tst_note_selection.cpp
    tst_note_text.cpp
    tst_piano_commands.cpp
    TrackEditorFixture.h TrackEditorFixture.cpp
    tst_tracks.cpp
    tst_clip_gestures.cpp
    tst_track_commands.cpp
    ../TestSupport/GuiAppFixture.h tst_devices.cpp tst_lifecycle.cpp
)
target_link_libraries(${PROJECT_NAME} PRIVATE
    EditorRuntime AutomationTestSupport RtMidi::rtmidi Qt6::GuiPrivate)
if(WIN32)
    # The detached-window case inspects the native owner and tool-window styles.
    target_link_libraries(${PROJECT_NAME} PRIVATE user32)
endif()
add_dependencies(${PROJECT_NAME} DsEditorLite)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    LITE_TEST_APPLICATION_CONFIG_ROOT="$<TARGET_FILE_DIR:DsEditorLite>/configs")
if(APPLE)
    target_sources(${PROJECT_NAME} PRIVATE MacApplicationMenu.mm)
    target_link_libraries(${PROJECT_NAME} PRIVATE "-framework AppKit")
    set_target_properties(${PROJECT_NAME} PROPERTIES
        BUILD_RPATH "$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/Frameworks")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        LITE_TEST_APPLICATION_PLUGIN_ROOT="$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/PlugIns")
endif()
# The suite shares one desktop and starts a fresh process for each isolated lifecycle case.
if(WIN32)
    # The hosted Windows desktop can take over five minutes across all cases.
    lite_register_test(${PROJECT_NAME} CATEGORY gui NATIVE_GUI TIMEOUT 420 FUNCTION_TIMEOUT 120)
    # Desktop input and the render thread need concurrent CPU time throughout this suite.
    set_tests_properties(${PROJECT_NAME} PROPERTIES PROCESSORS 2)
else()
    lite_register_test(${PROJECT_NAME} CATEGORY gui NATIVE_GUI TIMEOUT 300)
endif()
