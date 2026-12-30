#set(TESTING_CONFIG_OPT FILEPATH ${CMAKE_CURRENT_LIST_DIR}/config.cmake)
#include("cmake/HunterGate.cmake")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

cmake_minimum_required(VERSION 3.15)
project(YPC VERSION 0.6.0)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
# Parser-plugin packaging lives with the analyzer toolkit, but has to be
# available before example/ and test/ applets reach their sign step.
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/toolkit/analyzer/cmake)

if(CMAKE_BUILD_TYPE STREQUAL "")
  if(SGX_MODE STREQUAL "Release")
    set(CMAKE_BUILD_TYPE "Release")
  elseif(SGX_MODE STREQUAL "PreRelease")
    set(CMAKE_BUILD_TYPE "RelWithDebInfo")
  else()
    message(STATUS "CMAKE_BUILD_TYPE not defined, use Debug as default")
    set(CMAKE_BUILD_TYPE "Debug")
  endif()
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(SGX_MODE "Debug")
  set(SGX_HW OFF)
elseif(CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
  set(SGX_MODE "PreRelease")
  set(SGX_HW ON)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
  set(SGX_MODE "Release")
  set(SGX_HW ON)
endif()


if(SGX_MODE STREQUAL "Debug" AND SGX_HW)
  set(SGX_HW OFF)
  message(STATUS "Cannot use SGX_HW=ON when SGX_MODE is Debug, correct it to OFF")
endif()

if(SGX_MODE STREQUAL "Release" AND NOT SGX_HW)
  set(SGX_HW ON)
  message(STATUS "Cannot use SGX_HW=OFF when SGX_MODE is Release, correct it to ON")
endif()

include(vendor)
include(Version)
include(Coverage)
include(Dart)
include(Doxygen)

find_package(SGX)
if(SGX_FOUND)
  message(STATUS "found SGX, build full support")
  add_definitions(-DYPC_ENABLE_SGX)
else()
  message(STATUS "SGX not found, ignore support for SGX")
endif()

include(SGXHelper)
include(FidParserPlugin)

if(SGX_MODE STREQUAL "Debug")
  message(STATUS "This is a Debug version!")
  add_definitions(-DDEBUG)
  add_definitions(-g)
  add_definitions(-O0)
else()
  message(STATUS "This is a " ${SGX_MODE} " version!")
  add_definitions(-O2)
  add_definitions(-DNDEBUG)
endif()

# C-10: Host binary and shared library linker/compiler hardening
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fstack-protector-strong -Wall -Wformat -Wformat-security -Wno-unused-parameter")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fstack-protector-strong -Wall -Wformat -Wformat-security -Wno-unused-parameter")
if(NOT SGX_MODE STREQUAL "Debug")
  set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -D_FORTIFY_SOURCE=2")
  set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -D_FORTIFY_SOURCE=2")
  set(CMAKE_C_FLAGS_RELWITHDEBINFO "${CMAKE_C_FLAGS_RELWITHDEBINFO} -D_FORTIFY_SOURCE=2")
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO} -D_FORTIFY_SOURCE=2")
endif()
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,-z,relro,-z,now,-z,noexecstack")
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,-z,relro,-z,now,-z,noexecstack")

# H-8 / H-9: Domain-separated v2 signature protocol with model_hash binding
option(YPC_SIGNATURE_PROTOCOL_V2
  "Use domain-separated length-prefixed v2 signatures with model_hash binding"
  ON)
if(YPC_SIGNATURE_PROTOCOL_V2)
  add_definitions(-DYPC_SIGNATURE_PROTOCOL_V2)
  message(STATUS "Signature protocol: v2 (domain-separated, length-prefixed, model_hash bound)")
else()
  message(STATUS "Signature protocol: v1 (legacy compatibility mode)")
endif()

# C-9: Root-of-trust separation and anti-rollback settings
set(YPC_EXPECTED_KEYMGR_PROD_ID "0" CACHE STRING
  "Expected SGX ISV ProdID of keymgr enclave (-1 to disable check)")
set(YPC_EXPECTED_APPLET_PROD_ID "2" CACHE STRING
  "Expected SGX ISV ProdID of analyzer applet enclaves (-1 to disable check)")
set(YPC_MIN_PEER_ISVSVN "" CACHE STRING
  "Minimum accepted peer enclave ISVSVN (default: 1 in non-Debug, 0 in Debug)")
