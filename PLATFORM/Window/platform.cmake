enable_language(RC)
target_sources(learnboy PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/net.cpp
  ${CMAKE_CURRENT_LIST_DIR}/system.cpp
  ${CMAKE_CURRENT_LIST_DIR}/learnboy.rc)
set_target_properties(learnboy PROPERTIES WIN32_EXECUTABLE TRUE OUTPUT_NAME LearnBoy)
target_link_libraries(learnboy PRIVATE ws2_32 iphlpapi)
if(MINGW)
  target_link_options(learnboy PRIVATE -static)
endif()

set(LEARNBOY_APP_DIR .)
set(LEARNBOY_DOC_DIR docs)

set(CPACK_PACKAGE_NAME LearnBoy)
set(CPACK_PACKAGE_INSTALL_DIRECTORY LearnBoy)
set(CPACK_PACKAGE_EXECUTABLES LearnBoy LearnBoy)
set(CPACK_NSIS_EXECUTABLES_DIRECTORY .)
set(CPACK_NSIS_DISPLAY_NAME LearnBoy)
set(CPACK_NSIS_PACKAGE_NAME LearnBoy)
set(CPACK_NSIS_INSTALLED_ICON_NAME LearnBoy.exe)
set(CPACK_NSIS_MUI_ICON ${CMAKE_CURRENT_LIST_DIR}/learnboy.ico)
set(CPACK_NSIS_MUI_UNIICON ${CMAKE_CURRENT_LIST_DIR}/learnboy.ico)
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [[
SetOutPath '$INSTDIR'
CreateShortCut '$DESKTOP\\LearnBoy.lnk' '$INSTDIR\\LearnBoy.exe'
]])
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [[Delete '$DESKTOP\\LearnBoy.lnk']])
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/learnboy.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/learnboy.ico)
