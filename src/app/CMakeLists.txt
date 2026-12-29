set(CMAKE_AUTOMOC ON)

add_library(prism_app_core STATIC
  include/prism/app/app_controller.hpp
  include/prism/app/cli.hpp
  include/prism/app/crash.hpp
  include/prism/app/doctor.hpp
  include/prism/app/ipc.hpp
  include/prism/app/logging.hpp
  include/prism/app/motion.hpp
  include/prism/app/omarchy.hpp
  include/prism/app/settings_controller.hpp
  include/prism/app/window_effects.hpp
  src/app_controller.cpp
  src/cli.cpp
  src/crash.cpp
  src/doctor.cpp
  src/ipc.cpp
  src/logging.cpp
  src/motion.cpp
  src/omarchy.cpp
  src/settings_controller.cpp
  src/window_effects.cpp
)
add_library(prism::app_core ALIAS prism_app_core)
target_include_directories(prism_app_core PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_compile_features(prism_app_core PUBLIC cxx_std_20)
target_link_libraries(prism_app_core PUBLIC
  Qt6::Core
  Qt6::Gui
  Qt6::Network
  Qt6::Quick
  Qt6::Qml
  prism::session
  prism::config
  prism::pty
  prism::vtcore
  PRIVATE prism::shellint prism_flags
)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(PRISM_XCB QUIET IMPORTED_TARGET xcb)
  if(TARGET PkgConfig::PRISM_XCB)
    target_link_libraries(prism_app_core PRIVATE PkgConfig::PRISM_XCB)
    target_compile_definitions(prism_app_core PRIVATE PRISM_HAVE_XCB=1)
  endif()
endif()

add_library(prism_qml STATIC)
set(qml_sources
  "${CMAKE_SOURCE_DIR}/qml/Shell.qml"
  "${CMAKE_SOURCE_DIR}/qml/TabBar.qml"
  "${CMAKE_SOURCE_DIR}/qml/Pane.qml"
  "${CMAKE_SOURCE_DIR}/qml/SplitView.qml"
  "${CMAKE_SOURCE_DIR}/qml/CommandPalette.qml"
  "${CMAKE_SOURCE_DIR}/qml/SearchBar.qml"
  "${CMAKE_SOURCE_DIR}/qml/SerialBar.qml"
  "${CMAKE_SOURCE_DIR}/qml/SerialDialog.qml"
  "${CMAKE_SOURCE_DIR}/qml/SshBar.qml"
  "${CMAKE_SOURCE_DIR}/qml/SshDialog.qml"
  "${CMAKE_SOURCE_DIR}/qml/SettingsPanel.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/AppearancePage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/FontsPage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/TerminalPage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/ShellPage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/KeybindingsPage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/ThemeEditorPage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/AdvancedPage.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/controls/PField.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/controls/PArea.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/controls/PCheck.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/controls/PCombo.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/controls/PSlider.qml"
  "${CMAKE_SOURCE_DIR}/qml/settings/controls/PButton.qml"
  "${CMAKE_SOURCE_DIR}/qml/assets/prism-mark-on-dark.png"
  "${CMAKE_SOURCE_DIR}/qml/assets/prism-mark-on-light.png"
)
qt_add_resources(prism_qml "prism_qml"
  PREFIX "/"
  BASE "${CMAKE_SOURCE_DIR}/qml"
  FILES ${qml_sources}
)
add_library(prism::qml ALIAS prism_qml)

qt_add_executable(prism main.cpp)
target_link_libraries(prism PRIVATE
  prism_app_core
  prism_qml
  prism::render
  prism::session
  prism::config
  prism::font
  prism::vtcore
  prism::pty
  prism::layout
  prism::theme
  Qt6::Core
  Qt6::Gui
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::Qml
  prism_flags
)

include(GNUInstallDirs)
install(TARGETS prism RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES
  "${CMAKE_SOURCE_DIR}/packaging/prism.desktop"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(DIRECTORY "${CMAKE_SOURCE_DIR}/packaging/icons/hicolor/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor")
install(FILES
  "${CMAKE_SOURCE_DIR}/packaging/prism.1"
  DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")
if(EXISTS "${CMAKE_SOURCE_DIR}/LICENSE")
  install(FILES "${CMAKE_SOURCE_DIR}/LICENSE"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/prism")
endif()

