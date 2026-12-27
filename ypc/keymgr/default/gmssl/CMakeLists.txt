
set(T_SRCS ${PROJECT_SOURCE_DIR}/ypc/keymgr/default/gmssl/ekeymgr.cpp
  ${PROJECT_SOURCE_DIR}/ypc/core/src/core_t/ecommon/signer_verify.cpp
  ${PROJECT_SOURCE_DIR}/ypc/core/src/core_t/ecommon/package.cpp
  ${FF_SRC_PATH}/net/common/archive.cpp
  )

set(edl_path ${PROJECT_SOURCE_DIR}/include/ypc/edl/:${PROJECT_SOURCE_DIR}/include/ypc/stbox)

if(SGX_MODE STREQUAL "Debug")
  set(KEYMGR_GMSSL_LDSCRIPT "${PROJECT_SOURCE_DIR}/ypc/keymgr/default/enclave/ekeymgr_debug.lds")
else()
  set(KEYMGR_GMSSL_LDSCRIPT "${PROJECT_SOURCE_DIR}/ypc/keymgr/default/enclave/ekeymgr.lds")
endif()

add_enclave_library(keymgr_gmssl
  SRCS ${T_SRCS}
  EDL ${PROJECT_SOURCE_DIR}/include/ypc/keymgr/default/enclave/ekeymgr.edl
  EDL_SEARCH_PATHS ${edl_path}
  LDSCRIPT "${KEYMGR_GMSSL_LDSCRIPT}")

target_include_directories(keymgr_gmssl-edlobj PUBLIC
  "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
  "$<BUILD_INTERFACE:${FF_INCLUDE_DIR}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

target_include_directories(keymgr_gmssl PUBLIC
  "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
  "$<BUILD_INTERFACE:${FF_INCLUDE_DIR}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

target_compile_definitions(keymgr_gmssl PRIVATE
  YPC_EXPECTED_APPLET_PROD_ID=${YPC_EXPECTED_APPLET_PROD_ID}
  YPC_MIN_PEER_ISVSVN=${YPC_EFFECTIVE_MIN_PEER_ISVSVN})
if(NOT "${YPC_EFFECTIVE_APPLET_MRSIGNER}" STREQUAL "")
  target_compile_definitions(keymgr_gmssl PRIVATE
    YPC_TRUSTED_APPLET_MRSIGNER="${YPC_EFFECTIVE_APPLET_MRSIGNER}")
endif()

target_link_libraries(keymgr_gmssl PRIVATE stbox_channel_t stbox_crypto_t gmssl_ecc_t gmssl_t)

if(SGX_MODE STREQUAL "Debug")
  enclave_sign(keymgr_gmssl ROLE KEYMGR
    CONFIG ${PROJECT_SOURCE_DIR}/ypc/keymgr/default/enclave/ekeymgr.config.debug.xml)
else()
  enclave_sign(keymgr_gmssl ROLE KEYMGR
    CONFIG ${PROJECT_SOURCE_DIR}/ypc/keymgr/default/enclave/ekeymgr.config.xml)
endif()

install(FILES ${PROJECT_SOURCE_DIR}/lib/keymgr_gmssl.signed.so
  DESTINATION "${lib_install_dir}")
