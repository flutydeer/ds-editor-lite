project(TestApplicationGui)
find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)

lite_add_test(${PROJECT_NAME} SOURCES
    test_main.cpp
    tst_dialog_messages.cpp
    tst_application_gui.h
    tst_piano_roll.cpp
    tst_ghost_notes.cpp
    tst_pointer_delivery.cpp
    tst_touchpad_zoom.cpp
    tst_track_editing.cpp
    tst_track_rendering.cpp
    tst_track_selection.cpp
    tst_track_rename.cpp
    tst_timeline_loop.cpp
    ParameterEditorFixture.h
    tst_parameter_editing.cpp
    tst_parameter_panel.cpp
    tst_anchor_editing.cpp
    AudioExportInputs.h AudioExportInputs.cpp
    tst_audio_export.cpp
    tst_export_progress.cpp
    SettingsPageInputs.h SettingsPageInputs.cpp
    tst_settings_pages.cpp
    tst_choice_popup.cpp
    tst_settings_paths.cpp
    tst_automation_settings.cpp
    tst_inference_settings.cpp
    tst_recovery_settings.cpp
    tst_public_settings.cpp
    tst_project_import.cpp
    LyricInput.h LyricInput.cpp
    tst_fill_lyric.cpp
    tst_lyric_language.cpp
    tst_note_dialogs.cpp
    tst_phoneme_lane.cpp
    tst_note_feedback.cpp
    tst_dynamic_mix.cpp
    tst_speaker_mix.cpp
    tst_voice_menus.cpp
    tst_adaptive_clip_toolbar.cpp
    tst_main_menu_overflow.cpp
    tst_title_bar_layout.cpp
    UiGallery.h UiGallery.cpp
    tst_gallery_layout.cpp
    tst_ui_gallery.cpp
    EditorFrameProfile.cpp
    PopupFrameProfile.cpp
    tst_dialog_button_layout.cpp
    tst_resources.cpp
    MainWindowInputs.h MainWindowInputs.cpp
    tst_main_window.cpp
    tst_window_dialogs.cpp
    tst_editor_commands.cpp
    tst_history_navigation.cpp
    tst_project_files.cpp
    tst_detached_panel.cpp
    tst_window_placement.cpp
    tst_log_window.cpp
    tst_document_workflow.cpp
    tst_tagger_settings.cpp
    tst_piano_keyboard.cpp
    tst_track_clipboard.cpp
    tst_synth_preview.cpp
    tst_audio_settings.cpp
    tst_midi_settings.cpp
    tst_track_controls.cpp
    tst_mixer_inputs.cpp
    tst_playback_controls.cpp
    tst_timeline_lanes.cpp
    tst_piano_clipboard_scroll.cpp
    tst_lyric_grid.cpp
    tst_track_menus.cpp
    tst_audio_view.cpp
)
target_link_libraries(${PROJECT_NAME} PRIVATE EditorRuntime AutomationTestSupport Qt6::GuiPrivate)
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE ole32 psapi dwmapi)
endif()
# Reuse the workflow suite's external conversion subprocess fixture.
add_dependencies(${PROJECT_NAME} DsEditorLite TestApplicationWorkflows)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    LITE_TEST_APPLICATION_CONFIG_ROOT="$<TARGET_FILE_DIR:DsEditorLite>/configs"
    LITE_TEST_CONVERTER_FIXTURE="$<TARGET_FILE:TestApplicationWorkflows>")
if(APPLE)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        BUILD_RPATH "$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/Frameworks")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        LITE_TEST_APPLICATION_PLUGIN_ROOT="$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/PlugIns")
endif()
if(APPLE)
    # Exercise menu and touch focus restoration through the macOS window system.
    lite_register_test(${PROJECT_NAME} CATEGORY gui NATIVE_GUI TIMEOUT 600 FUNCTION_TIMEOUT 120)
elseif(WIN32)
    # Both GUI suites use the Windows graphics device, including offscreen rendering.
    lite_register_test(${PROJECT_NAME} CATEGORY gui GUI RESOURCE_LOCK desktop
        TIMEOUT 900 FUNCTION_TIMEOUT 120)
    # Start the longest suite alongside the independent tests on a fresh CI runner.
    set_tests_properties(${PROJECT_NAME} PROPERTIES COST 600)
else()
    lite_register_test(${PROJECT_NAME} CATEGORY gui GUI TIMEOUT 600 FUNCTION_TIMEOUT 120)
endif()
