set(T_SRCS eparser.cpp)

add_ypc_applet(iris_parser
  CRYPTO stdeth
  SRCS ${T_SRCS}
  )

if(SGX_MODE STREQUAL "Debug")
  enclave_sign(iris_parser ROLE APPLET
    CONFIG enclave.config.debug.xml)
else()
  enclave_sign(iris_parser ROLE APPLET
    CONFIG enclave.config.xml)
endif()
