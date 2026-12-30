option(YPC_ENABLE_CLANG_TIDY "Run clang-tidy checks during host C++ compilation" ON)

function(AddClangTidy target)
  if(NOT YPC_ENABLE_CLANG_TIDY)
    return()
  endif()
  find_program(CLANG-TIDY_PATH clang-tidy)
  if(NOT CLANG-TIDY_PATH)
    message(WARNING "not found clang-tidy, ignore it for " ${target})
  else()
    set_target_properties(${target}
      PROPERTIES CXX_CLANG_TIDY
      "${CLANG-TIDY_PATH};--config="
      )
  endif()
endfunction()
