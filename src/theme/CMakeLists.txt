add_library(prism_theme STATIC
  include/prism/theme/theme.hpp
  src/bundled.cpp
  src/importers.cpp
  src/theme.cpp
)
add_library(prism::theme ALIAS prism_theme)
target_include_directories(prism_theme PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_compile_features(prism_theme PUBLIC cxx_std_20)
target_link_libraries(prism_theme PUBLIC prism::vtcore tomlplusplus::tomlplusplus PRIVATE prism_flags)
