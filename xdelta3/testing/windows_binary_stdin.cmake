file(MAKE_DIRECTORY "${TEST_DIR}")
string(ASCII 26 ctrl_z)
set(source "${TEST_DIR}/source")
set(target "${TEST_DIR}/target")
set(delta "${TEST_DIR}/delta")
set(output "${TEST_DIR}/output")
set(common "first source line\nanother source line${ctrl_z}with binary data\n")
file(WRITE "${source}" "${common}")
file(WRITE "${target}" "${common}new target bytes${ctrl_z}after Ctrl-Z\n")
file(SHA256 "${target}" expected)
execute_process(COMMAND "${XDELTA}" -fae -S none -s "${source}" "${target}" "${delta}"
  RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Could not create delta: ${result}: ${error}")
endif()

function(check_stdin input)
  execute_process(COMMAND "${DECODER}" -dc ${ARGN}
    INPUT_FILE "${input}" OUTPUT_FILE "${output}"
    RESULT_VARIABLE result ERROR_VARIABLE error)
  file(SHA256 "${output}" actual)
  if(NOT result STREQUAL "0" OR NOT actual STREQUAL expected)
    message(FATAL_ERROR "Decode with stdin from ${input}: ${result}: ${error}")
  endif()
endfunction()

check_stdin("${source}" -s - "${delta}")
check_stdin("${delta}" -s "${source}")
