target_sources(learnboy PRIVATE ${CMAKE_CURRENT_LIST_DIR}/net.cpp ${CMAKE_CURRENT_LIST_DIR}/system.cpp)

set(LEARNBOY_APP_DIR lib/learnboy)
set(LEARNBOY_DOC_DIR share/doc/learnboy)

install(FILES ${CMAKE_CURRENT_LIST_DIR}/learnboy.desktop DESTINATION share/applications)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/learnboy.svg DESTINATION share/icons/hicolor/scalable/apps)
file(CREATE_LINK ../lib/learnboy/learnboy ${CMAKE_CURRENT_BINARY_DIR}/learnboy-command SYMBOLIC)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/learnboy-command DESTINATION bin RENAME learnboy)

set(CPACK_PACKAGE_NAME learnboy)
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_PACKAGE_CONTACT "Noel Varghese")

set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION games)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libegl1, libasound2t64 | libasound2, libpulse0, libx11-6, libxext6, libxrandr2, libxcursor1, libxi6, libxfixes3, libwayland-client0, libwayland-egl1, libwayland-cursor0, libxkbcommon0, libdecor-0-0, xdg-desktop-portal | zenity")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libgl1")
find_program(LEARNBOY_DPKG_SHLIBDEPS dpkg-shlibdeps)
if(LEARNBOY_DPKG_SHLIBDEPS)
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
else()
  execute_process(COMMAND getconf GNU_LIBC_VERSION OUTPUT_VARIABLE glibc OUTPUT_STRIP_TRAILING_WHITESPACE)
  string(REGEX MATCH "[0-9]+\\.[0-9]+" glibc "${glibc}")
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= ${glibc}), libgl1")
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE arm64)
  else()
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE amd64)
  endif()
endif()

set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_GROUP "Amusements/Games")
set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION_SUMMARY}")
set(CPACK_RPM_PACKAGE_REQUIRES "libGL.so.1()(64bit)")
set(CPACK_RPM_SPEC_MORE_DEFINE "%define _build_id_links none")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
  /usr/share/applications
  /usr/share/doc
  /usr/share/icons
  /usr/share/icons/hicolor
  /usr/share/icons/hicolor/scalable
  /usr/share/icons/hicolor/scalable/apps)
