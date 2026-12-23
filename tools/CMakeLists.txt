add_executable(prism-replay replay/main.cpp)
target_link_libraries(prism-replay PRIVATE prism::vtcore prism_flags)
