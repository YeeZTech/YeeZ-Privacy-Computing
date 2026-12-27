set(T_SRCS eparser.cpp )

add_ypc_applet(iris_parser_for_offchain
  CRYPTO stdeth
  SRCS ${T_SRCS}
  )

if(SGX_MODE STREQUAL "Debug")
  enclave_sign(iris_parser_for_offchain KEY enclave_private.pem
    CONFIG ${PROJECT_SOURCE_DIR}/example/iris/analyzer/enclave/enclave.config.debug.xml)
else()
  enclave_sign(iris_parser_for_offchain KEY enclave_private.pem
    CONFIG enclave.config.xml)
endif()
