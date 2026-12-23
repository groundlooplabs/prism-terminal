# Runs prism-replay with fixed arguments and compares stdout to a golden file.
# Variables: PRISM_REPLAY, PRISM_CAPTURE, PRISM_GOLDEN, PRISM_ARGS (semicolon list)
execute_process(
  COMMAND "${PRISM_REPLAY}" ${PRISM_ARGS} "${PRISM_CAPTURE}"
  OUTPUT_VARIABLE actual
  RESULT_VARIABLE rc
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "prism-replay failed (${rc}): ${err}")
endif()
file(READ "${PRISM_GOLDEN}" expected)
if(NOT actual STREQUAL expected)
  file(WRITE "${CMAKE_BINARY_DIR}/replay_actual.txt" "${actual}")
  message(FATAL_ERROR "Replay diff for ${PRISM_CAPTURE}\nActual written to ${CMAKE_BINARY_DIR}/replay_actual.txt\n--- expected ---\n${expected}\n--- actual ---\n${actual}")
endif()
message(STATUS "Replay golden matches: ${PRISM_GOLDEN}")
