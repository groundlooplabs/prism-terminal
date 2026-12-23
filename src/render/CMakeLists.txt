add_library(prism_font STATIC
  include/prism/render/font_engine.hpp
  include/prism/render/glyph_atlas.hpp
  src/font_engine.cpp
  src/glyph_atlas.cpp
)
add_library(prism::font ALIAS prism_font)
target_include_directories(prism_font PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_compile_features(prism_font PUBLIC cxx_std_20)
target_link_libraries(prism_font PUBLIC
  Freetype::Freetype
  Fontconfig::Fontconfig
  PkgConfig::HARFBUZZ
  prism_flags
)

set(CMAKE_AUTOMOC ON)
add_library(prism_render STATIC
  include/prism/render/terminal_view.hpp
  src/qml_registration.cpp
  src/terminal_view.cpp
)
add_library(prism::render ALIAS prism_render)
target_include_directories(prism_render PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_compile_features(prism_render PUBLIC cxx_std_20)
target_link_libraries(prism_render PUBLIC
  Qt6::Core
  Qt6::Gui
  Qt6::Quick
  Qt6::Qml
  prism::font
  prism::session
  prism::vtcore
  prism::theme
  PRIVATE prism_flags
)
target_compile_options(prism_render PRIVATE -Wall -Wextra -Wpedantic)
