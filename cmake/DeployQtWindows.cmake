function(_lite_require_deployed_file path)
    if(NOT EXISTS "${path}" OR IS_DIRECTORY "${path}")
        message(FATAL_ERROR "Qt deployment is missing ${path}")
    endif()
    file(SIZE "${path}" size)
    if(size EQUAL 0)
        message(FATAL_ERROR "Qt deployment produced an empty file: ${path}")
    endif()
endfunction()

function(lite_verify_windows_qt runtime config)
    set(suffix "")
    if(config STREQUAL "Debug")
        set(suffix d)
    endif()
    _lite_require_deployed_file("${runtime}/plugins/platforms/qwindows${suffix}.dll")
    # Missing QML imports can leave a successful deployment that fails at first use.
    foreach(module IN ITEMS QtQuick/Controls/Basic QtQuick QtQuick/Controls QtQuick/Layouts
            QtQuick/Dialogs QtQuick/Dialogs/quickimpl QtQuick/Shapes QtQuick/Templates QtQml/Models)
        set(directory "${runtime}/qml/${module}")
        _lite_require_deployed_file("${directory}/qmldir")
        file(STRINGS "${directory}/qmldir" plugins REGEX "^(optional +)?plugin +")
        if(NOT plugins)
            message(FATAL_ERROR "Qt deployment is missing the plugin declaration in ${directory}")
        endif()
        foreach(declaration IN LISTS plugins)
            string(REGEX REPLACE "^(optional +)?plugin +([^ ]+).*" "\\2" plugin "${declaration}")
            _lite_require_deployed_file("${directory}/${plugin}${suffix}.dll")
        endforeach()
    endforeach()
    foreach(library IN ITEMS Core Gui Qml QmlModels Quick QuickControls2 QuickControls2Basic
            QuickLayouts QuickDialogs2 QuickDialogs2QuickImpl QuickShapes QuickTemplates2)
        _lite_require_deployed_file("${runtime}/Qt6${library}${suffix}.dll")
    endforeach()
endfunction()

function(lite_deploy_windows_qt tool program app_qml gui_qml config)
    get_filename_component(runtime "${program}" DIRECTORY)
    set(symbols)
    if(config MATCHES "^(Debug|RelWithDebInfo)$")
        set(symbols --pdb)
    endif()
    execute_process(
        COMMAND "${tool}"
            --libdir "${runtime}" --plugindir "${runtime}/plugins"
            --translations zh_CN --qmldir "${app_qml}" --qmldir "${gui_qml}"
            --no-system-d3d-compiler --no-compiler-runtime --no-opengl-sw
            ${symbols} --force --verbose 0 "${program}"
        WORKING_DIRECTORY "${runtime}"
        COMMAND_ERROR_IS_FATAL ANY
    )

    lite_verify_windows_qt("${runtime}" "${config}")
endfunction()
