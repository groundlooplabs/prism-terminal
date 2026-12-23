add_library(prism_vtcore STATIC
  src/cell.cpp
  src/keyboard.cpp
  src/mouse.cpp
  src/parser.cpp
  src/scrollback.cpp
  src/terminal.cpp
  src/util.cpp
)
add_library(prism::vtcore ALIAS prism_vtcore)

target_include_directories(prism_vtcore PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_compile_features(prism_vtcore PUBLIC cxx_std_20)
target_link_libraries(prism_vtcore PUBLIC prism_flags)
