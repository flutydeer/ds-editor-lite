project(TestModelResources)

lite_add_test(${PROJECT_NAME}
    SOURCES tst_model_resources.cpp ../TestSupport/ProcessFixture.cpp
        tst_analyzer_packages.cpp tst_otter_extraction.cpp
        tst_voicebank_audit.cpp tst_language_package_compat.cpp
        tst_refresh_failure_reporting.cpp
)
find_package(Qt6 REQUIRED COMPONENTS Core Network)
find_package(SndFile CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Core Qt6::Network
    SndFile::sndfile EditorInferenceCore lite::SynthrtEngine
)
add_dependencies(${PROJECT_NAME} DsEditorLite)
lite_register_test(${PROJECT_NAME} CATEGORY workflow RESOURCE_TEST TIMEOUT 600
    ARGS --editor "$<TARGET_FILE:DsEditorLite>"
)

set(LITE_OTTER_FIXTURES "" CACHE PATH "Optional otter model fixtures")
set(LITE_AUDIT_VOICEBANK "" CACHE PATH "Optional published spec 2.4 voicebank")
set(LITE_AUDIT_LANGUAGE_PACKAGES "" CACHE PATH "Language packages for the optional audit")
if(APPLE)
    set(_spec24_plugin_root "$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/PlugIns")
    # The deployed plugins load the bundle's SDK libraries. Loading the vcpkg copies into the
    # same test process as well would register synthrt contribution categories twice.
    set_property(TARGET ${PROJECT_NAME} PROPERTY BUILD_RPATH
        "$<TARGET_BUNDLE_DIR:DsEditorLite>/Contents/Frameworks")
elseif(WIN32)
    set(_spec24_plugin_root "$<TARGET_FILE_DIR:DsEditorLite>")
else()
    set(_spec24_plugin_root "$<TARGET_FILE_DIR:DsEditorLite>/../lib")
endif()
target_include_directories(${PROJECT_NAME} PRIVATE ../../app ../../libs/SynthrtEngine)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    TEST_OTTER_FIXTURES="${LITE_OTTER_FIXTURES}"
    TEST_VOICEBANK_DIR="${LITE_AUDIT_VOICEBANK}"
    TEST_LANGUAGE_PACKAGES="${LITE_AUDIT_LANGUAGE_PACKAGES}"
    TEST_PLUGIN_ROOT="${_spec24_plugin_root}"
    TEST_ONNXRUNTIME_DIR="${_spec24_plugin_root}/plugins/dsinfer/inferencedrivers/onnx/runtime"
)

# Catalog reporting only needs the engine, so it keeps its own executable instead of extending
# the resource-workflow main.
lite_add_test(TestUnsupportedContractReporting SOURCES
    tst_unsupported_contract_reporting.cpp
    tst_unsupported_contract_reporting.h
)
target_include_directories(TestUnsupportedContractReporting PRIVATE ../../app ../../libs/SynthrtEngine)
target_link_libraries(TestUnsupportedContractReporting PRIVATE
    Qt6::Core EditorInferenceCore lite::SynthrtEngine
)
add_dependencies(TestUnsupportedContractReporting DsEditorLite)
lite_register_test(TestUnsupportedContractReporting CATEGORY workflow RESOURCE_TEST TIMEOUT 120)
