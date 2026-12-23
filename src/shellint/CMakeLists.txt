set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(GEN_HEADER "${GEN_DIR}/embedded_scripts.hpp")
add_custom_command(
  OUTPUT "${GEN_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GEN_DIR}"
  COMMAND "${CMAKE_COMMAND}" "-DSCRIPTS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/scripts"
          "-DOUT=${GEN_HEADER}" -P "${CMAKE_SOURCE_DIR}/cmake/EmbedScripts.cmake"
  DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prism.bash"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prism.zsh"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prism.fish"
    "${CMAKE_SOURCE_DIR}/cmake/EmbedScripts.cmake"
  COMMENT "Embedding Prism shell integration scripts"
  VERBATIM
)
add_library(prism_shellint STATIC
  include/prism/shellint/launcher.hpp
  src/launcher.cpp
  "${GEN_HEADER}"
)
add_library(prism::shellint ALIAS prism_shellint)
target_include_directories(prism_shellint PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_include_directories(prism_shellint PRIVATE "${GEN_DIR}")
target_compile_features(prism_shellint PUBLIC cxx_std_20)
target_link_libraries(prism_shellint PUBLIC prism::pty prism::theme PRIVATE prism_flags)
