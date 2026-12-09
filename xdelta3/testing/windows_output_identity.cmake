if(NOT DEFINED XDELTA OR NOT DEFINED DECODER OR NOT DEFINED STDIO_DECODER OR
   NOT DEFINED SHARED_WRITER OR NOT DEFINED TEST_DIR)
  message(FATAL_ERROR "XDELTA, DECODER, STDIO_DECODER, SHARED_WRITER and TEST_DIR are required")
endif()

file(MAKE_DIRECTORY "${TEST_DIR}")
set(source "${TEST_DIR}/source")
set(target "${TEST_DIR}/target")
set(delta "${TEST_DIR}/delta")
set(decoded "${TEST_DIR}/decoded")
file(WRITE "${source}" "unchanged source content")
file(WRITE "${target}" "unchanged source content plus new bytes")
execute_process(COMMAND "${XDELTA}" -fae -S none -s "${source}" "${target}" "${delta}"
  RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Could not create fixture: ${result}: ${error}")
endif()
file(SHA256 "${source}" source_hash)
file(SHA256 "${delta}" delta_hash)
file(SHA256 "${target}" target_hash)

if(CMAKE_VERSION VERSION_LESS 3.14)
  set(alias "${source}")
else()
  set(alias "${TEST_DIR}/source-link")
  file(REMOVE "${alias}")
  file(CREATE_LINK "${source}" "${alias}")
endif()

foreach(cli IN ITEMS "${XDELTA}" "${DECODER}" "${STDIO_DECODER}")
  # A distinct destination must still be truncated, even with redirected input.
  file(WRITE "${decoded}" "a previous destination longer than the expected reconstructed target")
  execute_process(COMMAND "${cli}" -fd -s - "${delta}" "${decoded}"
    INPUT_FILE "${source}" RESULT_VARIABLE result ERROR_VARIABLE error)
  file(SHA256 "${decoded}" actual)
  if(NOT result STREQUAL "0" OR NOT actual STREQUAL target_hash)
    message(FATAL_ERROR "${cli}: failed to replace a distinct output: ${result}: ${error}")
  endif()

  execute_process(COMMAND "${cli}" -fd -s - "${delta}" "${alias}"
    INPUT_FILE "${source}" RESULT_VARIABLE result ERROR_VARIABLE error)
  file(SHA256 "${source}" actual)
  if(NOT result STREQUAL "1" OR NOT actual STREQUAL source_hash)
    message(FATAL_ERROR "${cli}: failed to preserve redirected source: ${result}: ${error}")
  endif()

  execute_process(COMMAND "${cli}" -fd -s "${source}" "${delta}" "${delta}"
    RESULT_VARIABLE result ERROR_VARIABLE error)
  file(SHA256 "${delta}" actual)
  if(NOT result STREQUAL "1" OR NOT actual STREQUAL delta_hash)
    message(FATAL_ERROR "${cli}: failed to preserve named delta: ${result}: ${error}")
  endif()
endforeach()

function(check_shared_decode cli held output expected_status expected_hash)
  execute_process(COMMAND "${SHARED_WRITER}" "${held}" "${cli}" "${output}"
    WORKING_DIRECTORY "${TEST_DIR}" RESULT_VARIABLE result ERROR_VARIABLE error)
  file(SHA256 "${TEST_DIR}/${output}" actual)
  if(NOT result STREQUAL expected_status OR NOT actual STREQUAL expected_hash OR
     (ARGC GREATER 5 AND NOT error MATCHES "${ARGV5}"))
    message(FATAL_ERROR "${cli}: writer on ${held}, output ${output}: ${result}: ${error}")
  endif()
endfunction()

foreach(held IN ITEMS source decoded)
  file(WRITE "${decoded}" "old destination longer than the reconstruction")
  file(SHA256 "${decoded}" old_hash)
  check_shared_decode("${XDELTA}" "${held}" decoded 1 "${old_hash}")
  check_shared_decode("${DECODER}" "${held}" decoded 0 "${target_hash}")
endforeach()

get_filename_component(alias_name "${alias}" NAME)
check_shared_decode("${DECODER}" source "${alias_name}" 1 "${source_hash}"
  "refusing to overwrite an input file")
