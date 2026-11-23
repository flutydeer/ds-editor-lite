# wolf provides language interpreters. Resources are supplied by wolf-lang-packages.

vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://github.com/diffscope/wolf.git
    REF 6ef9934cc3385e1beaf6e2c9ca1b4efef072c01e
    HEAD_REF main
)

# wolf links dsinfer unconditionally, because the model-backed G2P variant runs its models through
# the driver framework and the singer language map is part of the DiffSinger singer exports.
vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DWOLF_BUILD_TESTS:BOOL=OFF
)

vcpkg_cmake_install()

# The build copies the runtime DLLs that only its plugins load (re2, cpp-pinyin2, LuaJIT, abseil)
# into bin so that a plain build-tree install runs. vcpkg installs those in their own ports and
# rejects the duplicates, so only the libraries of this port stay in bin.
foreach(_wolf_bin IN ITEMS "${CURRENT_PACKAGES_DIR}/bin" "${CURRENT_PACKAGES_DIR}/debug/bin")
    if(EXISTS "${_wolf_bin}")
        file(GLOB _wolf_runtime_files "${_wolf_bin}/*")
        foreach(_wolf_file IN LISTS _wolf_runtime_files)
            get_filename_component(_wolf_name "${_wolf_file}" NAME)
            if(NOT _wolf_name MATCHES "^synthrt-wolf")
                file(REMOVE "${_wolf_file}")
            endif()
        endforeach()
    endif()
endforeach()

vcpkg_cmake_config_fixup(
    PACKAGE_NAME synthrt-wolf
    CONFIG_PATH lib/cmake/synthrt-wolf
)

# Runtime-loaded plugins install DLLs under lib/synthrt-wolf/plugins.
set(VCPKG_POLICY_ALLOW_DLLS_IN_LIB enabled)

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
)

# Each library keeps its plugins beside its own library directory, so the interpreters install into
# lib/synthrt-wolf/plugins/<category>/. A single-level glob matches nothing and silently leaves the
# plugin DLLs without debug symbols, so collect them recursively instead.
file(GLOB_RECURSE _plugin_dlls
    "${CURRENT_PACKAGES_DIR}/lib/synthrt-wolf/plugins/*.dll"
    "${CURRENT_PACKAGES_DIR}/debug/lib/synthrt-wolf/plugins/*.dll"
)
vcpkg_copy_pdbs(BUILD_PATHS
    "${CURRENT_PACKAGES_DIR}/bin/*.dll"
    "${CURRENT_PACKAGES_DIR}/debug/bin/*.dll"
    ${_plugin_dlls}
)
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
