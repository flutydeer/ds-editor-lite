project(GUI LANGUAGES CXX)

# Generic, app-agnostic GUI toolkit: reusable controls, the theme system, the
# animation framework, base interfaces and rendering utilities. Organized into
# Controls/Theme/Animation/Base/Utils subfolders; consumed as <lite/GUI/.../Xxx.h>.
qm_find_qt(Gui Svg Quick)
find_package(Qt6 REQUIRED COMPONENTS GuiPrivate QuickDialogs2)

if(APPLE)
    file(GLOB_RECURSE _src CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/*.h ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/*.mm)
else()
    file(GLOB_RECURSE _src CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/*.h ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
endif()

lite_add_library(GUI STATIC QT_AUTOGEN SOURCES ${_src} "${CMAKE_CURRENT_BINARY_DIR}/ThemeColors.h")
target_include_directories(GUI PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_library(lite::GUI ALIAS GUI)
qt_add_resources(GUI lite_gui_file_picker
    PREFIX "/lite/gui"
    BASE Utils
    FILES Utils/FolderPicker.qml Utils/FilePicker.qml Utils/FileListSelection.qml Utils/PickerAppearance.qml
          Utils/QtCatalog.js
)

target_link_libraries(GUI PUBLIC
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Svg
    Qt${QT_VERSION_MAJOR}::Quick
    lite::Core
    lite::ADT
    lite::Support
)
target_link_libraries(GUI PRIVATE Qt6::GuiPrivate)

# WindowFrameUtils_win uses the Windows DWM API for frame effects.
if(WIN32)
    target_link_libraries(GUI PRIVATE dwmapi)
endif()

if(APPLE)
    # Optional at runtime: older macOS versions use the AppKit frame fallback.
    target_link_libraries(GUI PRIVATE "-framework AppKit" "-framework CoreGraphics"
        "-weak_framework ScreenCaptureKit")
endif()

# Export the shared lite build-include root so linking lite::GUI puts the
# generated <lite/GUI/*.h> forwarding headers on the consumer's path.
target_include_directories(GUI PUBLIC
    $<BUILD_INTERFACE:${LITE_BUILD_INCLUDE_DIR}>
)

# qm_sync_include flattens a directory, so sync each subfolder separately to
# reproduce the <lite/GUI/<Folder>/Xxx.h> layout.
lite_sync_include(GUI DIRECTORY Controls  PREFIX lite/GUI/Controls  FORCE)
lite_sync_include(GUI DIRECTORY Theme      PREFIX lite/GUI/Theme      FORCE)
lite_sync_include(GUI DIRECTORY Animation  PREFIX lite/GUI/Animation  FORCE)
lite_sync_include(GUI DIRECTORY Base       PREFIX lite/GUI/Base       FORCE)
lite_sync_include(GUI DIRECTORY Utils      PREFIX lite/GUI/Utils      FORCE)
