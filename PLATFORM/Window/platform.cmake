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
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [[
Delete '$DESKTOP\\LearnBoy.lnk'
Push $0
IfSilent learnboy_data_done
ReadEnvStr $0 APPDATA
StrCmp $0 '' learnboy_data_done
IfFileExists '$0\\LearnBoy\\*.*' 0 learnboy_data_done
MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 'Do you also want to delete your LearnBoy saves, save states and settings?$\\n$\\nYes: delete them for good.$\\nNo: keep them for next time.$\\n$\\nFolder: $0\\LearnBoy' /SD IDNO IDNO learnboy_data_done
RMDir /r '$0\\LearnBoy'
IfFileExists '$0\\GBC\\GBC\\settings.txt' learnboy_old_data
IfFileExists '$0\\GBC\\GBC\\games.idx' learnboy_old_data learnboy_data_done
learnboy_old_data:
RMDir /r '$0\\GBC\\GBC'
RMDir '$0\\GBC'
learnboy_data_done:
Pop $0
]])
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/learnboy.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/learnboy.ico)
