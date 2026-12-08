# This overlay selects the synthrt version used by the editor, wolf, and otter.

vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://github.com/diffscope/synthrt.git
    REF dfeb142f12f2c9ea9495ddde6fb47b499616d160
    HEAD_REF main
)

vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS
    FEATURES
        onnx    WITH_ONNX
        cuda12  WITH_CUDA
)

set(_synthrt_dsinfer OFF)
if(WITH_ONNX OR WITH_CUDA)
    set(_synthrt_dsinfer ON)
endif()

set(_synthrt_cuda OFF)
if(WITH_CUDA)
    set(_synthrt_cuda ON)
endif()

set(_synthrt_directml OFF)

if(VCPKG_TARGET_IS_WINDOWS)
    set(_synthrt_directml ON)
endif()

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DSYNTHRT_BUILD_TESTS:BOOL=OFF
        -DSYNTHRT_BUILD_DSINFER:BOOL=${_synthrt_dsinfer}
        -DDSINFER_ENABLE_CUDA:BOOL=${_synthrt_cuda}
        -DDSINFER_ENABLE_DIRECTML:BOOL=${_synthrt_directml}
)

vcpkg_cmake_install()

# Fix up synthrt and synthrt-dsinfer without removing their shared lib/cmake parent. The inference
# library, its CMake package and its install directory are all named synthrt-dsinfer, while the
# imported target keeps the short name synthrt::dsinfer.
vcpkg_cmake_config_fixup(
    PACKAGE_NAME synthrt
    CONFIG_PATH lib/cmake/synthrt
    DO_NOT_DELETE_PARENT_CONFIG_PATH
)
if(_synthrt_dsinfer)
    vcpkg_cmake_config_fixup(
        PACKAGE_NAME synthrt-dsinfer
        CONFIG_PATH lib/cmake/synthrt-dsinfer
        DO_NOT_DELETE_PARENT_CONFIG_PATH
    )
endif()
file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/lib/cmake"
    "${CURRENT_PACKAGES_DIR}/debug/lib/cmake"
)

# Runtime-loaded driver DLLs install under lib/synthrt-dsinfer/plugins.
set(VCPKG_POLICY_ALLOW_DLLS_IN_LIB enabled)

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
)

# Each library keeps its plugins beside its own library directory, so the driver and interpreter
# bundles install into lib/synthrt-dsinfer/plugins/<category>/. A single-level glob matches nothing
# and silently leaves the plugin DLLs without debug symbols, so collect them recursively instead.
file(GLOB_RECURSE _plugin_dlls
    "${CURRENT_PACKAGES_DIR}/lib/synthrt-dsinfer/plugins/*.dll"
    "${CURRENT_PACKAGES_DIR}/debug/lib/synthrt-dsinfer/plugins/*.dll"
)
vcpkg_copy_pdbs(BUILD_PATHS
    "${CURRENT_PACKAGES_DIR}/bin/*.dll"
    "${CURRENT_PACKAGES_DIR}/debug/bin/*.dll"
    ${_plugin_dlls}
)
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
