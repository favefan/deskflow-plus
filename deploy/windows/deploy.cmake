# SPDX-FileCopyrightText: (C) 2024 Chris Rizzitello <sithlord48@gmail.com>
# SPDX-License-Identifier: MIT

# HACK This is set when the files is included so its the real path
# calling CMAKE_CURRENT_LIST_DIR after include would return the wrong scope var
set(MY_DIR ${CMAKE_CURRENT_LIST_DIR})

set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_LIBDIR})
include(InstallRequiredSystemLibraries)

configure_file(${MY_DIR}/pre-cpack.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/pre-cpack.cmake @ONLY)
set(CPACK_PRE_BUILD_SCRIPTS ${CMAKE_CURRENT_BINARY_DIR}/pre-cpack.cmake)

set(OS_STRING "win-${BUILD_ARCHITECTURE}")

list(APPEND CPACK_GENERATOR "ZIP")

set(CPACK_PACKAGE_NAME "${CMAKE_PROJECT_PROPER_NAME}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "${DESKFLOW_WINDOWS_ID}")

find_program(WIX_APP NAMES wix HINTS ENV WIX PATH_SUFFIXES bin)
if(WIX_APP)
  list(APPEND CPACK_GENERATOR "WIX")
  set(CPACK_WIX_EXECUTABLE "${WIX_APP}")
  set(CPACK_WIX_VERSION 4)
  set(CPACK_WIX_ARCHITECTURE "${BUILD_ARCHITECTURE}")

  # MSI upgrade comparison uses only three fields, with an unsigned 16-bit build field.
  # Reserve three decimal digits for the fork revision within each upstream patch.
  if(NOT "${DESKFLOW_PLUS_REVISION}" MATCHES "^[0-9][0-9]?[0-9]?$")
    message(FATAL_ERROR "The deskflow-plus MSI revision must be an integer from 0 to 999.")
  endif()
  if(CMAKE_PROJECT_VERSION_MAJOR GREATER 255 OR CMAKE_PROJECT_VERSION_MINOR GREATER 255 OR
     CMAKE_PROJECT_VERSION_PATCH GREATER 65)
    message(FATAL_ERROR "The project version is outside the Windows Installer version range.")
  endif()
  string(REGEX REPLACE "^0+" "" wix_revision "${DESKFLOW_PLUS_REVISION}")
  if(wix_revision STREQUAL "")
    set(wix_revision 0)
  endif()
  math(EXPR wix_build "${CMAKE_PROJECT_VERSION_PATCH} * 1000 + ${wix_revision}")
  if(wix_build GREATER 65535)
    message(FATAL_ERROR "The deskflow-plus MSI build number ${wix_build} exceeds 65535.")
  endif()
  set(DESKFLOW_WIX_VERSION "${CMAKE_PROJECT_VERSION_MAJOR}.${CMAKE_PROJECT_VERSION_MINOR}.${wix_build}")

  set(CPACK_WIX_PROGRAM_MENU_FOLDER "${CMAKE_PROJECT_PROPER_NAME}")
  set(CPACK_PACKAGE_EXECUTABLES "deskflow" "${CMAKE_PROJECT_PROPER_NAME}")
  set(CPACK_WIX_UPGRADE_GUID "D7F25E43-8BA4-498E-9837-DB96713B2D8E")
  set(CPACK_WIX_PRODUCT_ICON "${DESKFLOW_WINDOWS_ICON}")

  list(APPEND CPACK_WIX_EXTENSIONS "WixToolset.Util.wixext" "WixToolset.Firewall.wixext")
  list(APPEND CPACK_WIX_CUSTOM_XMLNS
    "util=http://wixtoolset.org/schemas/v4/wxs/util"
    "firewall=http://wixtoolset.org/schemas/v4/wxs/firewall"
  )

  configure_file(${MY_DIR}/wix-custom.h.in ${CMAKE_CURRENT_BINARY_DIR}/wix-custom.h @ONLY)
  add_library(wix-custom SHARED ${MY_DIR}/wix-custom.cpp)
  target_include_directories(wix-custom PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(wix-custom PRIVATE Msi)

  # Visual Studio builds a different custom action DLL for each configuration.
  set(wix_patch_suffix "")
  set(DESKFLOW_WIX_PATCH_SUFFIX "")
  if(CMAKE_CONFIGURATION_TYPES)
    set(wix_patch_suffix "-$<CONFIG>")
    set(DESKFLOW_WIX_PATCH_SUFFIX "-\${CPACK_BUILD_CONFIG}")
  endif()
  configure_file(${MY_DIR}/wix-patch.xml.in ${CMAKE_CURRENT_BINARY_DIR}/wix-patch.configured.xml @ONLY)
  file(GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/wix-patch${wix_patch_suffix}.xml"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/wix-patch.configured.xml"
  )
endif()

configure_file(${MY_DIR}/cpack-options.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/cpack-options.cmake @ONLY)
set(CPACK_PROJECT_CONFIG_FILE ${CMAKE_CURRENT_BINARY_DIR}/cpack-options.cmake)
