set(CMAKE_AUTOMOC ON)
add_library(prism_session STATIC
  include/prism/session/session.hpp
  include/prism/session/profiles.hpp
  include/prism/session/snapshot.hpp
  include/prism/session/workspace.hpp
  src/profiles.cpp
  src/selection.cpp
  src/search.cpp
  src/session.cpp
  src/ssh.cpp
  src/workspace.cpp
)
add_library(prism::session ALIAS prism_session)
target_include_directories(prism_session PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_compile_features(prism_session PUBLIC cxx_std_20)
target_link_libraries(prism_session
  PUBLIC Qt6::Core Qt6::Gui prism::vtcore prism::pty prism::layout prism::theme prism::shellint prism::config
  PRIVATE prism_flags)
target_compile_options(prism_session PRIVATE -Wall -Wextra -Wpedantic)
