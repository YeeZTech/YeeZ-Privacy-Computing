configure_file("${CMAKE_CURRENT_SOURCE_DIR}/project.py.in" "${CMAKE_CURRENT_SOURCE_DIR}/project.py")

find_program(LCOV_PATH lcov)

function(AddPyTest target cmd)
  set(_run_dir "${CMAKE_CURRENT_BINARY_DIR}/${target}_run")
  set(_home_dir "${_run_dir}/home")
  file(MAKE_DIRECTORY "${_home_dir}")
  if(LCOV_PATH)
    add_custom_target(${target}
      COMMAND ${CMAKE_COMMAND} -E env
        "HOME=${_home_dir}"
        "YPC_PARSER_REGISTRY_DIR=${CMAKE_BINARY_DIR}/fidelius/parser-registry.d"
        "LD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib:$ENV{LD_LIBRARY_PATH}"
        python3 "${PROJECT_SOURCE_DIR}/test/integrate/${cmd}"
      WORKING_DIRECTORY "${_run_dir}")
    add_dependencies(post_coverage ${target})
  endif()
  add_test(NAME ${target}
    COMMAND python3 "${PROJECT_SOURCE_DIR}/test/integrate/${cmd}"
    WORKING_DIRECTORY "${_run_dir}")
  set_tests_properties(${target} PROPERTIES
    ENVIRONMENT "HOME=${_home_dir};YPC_PARSER_REGISTRY_DIR=${CMAKE_BINARY_DIR}/fidelius/parser-registry.d;LD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib")
endfunction()

AddPyTest(test_iris test_iris.py)
AddPyTest(test_multi test_findperson_multi.py)
