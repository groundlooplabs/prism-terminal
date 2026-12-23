# Enforces the dependency rule from PLAN.md §1:
#   vtcore, layout and theme must never include Qt headers.
# Usage: cmake -P cmake/CheckNoQt.cmake
#
# Scans the listed trees for `#include <Q...>` / `#include "Q..."` as well as
# Qt module includes (`<QtCore/...>`), and fails with a non-zero exit code if
# any are found. `config` is allowed QtCore, but not QtGui/QtWidgets/QtQuick.

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
if(DEFINED PRISM_SOURCE_DIR)
  set(ROOT "${PRISM_SOURCE_DIR}")
endif()

set(QT_FREE_DIRS
  "src/vtcore"
  "src/layout"
  "src/theme"
)

# Modules that even config/ must not use.
set(CONFIG_FORBIDDEN "QtGui|QtWidgets|QtQuick|QtQml|QtOpenGL|QtNetwork|QtSvg|QtDBus|QtTest")

set(_violations 0)

function(_scan_dir rel_dir pattern)
  file(GLOB_RECURSE _files
    "${ROOT}/${rel_dir}/*.h" "${ROOT}/${rel_dir}/*.hpp"
    "${ROOT}/${rel_dir}/*.c" "${ROOT}/${rel_dir}/*.cc" "${ROOT}/${rel_dir}/*.cpp"
    "${ROOT}/${rel_dir}/*.cmake" "${ROOT}/${rel_dir}/CMakeLists.txt")
  foreach(_f IN LISTS _files)
    file(STRINGS "${_f}" _lines REGEX "${pattern}")
    if(_lines)
      file(RELATIVE_PATH _rel "${ROOT}" "${_f}")
      foreach(_l IN LISTS _lines)
        message(SEND_ERROR "Qt-free dependency violation in ${_rel}: ${_l}")
      endforeach()
      math(EXPR _count "${_violations} + 1")
      set(_violations ${_count} PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

foreach(_dir IN LISTS QT_FREE_DIRS)
  _scan_dir("${_dir}" "#[[:space:]]*include[[:space:]]*[<\"](Q[A-Za-z0-9_/]*|Qt[A-Za-z0-9_/]*)[>\"]")
  _scan_dir("${_dir}" "find_package[[:space:]]*\\([[:space:]]*Qt")
  _scan_dir("${_dir}" "Qt[0-9]*::")
endforeach()

_scan_dir("src/config" "#[[:space:]]*include[[:space:]]*[<\"](Qt[0-9]*/)?(${CONFIG_FORBIDDEN})[A-Za-z0-9_/]*[>\"]")
_scan_dir("src/config" "find_package[[:space:]]*\\([[:space:]]*Qt[0-9]*[[:space:]]+(COMPONENTS[[:space:]]+)?(${CONFIG_FORBIDDEN})")
_scan_dir("src/config" "Qt[0-9]*::(${CONFIG_FORBIDDEN})")

if(_violations GREATER 0)
  message(FATAL_ERROR "check_no_qt: ${_violations} file(s) violate the Qt-free dependency rule")
endif()
message(STATUS "check_no_qt: OK (no Qt headers in vtcore/layout/theme; config limited to QtCore)")
