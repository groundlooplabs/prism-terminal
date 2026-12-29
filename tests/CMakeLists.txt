add_library(prism_test_main STATIC support/catch_main.cpp)
target_link_libraries(prism_test_main PUBLIC prism_catch2)

function(prism_add_test NAME)
  cmake_parse_arguments(ARG "" "TIMEOUT" "SOURCES;LIBS" ${ARGN})
  add_executable(${NAME} ${ARG_SOURCES})
  target_link_libraries(${NAME} PRIVATE prism_test_main ${ARG_LIBS} prism_flags)
  target_include_directories(${NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support")
  add_test(NAME ${NAME} COMMAND ${NAME})
  if(ARG_TIMEOUT)
    set_tests_properties(${NAME} PROPERTIES TIMEOUT ${ARG_TIMEOUT})
  endif()
endfunction()

# T0.1 placeholder test
prism_add_test(placeholder_test SOURCES unit/test_placeholder.cpp LIBS prism::vtcore)

# Dependency-rule check (T0.3)
add_test(NAME check_no_qt
  COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_SOURCE_DIR}/cmake/CheckNoQt.cmake")

# vtcore conformance corpus (T1.1 - T1.5)
prism_add_test(test_parser SOURCES vt_conformance/test_parser.cpp LIBS prism::vtcore)
prism_add_test(test_screen SOURCES vt_conformance/test_screen.cpp LIBS prism::vtcore)
prism_add_test(test_scrollback SOURCES vt_conformance/test_scrollback.cpp LIBS prism::vtcore)
prism_add_test(test_modes SOURCES vt_conformance/test_modes.cpp LIBS prism::vtcore)
prism_add_test(test_osc SOURCES vt_conformance/test_osc.cpp LIBS prism::vtcore)
prism_add_test(test_resize SOURCES vt_conformance/test_resize.cpp LIBS prism::vtcore)

# Unit tests
prism_add_test(test_keyboard_mouse SOURCES unit/test_keyboard_mouse.cpp LIBS prism::vtcore)
prism_add_test(test_vtcore_util SOURCES unit/test_vtcore_util.cpp LIBS prism::vtcore)
target_include_directories(test_vtcore_util PRIVATE "${CMAKE_SOURCE_DIR}/src/vtcore/src")

prism_add_test(test_fuzz_smoke
  SOURCES unit/test_fuzz_smoke.cpp "${CMAKE_SOURCE_DIR}/fuzz/fuzz_feed.cpp"
  LIBS prism::vtcore)
set_tests_properties(test_fuzz_smoke PROPERTIES TIMEOUT 120)

# Differential replay smoke test (golden snapshot, T1.7)
if(TARGET prism-replay)
  add_test(NAME replay_golden_basic
    COMMAND "${CMAKE_COMMAND}"
      -DPRISM_REPLAY=$<TARGET_FILE:prism-replay>
      -DPRISM_CAPTURE=${CMAKE_CURRENT_SOURCE_DIR}/vt_conformance/data/replay_basic.bin
      -DPRISM_GOLDEN=${CMAKE_CURRENT_SOURCE_DIR}/vt_conformance/golden/replay_basic.txt
      "-DPRISM_ARGS=--rows;4;--cols;20;--chunk;3"
      -P "${CMAKE_SOURCE_DIR}/cmake/RunReplayTest.cmake")
endif()

# Integration tests (real PTY + real shell)
prism_add_test(test_pty SOURCES integration/test_pty.cpp LIBS prism::pty)
set_tests_properties(test_pty PROPERTIES TIMEOUT 60)

# Pure selection/search unit tests (no Qt event loop, but session lib links Qt6::Core)
prism_add_test(test_selection_search
  SOURCES unit/test_selection_search.cpp
  LIBS prism::session prism::vtcore)
target_link_libraries(test_selection_search PRIVATE Qt6::Core)

# Qt event-loop test harness (QCoreApplication + Catch2 runner)
add_library(prism_qt_test_main STATIC support/qt_core_catch_main.cpp)
target_link_libraries(prism_qt_test_main PUBLIC prism_catch2 Qt6::Core)

function(prism_add_qt_test NAME)
  cmake_parse_arguments(ARG "" "MAIN;TIMEOUT" "SOURCES;LIBS" ${ARGN})
  if(NOT ARG_MAIN)
    set(ARG_MAIN prism_qt_test_main)
  endif()
  add_executable(${NAME} ${ARG_SOURCES})
  target_link_libraries(${NAME} PRIVATE ${ARG_MAIN} ${ARG_LIBS} prism_flags)
  target_include_directories(${NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support")
  add_test(NAME ${NAME} COMMAND ${NAME})
  set_tests_properties(${NAME} PROPERTIES
    TIMEOUT ${ARG_TIMEOUT}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_RUNTIME_DIR=/tmp")
endfunction()
set(prism_qt_test_main_TIMEOUT 60)

prism_add_qt_test(test_session
  SOURCES unit/test_session.cpp
  LIBS prism::session prism::pty prism::vtcore Qt6::Core Qt6::Gui
  TIMEOUT 180)

# Serial port tests (a pseudo-terminal stands in for the line)
prism_add_qt_test(test_serial
  SOURCES unit/test_serial.cpp
  LIBS prism::session prism::pty prism::vtcore prism::layout Qt6::Core Qt6::Gui util
  TIMEOUT 60)

# SSH connection tests (a script stands in for the client)
prism_add_qt_test(test_ssh
  SOURCES unit/test_ssh.cpp
  LIBS prism::session prism::pty prism::vtcore prism::layout Qt6::Core Qt6::Gui
  TIMEOUT 60)

# Font engine tests (T2.2)
prism_add_test(test_font SOURCES render/test_font.cpp LIBS prism::font)
target_compile_definitions(test_font PRIVATE
  PRISM_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts"
  PRISM_TEST_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/render/golden")
set_tests_properties(test_font PROPERTIES
  ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")
# Again with only the bundled fonts, so the no-fallback-glyph path always runs.
add_test(NAME test_font_no_fallback COMMAND test_font "[fallback]")
set_tests_properties(test_font_no_fallback PROPERTIES
  ENVIRONMENT "FONTCONFIG_FILE=${CMAKE_CURRENT_SOURCE_DIR}/fonts/fonts.conf;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

# TerminalView UI tests (T2.3-T2.6) — offscreen + software OpenGL (llvmpipe)
add_library(prism_qt_gui_test_main STATIC support/qt_gui_catch_main.cpp)
target_link_libraries(prism_qt_gui_test_main PUBLIC prism_catch2 Qt6::Gui Qt6::Core)

prism_add_qt_test(test_terminal_view
  MAIN prism_qt_gui_test_main
  SOURCES ui/test_terminal_view.cpp
  LIBS prism::render prism::session prism::pty prism::vtcore prism::font
       prism::theme Qt6::Quick Qt6::Gui Qt6::Core Qt6::Qml
  TIMEOUT 240)
set_target_properties(test_terminal_view PROPERTIES AUTOMOC ON)
target_compile_definitions(test_terminal_view PRIVATE
  PRISM_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
set_tests_properties(test_terminal_view PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RENDER_LOOP=basic;QT_QUICK_BACKEND=opengl;QSG_RHI_BACKEND=opengl;XDG_RUNTIME_DIR=/tmp;QT_LOGGING_RULES=qt.qpa.*=false;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

# Layout tree tests (T3.1)
prism_add_test(test_layout_tree SOURCES unit/test_layout_tree.cpp LIBS prism::layout)

# Keybindings + command palette tests (T3.3)
prism_add_test(test_keybindings SOURCES unit/test_keybindings.cpp LIBS prism::config)

# Workspace tests (M3: tabs/panes/state restore)
prism_add_qt_test(test_workspace
  SOURCES unit/test_workspace.cpp
  LIBS prism::session prism::pty prism::vtcore prism::layout Qt6::Core Qt6::Gui
  TIMEOUT 180)

# Shell / AppController UI tests (M3: tabs, panes, palette, multi-window)
find_package(Qt6 REQUIRED COMPONENTS Test)
prism_add_qt_test(test_shell
  MAIN prism_qt_gui_test_main
  SOURCES ui/test_shell.cpp
  LIBS prism::app_core prism::qml prism::render prism::session prism::config
       prism::pty prism::vtcore prism::layout prism::font prism::theme
       Qt6::Quick Qt6::Gui Qt6::Core Qt6::Qml Qt6::Test util
  TIMEOUT 240)
set_tests_properties(test_shell PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RENDER_LOOP=basic;QT_QUICK_BACKEND=opengl;QSG_RHI_BACKEND=opengl;XDG_RUNTIME_DIR=/tmp;QT_LOGGING_RULES=qt.qpa.*=false;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

# Theme tests (T5.2/T5.3)
prism_add_test(test_theme SOURCES theme/test_theme.cpp LIBS prism::theme)
target_compile_definitions(test_theme PRIVATE
  PRISM_THEME_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/theme/golden")

# Config tests (T5.1)
prism_add_qt_test(test_config
  SOURCES unit/test_config.cpp
  LIBS prism::config Qt6::Core
  TIMEOUT 120)

# Shell integration launcher unit tests (T4.1)
prism_add_test(test_shellint_launcher
  SOURCES unit/test_shellint_launcher.cpp
  LIBS prism::shellint prism::pty prism::theme)

# Shell integration live tests (T4.1): real bash/zsh through Session
prism_add_qt_test(test_shellint_integration
  SOURCES integration/test_shellint.cpp
  LIBS prism::session prism::shellint prism::theme prism::pty prism::vtcore Qt6::Core Qt6::Gui
  TIMEOUT 180)

# Profile resolution tests (T4.2)
prism_add_qt_test(test_profiles
  SOURCES unit/test_profiles.cpp
  LIBS prism::session prism::config prism::pty prism::theme prism::vtcore Qt6::Core Qt6::Gui
  TIMEOUT 120)

# Dotfile compatibility matrix (T4.4): emulated + container-provided homes
prism_add_qt_test(test_compat_matrix
  SOURCES integration/test_compat_matrix.cpp
  LIBS prism::session prism::shellint prism::theme prism::pty prism::vtcore Qt6::Core Qt6::Gui
  TIMEOUT 240)

# Settings GUI backend tests (T5.4/T5.5)
prism_add_qt_test(test_settings_controller
  SOURCES unit/test_settings_controller.cpp
  LIBS prism::app_core prism::config prism::theme prism::pty prism::shellint Qt6::Core Qt6::Gui
  TIMEOUT 120)

# Settings UI tests (T5.4/T5.5): schema coverage, page interactions, goldens
prism_add_qt_test(test_settings_ui
  MAIN prism_qt_gui_test_main
  SOURCES ui/test_settings_ui.cpp
  LIBS prism::app_core prism::qml prism::render prism::session prism::config
       prism::pty prism::vtcore prism::layout prism::font prism::theme
       Qt6::Quick Qt6::Gui Qt6::Core Qt6::Qml Qt6::Test
  TIMEOUT 300)
target_compile_definitions(test_settings_ui PRIVATE
  PRISM_UI_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/golden")
set_tests_properties(test_settings_ui PROPERTIES
  ENVIRONMENT "FONTCONFIG_FILE=${CMAKE_CURRENT_SOURCE_DIR}/fonts/fonts.conf;QT_QPA_PLATFORM=offscreen;QSG_RENDER_LOOP=basic;QT_QUICK_BACKEND=opengl;QSG_RHI_BACKEND=opengl;XDG_RUNTIME_DIR=/tmp;QT_LOGGING_RULES=qt.qpa.*=false;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

# Motion system tests (T6.1)
prism_add_qt_test(test_motion
  SOURCES unit/test_motion.cpp
  LIBS prism::app_core Qt6::Core Qt6::Gui Qt6::Qml
  TIMEOUT 120)

# Window effects tests (T6.3)
prism_add_qt_test(test_window_effects
  MAIN prism_qt_gui_test_main
  SOURCES unit/test_window_effects.cpp
  LIBS prism::app_core Qt6::Core Qt6::Gui Qt6::Qml
  TIMEOUT 120)
set_tests_properties(test_window_effects PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_RUNTIME_DIR=/tmp;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

# Omarchy integration tests (T7.1)
prism_add_qt_test(test_omarchy
  SOURCES unit/test_omarchy.cpp
  LIBS prism::app_core prism::theme Qt6::Core Qt6::Gui Qt6::Qml
  TIMEOUT 120)

# CLI and IPC tests (T7.2)
prism_add_qt_test(test_cli_ipc
  SOURCES unit/test_cli_ipc.cpp
  LIBS prism::app_core Qt6::Core Qt6::Network Qt6::Gui Qt6::Qml
  TIMEOUT 120)

# Install layout / CLI entry points check (T7.2)
if(TARGET prism)
  add_test(NAME install_layout
    COMMAND "${CMAKE_COMMAND}"
      -DPRISM_BINARY_DIR=${CMAKE_BINARY_DIR}
      -P "${CMAKE_CURRENT_SOURCE_DIR}/install/check_install.cmake")
endif()

# Logging, crash handler and doctor tests (T7.3)
prism_add_qt_test(test_diagnostics
  SOURCES unit/test_diagnostics.cpp
  LIBS prism::app_core Qt6::Core Qt6::Network Qt6::Gui Qt6::Qml
  TIMEOUT 180)