set(YPC_TRUSTED_KEYMGR_MRSIGNER "" CACHE STRING
  "Trusted 64-hex MRSIGNER of keymgr enclave (auto-derived in single-step builds if empty)")
set(YPC_TRUSTED_APPLET_MRSIGNER "" CACHE STRING
  "Trusted 64-hex MRSIGNER of analyzer enclaves for default policy (auto-derived in single-step builds if empty)")

if("${YPC_MIN_PEER_ISVSVN}" STREQUAL "")
  if(SGX_MODE STREQUAL "Debug")
    set(YPC_EFFECTIVE_MIN_PEER_ISVSVN "0")
  else()
    set(YPC_EFFECTIVE_MIN_PEER_ISVSVN "1")
  endif()
else()
  set(YPC_EFFECTIVE_MIN_PEER_ISVSVN "${YPC_MIN_PEER_ISVSVN}")
endif()

set(YPC_EFFECTIVE_KEYMGR_MRSIGNER "${YPC_TRUSTED_KEYMGR_MRSIGNER}")
set(YPC_EFFECTIVE_APPLET_MRSIGNER "${YPC_TRUSTED_APPLET_MRSIGNER}")
foreach(_mrs_var YPC_EFFECTIVE_KEYMGR_MRSIGNER YPC_EFFECTIVE_APPLET_MRSIGNER)
  if(NOT "${${_mrs_var}}" STREQUAL "" AND NOT "${${_mrs_var}}" MATCHES "^[0-9a-fA-F]{64}$")
    message(FATAL_ERROR "${_mrs_var} must be exactly 64 hex characters, got '${${_mrs_var}}'")
  endif()
endforeach()
if(SGX_FOUND AND NOT (SGX_HW AND SGX_MODE STREQUAL "Release"))
  _ypc_resolve_signing_key("KEYMGR" _ypc_km_pem)
  _ypc_resolve_signing_key("APPLET" _ypc_ap_pem)
  _ypc_compute_mrsigner_from_pem("${_ypc_km_pem}" _ypc_km_mrsigner)
  _ypc_compute_mrsigner_from_pem("${_ypc_ap_pem}" _ypc_ap_mrsigner)
  if("${YPC_EFFECTIVE_KEYMGR_MRSIGNER}" STREQUAL "")
    set(YPC_EFFECTIVE_KEYMGR_MRSIGNER "${_ypc_km_mrsigner}")
  endif()
  if("${YPC_EFFECTIVE_APPLET_MRSIGNER}" STREQUAL "")
    set(YPC_EFFECTIVE_APPLET_MRSIGNER "${_ypc_ap_mrsigner}")
  endif()
  if(_ypc_km_mrsigner STREQUAL _ypc_ap_mrsigner)
    message(WARNING
      "KEYMGR and APPLET signing keys share the same MRSIGNER (${_ypc_km_mrsigner}). "
      "Production deployments should use separate signing keys (C-9).")
  else()
    message(STATUS "SGX MRSIGNER separation active: keymgr=${_ypc_km_mrsigner}, applet=${_ypc_ap_mrsigner}")
  endif()
endif()

set(CPACK_PACKAGE_NAME "ypc")
set(CPACK_PACKAGE_VENDOR "YeeZTech")
set(CPACK_PACKAGE_CONTACT "fidelius@yeez.tech")
set(CPACK_PACKAGE_DESCRIPTION "Fidelius: YeeZ Privacy Computing")
set(CPACK_COMPONENTS_GROUPING ONE_PER_GROUP)
set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "YeeZTech <contact@yeez.tech>")
set(CPACK_DEBIAN_PACKAGE_SECTION "libs")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
# The packaging script computes Debian dependencies after excluding the Intel
# SGX SDK and PSW packages, which users install separately.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)

include(CPack)

configure_file("${PROJECT_SOURCE_DIR}/cmake/version.h.in" "${PROJECT_SOURCE_DIR}/include/ypc/version.h")
configure_file("${PROJECT_SOURCE_DIR}/cmake/project_path.h.in" "${PROJECT_SOURCE_DIR}/test/project_path.h")

set(FF_PATH ${PROJECT_SOURCE_DIR}/vendor/fflib)
set(FF_SRC_PATH ${FF_PATH}/src)

