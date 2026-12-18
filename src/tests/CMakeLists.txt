find_package(Qt6 REQUIRED COMPONENTS Test)
add_custom_target(lite_tests)
if(TARGET IcuWrapperTests)
    add_dependencies(lite_tests IcuWrapperTests)
endif()
include_directories(${LITE_BUILD_INCLUDE_DIR})

add_subdirectory(AutomationTestSupport)
add_subdirectory(TestFoundation)
add_subdirectory(TestMusicTime)
add_subdirectory(TestParameters)
add_subdirectory(TestLyrics)
add_subdirectory(TestVoiceAndInference)
add_subdirectory(TestPreferences)
add_subdirectory(TestInferenceProvider)
add_subdirectory(TestAutomationRuntime)
add_subdirectory(TestProjectEditing)
add_subdirectory(TestApplicationServices)
add_subdirectory(TestDocumentIO)
add_subdirectory(TestAudioAssets)
add_subdirectory(TestApplicationWorkflows)
add_subdirectory(TestAutomationProtocol)
add_subdirectory(TestConnector)
add_subdirectory(TestBootstrap)
add_subdirectory(TestEditorInteraction)
add_subdirectory(TestGuiComponents)
add_subdirectory(TestEditorRendering)
add_subdirectory(TestApplicationGui)
add_subdirectory(TestNativeDesktop)
add_subdirectory(TestProcessIntegration)
add_subdirectory(TestModelResources)

if(UNIX AND NOT APPLE)
    add_test(NAME TestLinuxPluginDeployment
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/test_linux_plugin_deps.sh"
            "${PROJECT_SOURCE_DIR}/scripts/deploy_linux_plugin_deps.sh"
            "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(TestLinuxPluginDeployment PROPERTIES LABELS "deployment;ci" TIMEOUT 30)
endif()

set(_voicebank_directory "${CMAKE_CURRENT_BINARY_DIR}/resources")
set(_voicebank_archive "${CMAKE_CURRENT_SOURCE_DIR}/resources/voicebank-fixture.zip")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_voicebank_archive}")
file(REMOVE_RECURSE "${_voicebank_directory}/ci-fixture@1.0.0")
file(ARCHIVE_EXTRACT INPUT "${_voicebank_archive}"
    DESTINATION "${_voicebank_directory}")
foreach(_resource_test IN ITEMS
        TestModelResources TestApplicationGui TestApplicationWorkflows TestNativeDesktop
        TestProcessIntegration)
    target_compile_definitions(${_resource_test} PRIVATE
        LITE_TEST_VOICEBANK_ROOT="${_voicebank_directory}/ci-fixture@1.0.0")
endforeach()
