cmake_minimum_required(VERSION 3.25)

# Use the configured compiler and launcher, but keep the probe out of the shared cache.
load_cache("${build_dir}" READ_WITH_PREFIX ci_
    CMAKE_CXX_COMPILER CMAKE_CXX_COMPILER_LAUNCHER CMAKE_MAKE_PROGRAM
    CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)

# Depend mode hashes the files the compiler read. Invalidate those results if a
# new source or generated file could now be found earlier in the include search.
function(write_include_paths source binary output)
    file(GLOB_RECURSE paths RELATIVE "${source}" "${source}/*")
    execute_process(COMMAND "${ci_CMAKE_MAKE_PROGRAM}" -C "${binary}" -t targets all
        OUTPUT_VARIABLE targets COMMAND_ERROR_IS_FATAL ANY)

    # These resource types are never included by C++. Keep actual build outputs,
    # including generated C++ sources, even when their inputs are resources.
    set(resource_suffix "[.](qml|qss|json|svg)")
    list(FILTER paths EXCLUDE REGEX "${resource_suffix}$")
    string(REPLACE "\n" ";" targets "${targets}")
    list(FILTER targets EXCLUDE REGEX "${resource_suffix}: phony\r?$")
    string(SHA256 digest "${paths}\n${targets}")
    file(WRITE "${output}" "${digest}\n")
endfunction()

set(ci "${CMAKE_CURRENT_BINARY_DIR}/build/ci")
set(src "${ci}/cache-probe/src")
set(out "${ci}/cache-probe/build")
set(ENV{CCACHE_DIR} "${ci}/cache-probe/cache")
set(ENV{CCACHE_EXTRAFILES} "${ci}/cache-probe/include-paths.txt")
file(MAKE_DIRECTORY "${src}/defaults" "${src}/overrides")
file(WRITE "${src}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.25)
project(CacheProbe LANGUAGES CXX)
add_library(probe OBJECT probe.cpp)
target_include_directories(probe PRIVATE overrides defaults)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/colors.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS colors.json)
endif()
]=])
file(WRITE "${src}/probe.cpp" "#include \"api.h\"\nint probe() { return VALUE; }\n")
file(WRITE "${src}/api.h" "#include <value.h>\n")
file(WRITE "${src}/defaults/value.h" "#define VALUE 1\n")
set(resources "${src}/Panel.qml" "${src}/panel.qss" "${src}/colors.json" "${src}/icon.svg")
file(REMOVE "${src}/overrides/value.h" ${resources})

function(configure_probe)
    execute_process(COMMAND "${CMAKE_COMMAND}" --fresh -S "${src}" -B "${out}" -G Ninja
        "-DCMAKE_MAKE_PROGRAM=${ci_CMAKE_MAKE_PROGRAM}"
        "-DCMAKE_CXX_COMPILER=${ci_CMAKE_CXX_COMPILER}"
        "-DCMAKE_CXX_COMPILER_LAUNCHER=${ci_CMAKE_CXX_COMPILER_LAUNCHER}"
        "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=${ci_CMAKE_MSVC_DEBUG_INFORMATION_FORMAT}"
        -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_BUILD_TYPE=Debug
        COMMAND_ERROR_IS_FATAL ANY)
    write_include_paths("${src}" "${out}" "$ENV{CCACHE_EXTRAFILES}")
endfunction()

set(build "${CMAKE_COMMAND}" --build "${out}")
configure_probe()
execute_process(COMMAND ${build} COMMAND_ERROR_IS_FATAL ANY)

# A theme input also appears in Ninja's target list as a phony dependency of build.ninja.
file(READ "$ENV{CCACHE_EXTRAFILES}" original)
foreach(resource IN LISTS resources)
    file(WRITE "${resource}" "")
endforeach()
configure_probe()
file(READ "$ENV{CCACHE_EXTRAFILES}" updated)
if(NOT original STREQUAL updated)
    message(FATAL_ERROR "Adding UI resources invalidated the compiler cache")
endif()

execute_process(COMMAND ccache --zero-stats COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${build} --clean-first COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ccache --print-stats OUTPUT_VARIABLE stats COMMAND_ERROR_IS_FATAL ANY)
if(NOT stats MATCHES "direct_cache_hit[ \t]+[1-9]")
    message(FATAL_ERROR "No direct cache hit for an unchanged source\n${stats}")
endif()

function(expect_recompile marker)
    execute_process(COMMAND ${build} ${ARGN} OUTPUT_VARIABLE log ERROR_VARIABLE log
        RESULT_VARIABLE result)
    if(result EQUAL 0 OR NOT log MATCHES "${marker}")
        message(FATAL_ERROR "Compiler did not diagnose ${marker}\n${log}")
    endif()
endfunction()

# A cached compile must still tell Ninja about transitive headers.
file(WRITE "${src}/defaults/value.h" "#error changed_header\n")
expect_recompile(changed_header)

# A fresh checkout can introduce a header earlier on the include path.
file(WRITE "${src}/defaults/value.h" "#define VALUE 1\n")
file(WRITE "${src}/overrides/value.h" "#error new_override\n")
write_include_paths("${src}" "${out}" "$ENV{CCACHE_EXTRAFILES}")
expect_recompile(new_override --clean-first)

write_include_paths("${CMAKE_CURRENT_BINARY_DIR}/src" "${build_dir}" "${ci}/include-paths.txt")
message(STATUS "Verified cache reuse across UI changes, header tracking and include precedence")
