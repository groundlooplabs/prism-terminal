# Binary package metadata (.deb/.rpm through CPack). Arch uses packaging/PKGBUILD.
# Distribution-specific runtime dependencies are passed by packaging/build-package.sh.
set(CPACK_PACKAGE_NAME "prism")
set(CPACK_PACKAGE_VENDOR "GroundLoopLabs")
set(CPACK_PACKAGE_CONTACT "GroundLoopLabs")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/groundlooplabs/prism-terminal")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "GPU-rendered terminal emulator with live shell and theme integration")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_STRIP_FILES ON)
set(CPACK_VERBATIM_VARIABLES ON)

set(CPACK_DEBIAN_PACKAGE_SECTION "x11")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)

set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_AUTOREQ ON)
# Shared directories belong to the distribution, not to this package.
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/share/applications /usr/share/icons /usr/share/icons/hicolor
    /usr/share/licenses /usr/share/man /usr/share/man/man1)
foreach(size 16x16 22x22 24x24 32x32 48x48 64x64 96x96 128x128 256x256 512x512
             scalable symbolic)
  list(APPEND CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
       "/usr/share/icons/hicolor/${size}" "/usr/share/icons/hicolor/${size}/apps")
endforeach()

include(CPack)
