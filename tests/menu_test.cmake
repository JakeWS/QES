# Drives the real program: bad menu input, then a setup option with Docker unreachable, then Quit.
set(input_file "${CMAKE_CURRENT_BINARY_DIR}/qes_menu_input.txt")
file(WRITE "${input_file}" "x\n9\n1\n\n0\n")
set(ENV{DOCKER_HOST} "tcp://127.0.0.1:9")

execute_process(COMMAND "${QES}" INPUT_FILE "${input_file}"
                OUTPUT_VARIABLE output RESULT_VARIABLE result TIMEOUT 60)
file(REMOVE "${input_file}")

if(NOT result EQUAL 0)
    message(FATAL_ERROR "Expected a clean exit but got '${result}'. Output:\n${output}")
endif()
foreach(expected "1. Quick setup" "2. Manual" "0. Quit" "Please enter a number from 0 to 2" "QES needs Docker")
    string(FIND "${output}" "${expected}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Missing '${expected}'. Output:\n${output}")
    endif()
endforeach()
