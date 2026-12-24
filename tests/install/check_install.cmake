# Verify `cmake --install` layout and installed CLI entry points.
if(NOT DEFINED PRISM_BINARY_DIR)
  message(FATAL_ERROR "PRISM_BINARY_DIR must be set")
endif()
set(prefix "${PRISM_BINARY_DIR}/install-test")
file(REMOVE_RECURSE "${prefix}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${PRISM_BINARY_DIR}" --prefix "${prefix}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "cmake --install failed (${rc}):\n${out}\n${err}")
endif()
foreach(rel bin/prism share/applications/prism.desktop
            share/icons/hicolor/scalable/apps/prism.svg
            share/icons/hicolor/512x512/apps/prism.png
            share/icons/hicolor/256x256/apps/prism.png
            share/icons/hicolor/128x128/apps/prism.png
            share/icons/hicolor/48x48/apps/prism.png
            share/icons/hicolor/16x16/apps/prism.png
            share/icons/hicolor/symbolic/apps/prism-symbolic.svg
            share/man/man1/prism.1)
  if(NOT EXISTS "${prefix}/${rel}")
    message(FATAL_ERROR "missing installed file: ${rel}")
  endif()
endforeach()
execute_process(
  COMMAND "${prefix}/bin/prism" --version
  RESULT_VARIABLE ver_rc OUTPUT_VARIABLE ver_out ERROR_VARIABLE ver_err)
if(NOT ver_rc EQUAL 0 OR NOT ver_out MATCHES "prism 0\\.8\\.2")
  message(FATAL_ERROR "installed --version failed (${ver_rc}): ${ver_out} ${ver_err}")
endif()
execute_process(
  COMMAND "${prefix}/bin/prism" --help
  RESULT_VARIABLE help_rc OUTPUT_VARIABLE help_out)
if(NOT help_rc EQUAL 0 OR NOT help_out MATCHES "prism msg <command>")
  message(FATAL_ERROR "installed --help failed (${help_rc}): ${help_out}")
endif()
execute_process(
  COMMAND "${prefix}/bin/prism" --no-such-option
  RESULT_VARIABLE bad_rc OUTPUT_QUIET ERROR_QUIET)
if(NOT bad_rc EQUAL 2)
  message(FATAL_ERROR "invalid option should exit 2, got ${bad_rc}")
endif()
message(STATUS "install layout OK at ${prefix}")
