file(MAKE_DIRECTORY "${TEST_DIR}")
set(source "${TEST_DIR}/source")
set(target "${TEST_DIR}/target")
set(delta "${TEST_DIR}/delta")
set(output "${TEST_DIR}/output")
# Keep the redirected source independent of the CRT's text-mode translation.
file(WRITE "${source}" "original source")
file(WRITE "${target}" "decoded target\n")
execute_process(COMMAND "${XDELTA}" -fae -S none -s "${source}" "${target}" "${delta}"
  RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Could not create delta: ${result}: ${error}")
endif()

set(alias "${source}")
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.14)
  set(alias "${TEST_DIR}/source-link")
  file(REMOVE "${alias}")
  file(CREATE_LINK "${source}" "${alias}")
endif()
foreach(cli IN ITEMS "${XDELTA}" "${DECODER}" "${STDIO_DECODER}")
  foreach(input IN ITEMS "${delta}" "${alias}")
    file(SHA256 "${input}" before)
    execute_process(COMMAND "${cli}" -fd -s - "${delta}" "${input}"
      INPUT_FILE "${source}" RESULT_VARIABLE result ERROR_VARIABLE error)
    file(SHA256 "${input}" after)
    if(NOT result STREQUAL "1" OR NOT error MATCHES "refusing to overwrite an input file"
       OR NOT before STREQUAL after)
      message(FATAL_ERROR "${cli}: expected refusal for ${input}: ${result}: ${error}")
    endif()
  endforeach()

  file(WRITE "${output}" "previous contents longer than the target\n")
  execute_process(COMMAND "${cli}" -fd -s - "${delta}" "${output}"
    INPUT_FILE "${source}" RESULT_VARIABLE result ERROR_VARIABLE error)
  file(READ "${output}" decoded)
  if(NOT result STREQUAL "0" OR NOT decoded STREQUAL "decoded target\n")
    message(FATAL_ERROR "${cli}: failed to replace a distinct output: ${result}: ${error}")
  endif()
endforeach()

# Exercise both creation and refusal through the wide stdio output path.
string(ASCII 230 188 162 unicode_suffix)
set(unicode_output "${TEST_DIR}/output-${unicode_suffix}")
file(REMOVE "${unicode_output}")
execute_process(COMMAND "${STDIO_DECODER}" -d -s "${source}" "${delta}" "${unicode_output}"
  RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Could not create Unicode output: ${result}: ${error}")
endif()
file(SHA256 "${target}" expected)
file(SHA256 "${unicode_output}" actual)
if(NOT actual STREQUAL expected)
  message(FATAL_ERROR "New Unicode output does not match the target")
endif()
file(WRITE "${unicode_output}" "keep these bytes")
file(SHA256 "${unicode_output}" before)
execute_process(COMMAND "${STDIO_DECODER}" -d -s "${source}" "${delta}" "${unicode_output}"
  RESULT_VARIABLE result ERROR_VARIABLE error)
file(SHA256 "${unicode_output}" after)
if(NOT result STREQUAL "1" OR NOT error MATCHES "to overwrite output file specify -f"
   OR NOT before STREQUAL after)
  message(FATAL_ERROR "Expected existing Unicode output to be preserved: ${result}: ${error}")
endif()
