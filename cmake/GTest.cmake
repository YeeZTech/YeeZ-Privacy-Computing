
if(NOT DEFINED ENV{GTEST_REPO})
  find_package(GTest QUIET)
endif()

if(GTest_FOUND)
  message(STATUS "Using system GTest: ${GTEST_LIBRARIES}")
  if(NOT TARGET gtest)
    add_library(gtest INTERFACE IMPORTED)
    target_link_libraries(gtest INTERFACE GTest::GTest)
  endif()
  if(NOT TARGET gtest_main)
    add_library(gtest_main INTERFACE IMPORTED)
    target_link_libraries(gtest_main INTERFACE GTest::Main GTest::GTest)
  endif()
else()
  if(DEFINED ENV{GTEST_REPO})
    set(GIT_REPO $ENV{GTEST_REPO})
  else()
    set(GIT_REPO "https://github.com/google/googletest.git")
  endif()

  include(FetchContent)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY ${GIT_REPO}
    GIT_TAG release-1.12.1
  )

  #For Windows: Prevent overriding the parent project's compiler/linker settings
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  option(INSTALL_GMOCK "Install GMock" OFF)
  option(INSTALL_GTEST "Install GTest" OFF)

  FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)