if(NOT CMAKE_LIBRARY_OUTPUT_DIRECTORY)
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/lib/)
endif()
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/bin/)
endif()
if(NOT CMAKE_ARCHIVE_OUTPUT_DIRECTORY)
  set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/lib/)
endif()

include(ClangTidy)
include(GNUInstallDirs)
set(config_install_dir "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")
set(include_install_dir "${CMAKE_INSTALL_PREFIX}/include")
set(lib_install_dir "${CMAKE_INSTALL_PREFIX}/lib")
set(bin_install_dir "${CMAKE_INSTALL_PREFIX}/bin")

set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")

set(version_config "${generated_dir}/${PROJECT_NAME}ConfigVersion.cmake")
set(project_config "${generated_dir}/${PROJECT_NAME}Config.cmake")
set(util_config "${generated_dir}/Util.cmake")
set(TARGETS_EXPORT_NAME "${PROJECT_NAME}Targets")
set(namespace "${PROJECT_NAME}::")

include(CMakePackageConfigHelpers)
write_basic_package_version_file("${version_config}" COMPATIBILITY SameMinorVersion)

set(LIB_INSTALL_DIR ${CMAKE_INSTALL_LIBDIR})
set(INCLUDE_INSTALL_DIR ${CMAKE_INSTALL_INCLUDEDIR})
configure_package_config_file("cmake/Util.cmake.in"
  "${util_config}"
  INSTALL_DESTINATION "${config_install_dir}"
  PATH_VARS PROJECT_NAME)

configure_package_config_file("cmake/Config.cmake.in"
  "${project_config}"
  INSTALL_DESTINATION "${config_install_dir}"
  PATH_VARS LIB_INSTALL_DIR INCLUDE_INSTALL_DIR PROJECT_NAME)

install(DIRECTORY include/hpda include/toolkit include/ypc
  DESTINATION "${include_install_dir}")
install(DIRECTORY vendor/fflib/include/ff
  DESTINATION "${include_install_dir}")

message(STATUS "--------SGX_MODE: " ${SGX_MODE})
message(STATUS "--------SGX_HW: " ${SGX_HW})
add_subdirectory(vendor/pybind11)

if(SGX_MODE STREQUAL "Debug")
  option(YPC_BUILD_TESTS "Build unit tests" ON)
else()
  option(YPC_BUILD_TESTS "Build unit tests" OFF)
endif()

if(YPC_BUILD_TESTS)
  include(GTest)
  enable_testing()
endif()

add_subdirectory(ypc)
add_subdirectory(hpda)
if(SGX_FOUND)
add_subdirectory(example)
endif()

Doxygen(${PROJECT_SOURCE_DIR})

add_subdirectory(toolkit)
if(YPC_BUILD_TESTS)
  add_subdirectory(test)
endif()
add_subdirectory(test/integrate)

install(
  FILES "${project_config}" "${version_config}" "${util_config}"
  DESTINATION "${config_install_dir}"
  COMPONENT cmake
)
install(
  FILES
    "${PROJECT_SOURCE_DIR}/cmake/FindSGX.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/FidEdlFingerprint.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/default_enclave.lds"
    "${PROJECT_SOURCE_DIR}/cmake/default_enclave_debug.lds"
    "${PROJECT_SOURCE_DIR}/toolkit/analyzer/cmake/FidParserPlugin.cmake"
    "${PROJECT_SOURCE_DIR}/toolkit/analyzer/cmake/GenerateFidParserRegistry.cmake"
    "${PROJECT_SOURCE_DIR}/toolkit/analyzer/cmake/fid_parser_plugin.map"
  DESTINATION "${config_install_dir}"
  COMPONENT sgxcmake
)

# The offline registry utility is a framework tool, but the catalogue of
# already-published enclaves it walks belongs to the project that shipped
# them, so it is installed next to the contracts those projects drop here.
install(
  FILES "${PROJECT_SOURCE_DIR}/cmake/RegisterPublishedParserEnclaves.cmake"
  DESTINATION share/fidelius/registry-tools
)
install(
  PROGRAMS "${PROJECT_SOURCE_DIR}/tools/sign_parser_registry.sh"
  DESTINATION share/fidelius/registry-tools
)


if (UNIX)
  #install(CODE "execute_process(COMMAND ldconfig)")
endif()

