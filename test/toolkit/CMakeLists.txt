add_subdirectory(plugins)

find_package(OpenSSL REQUIRED)
add_executable(gtest_registry
  gtest_registry.cpp
  ${PROJECT_SOURCE_DIR}/toolkit/analyzer/parser_registry.cpp)
target_include_directories(gtest_registry PRIVATE
  "${PROJECT_SOURCE_DIR}/toolkit/analyzer"
  "${PROJECT_SOURCE_DIR}/include"
  "${FF_INCLUDE_DIR}"
  "${OPENSSL_INCLUDE_DIR}")
target_compile_definitions(gtest_registry PRIVATE
  YPC_BUILD_DIR="${CMAKE_BINARY_DIR}")
target_link_libraries(gtest_registry
  gtest
  gtest_main
  core
  stbox_common
  ${OPENSSL_CRYPTO_LIBRARY}
  pthread)
if(SGX_FOUND)
  add_dependencies(gtest_registry iris_parser-sign iris_parser-parser-registry)
endif()
gtest_discover_tests(gtest_registry)
AddCoverage(gtest_registry)
