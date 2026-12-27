set(T_SRCS eparser.cpp )

add_ypc_applet(iris_classifier
  CRYPTO stdeth
  SRCS ${T_SRCS})

if(SGX_MODE STREQUAL "Debug")
  enclave_sign(iris_classifier ROLE APPLET
    CONFIG enclave.config.debug.xml)
else()
  enclave_sign(iris_classifier ROLE APPLET
    CONFIG enclave.config.xml)
endif()

