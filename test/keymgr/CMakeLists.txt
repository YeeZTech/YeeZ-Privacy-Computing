set(keymgr_test_srcs main.cpp)
if(SGX_FOUND)
  list(APPEND keymgr_test_srcs gtest_keymgr.cpp)
endif()

add_executable(gtest_keymgr ${keymgr_test_srcs})
target_link_libraries(gtest_keymgr gtest pthread)
if(SGX_FOUND)
  target_include_directories(gtest_keymgr PRIVATE
    "${SGX_INCLUDE_DIR}"
    "${PROJECT_SOURCE_DIR}/include"
    "${FF_INCLUDE_DIR}")
  target_link_directories(gtest_keymgr PRIVATE "${SGX_LIBRARY_DIR}")
  target_link_libraries(gtest_keymgr
    keymgr_module
    keymgr_utils
    terminus
    core
    core_stdeth
    core_gmssl
    stbox_common)
  add_dependencies(gtest_keymgr keymgr-sign keymgr_gmssl-sign)
endif()
gtest_discover_tests(gtest_keymgr)
AddCoverage(gtest_keymgr)
