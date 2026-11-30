# Repeat find_package in each consumer directory because imported targets are directory-scoped.

# The inference library, its CMake package and its install directory are all named synthrt-dsinfer,
# while the imported target keeps the short name synthrt::dsinfer.
find_package(synthrt-dsinfer CONFIG QUIET)

if(NOT TARGET synthrt::dsinfer)
    message(FATAL_ERROR
        "synthrt-dsinfer was not found. It comes from synthrt built with its onnx feature; without "
        "it there is no inference backend for the editor to run models on.")
endif()

get_property(_lite_dsinfer_reported GLOBAL PROPERTY LITE_DSINFER_REPORTED)
if(NOT _lite_dsinfer_reported)
    message(STATUS "dsinfer: ${synthrt-dsinfer_DIR}")
    set_property(GLOBAL PROPERTY LITE_DSINFER_REPORTED ON)
endif()
