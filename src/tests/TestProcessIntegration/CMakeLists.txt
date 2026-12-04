project(TestProcessIntegration)

lite_add_test(${PROJECT_NAME}
    SOURCES
        test_main.cpp
        tst_process_integration.h
        tst_headless.cpp
        tst_mcp.cpp
        ../TestSupport/ProcessFixture.cpp
        ../../app/Bootstrap/AppHostMode.cpp
        ../../app/Bootstrap/SingleInstanceCoordinator.cpp
)
find_package(Qt6 REQUIRED COMPONENTS Core Network)
find_package(SndFile CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Core Qt6::Network
    lite::AutomationWire
    lite::DsConnectorCore
    SndFile::sndfile
)
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE shell32 user32)
endif()
add_dependencies(${PROJECT_NAME} DsEditorLite DsConnectorLite)
if(WIN32)
    # Each case starts real editor and connector processes from the build tree.
    set(_process_partitions PARTITIONS 2)
endif()
lite_register_test(${PROJECT_NAME} CATEGORY process GUI TIMEOUT 300 ${_process_partitions}
    ARGS
        --editor "$<TARGET_FILE:DsEditorLite>"
        --connector "$<TARGET_FILE:DsConnectorLite>"
        --platform-plugins "$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>"
)
if(WIN32)
    # The editor and connector need CPU time independently of the test driver.
    set_property(TEST ${PROJECT_NAME}.1 ${PROJECT_NAME}.2 PROPERTY PROCESSORS 2)
endif()
