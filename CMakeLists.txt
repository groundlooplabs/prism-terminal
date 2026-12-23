cmake_minimum_required(VERSION 3.25)
project(Prism VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(PRISM_BUILD_TESTS "Build unit/conformance tests" ON)
option(PRISM_BUILD_APP "Build the Prism executable" ON)
option(PRISM_WERROR "Treat compiler warnings as errors" OFF)
option(PRISM_BUILD_FUZZERS "Build libFuzzer targets (requires clang)" OFF)
option(PRISM_BUILD_TOOLS "Build developer tools (prism-replay)" ON)

# ---------------------------------------------------------------------------
# Dependencies (M0/T0.1). Everything is optional at configure time for the
# libraries that do not need it yet, except Qt6 when building the app.
# ---------------------------------------------------------------------------
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Quick QuickControls2 Qml)
find_package(Freetype REQUIRED)
find_package(Fontconfig REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)
find_package(tomlplusplus REQUIRED)

# Vendored Catch2 v2 single header (see third_party/catch2/LICENSE).
add_library(prism_catch2 INTERFACE)
target_include_directories(prism_catch2 INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

# ---------------------------------------------------------------------------
# Shared warning / sanitizer flags
# ---------------------------------------------------------------------------
add_library(prism_flags INTERFACE)
target_compile_options(prism_flags INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
  -Wcast-align -Wunused -Woverloaded-virtual -Wnull-dereference
  $<$<CONFIG:Debug>:-Werror=return-type>
)
if(PRISM_WERROR)
  target_compile_options(prism_flags INTERFACE -Werror)
endif()

# ---------------------------------------------------------------------------
# Libraries & app
# ---------------------------------------------------------------------------
add_subdirectory(src/vtcore)
add_subdirectory(src/pty)
add_subdirectory(src/layout)
add_subdirectory(src/theme)
add_subdirectory(src/config)
add_subdirectory(src/shellint)
add_subdirectory(src/session)
add_subdirectory(src/render)
if(PRISM_BUILD_APP)
  add_subdirectory(src/app)
endif()
if(PRISM_BUILD_TOOLS)
  add_subdirectory(tools)
endif()
if(PRISM_BUILD_FUZZERS)
  add_executable(prism_fuzz_feed fuzz/fuzz_feed.cpp)
  target_link_libraries(prism_fuzz_feed PRIVATE prism::vtcore)
  target_compile_options(prism_fuzz_feed PRIVATE -fsanitize=fuzzer,address,undefined -g -O1)
  target_link_options(prism_fuzz_feed PRIVATE -fsanitize=fuzzer,address,undefined)
endif()

# ---------------------------------------------------------------------------
# Qt-free dependency rule (T0.3): vtcore, layout, theme must never include Qt.
# ---------------------------------------------------------------------------
add_custom_target(check_no_qt
  COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoQt.cmake"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  COMMENT "Checking that Qt-free libraries do not include Qt headers"
  VERBATIM
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(PRISM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

include(Packaging)
