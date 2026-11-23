# otter provides analyzer interpreters. Model packages are installed separately.

vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://github.com/diffscope/otter.git
    REF 192c3a307df0dd4fa84258eb71c3498d015c60c3
    HEAD_REF main
)

vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS
    FEATURES
        onnx WITH_ONNX
)

# Disable optional dsinfer discovery when the feature is off, even if another port installed it.
set(_otter_disable_dsinfer ON)
if(WITH_ONNX)
    set(_otter_disable_dsinfer OFF)
endif()

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DOTTER_BUILD_TESTS:BOOL=OFF
        -DOTTER_DISABLE_DSINFER:BOOL=${_otter_disable_dsinfer}
)

vcpkg_cmake_install()

# The build copies the runtime DLLs of its dependencies into bin so that a plain build-tree install
# runs. vcpkg installs those in their own ports and rejects the duplicates, so only the libraries of
# this port stay in bin.
foreach(_otter_bin IN ITEMS "${CURRENT_PACKAGES_DIR}/bin" "${CURRENT_PACKAGES_DIR}/debug/bin")
    if(EXISTS "${_otter_bin}")
        file(GLOB _otter_runtime_files "${_otter_bin}/*")
        foreach(_otter_file IN LISTS _otter_runtime_files)
            get_filename_component(_otter_name "${_otter_file}" NAME)
            if(NOT _otter_name MATCHES "^synthrt-otter")
                file(REMOVE "${_otter_file}")
            endif()
        endforeach()
    endif()
endforeach()

vcpkg_cmake_config_fixup(
    PACKAGE_NAME synthrt-otter
    CONFIG_PATH lib/cmake/synthrt-otter
)

# Plugins install DLLs under lib/synthrt-otter/plugins and are loaded dynamically.
set(VCPKG_POLICY_ALLOW_DLLS_IN_LIB enabled)

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
)

# Each library keeps its plugins beside its own library directory, so the interpreters install into
# lib/synthrt-otter/plugins/<category>/. A single-level glob matches nothing and silently leaves the
# plugin DLLs without debug symbols, so collect them recursively instead.
file(GLOB_RECURSE _plugin_dlls
    "${CURRENT_PACKAGES_DIR}/lib/synthrt-otter/plugins/*.dll"
    "${CURRENT_PACKAGES_DIR}/debug/lib/synthrt-otter/plugins/*.dll"
)
vcpkg_copy_pdbs(BUILD_PATHS
    "${CURRENT_PACKAGES_DIR}/bin/*.dll"
    "${CURRENT_PACKAGES_DIR}/debug/bin/*.dll"
    ${_plugin_dlls}
)
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
