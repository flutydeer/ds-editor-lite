# QtTest reports the runnable functions in declaration order. Passing a function
# name runs all its data rows and the normal per-test initialization and cleanup.
execute_process(COMMAND "${TEST_PROGRAM}" ${TEST_ARGUMENTS} -functions
    OUTPUT_VARIABLE functions COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\r\n" "\n" functions "${functions}")
string(REPLACE "\n" ";" functions "${functions}")
set(index 1)
set(selected)
foreach(line IN LISTS functions)
    if(line MATCHES "^([A-Za-z_][A-Za-z_0-9]*)\\(\\)$")
        if(index EQUAL PARTITION)
            list(APPEND selected "${CMAKE_MATCH_1}")
        endif()
        math(EXPR index "${index} % ${PARTITIONS} + 1")
    endif()
endforeach()
if(NOT selected)
    message(FATAL_ERROR "QtTest reported no functions for partition ${PARTITION}/${PARTITIONS}")
endif()
execute_process(COMMAND "${TEST_PROGRAM}" -v1 ${TEST_ARGUMENTS} ${selected}
    COMMAND_ERROR_IS_FATAL ANY)
