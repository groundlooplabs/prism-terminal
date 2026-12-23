set(CMAKE_AUTOMOC ON)
add_library(prism_config STATIC
  include/prism/config/command_palette.hpp
  include/prism/config/config.hpp
  include/prism/config/keybindings.hpp
  src/command_palette.cpp
  src/config.cpp
  src/keybindings.cpp
)
add_library(prism::config ALIAS prism_config)
target_include_directories(prism_config PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_compile_features(prism_config PUBLIC cxx_std_20)
target_link_libraries(prism_config
  PUBLIC Qt6::Core tomlplusplus::tomlplusplus
  PRIVATE prism_flags
)
