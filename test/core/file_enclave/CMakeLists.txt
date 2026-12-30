

add_ypc_applet(file_operator
  CRYPTO stdeth
  SRCS enclave_basic.cpp)

enclave_sign(file_operator ROLE APPLET
  CONFIG enclave.config.xml
  NO_INSTALL_REGISTRY)

add_ypc_applet(file_operator_read
  CRYPTO stdeth
  SRCS enclave_read.cpp)

enclave_sign(file_operator_read ROLE APPLET
  CONFIG enclave.config.xml
  NO_INSTALL_REGISTRY)

add_ypc_applet(file_operator_write
  CRYPTO stdeth
  SRCS enclave_write.cpp)

enclave_sign(file_operator_write ROLE APPLET
  CONFIG enclave.config.xml
  NO_INSTALL_REGISTRY)
