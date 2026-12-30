# FindPackage cmake file for Intel SGX SDK

cmake_minimum_required(VERSION 3.12)
include(CMakeParseArguments)

find_file(UBUNTU_FOUND lsb-release PATHS /etc)
find_file(CENTOS_FOUND centos-release PATHS /etc)

set(SGX_FOUND "NO")

if(DEFINED SGX_DIR AND NOT "${SGX_DIR}" STREQUAL "" AND EXISTS "${SGX_DIR}")
    set(SGX_PATH "${SGX_DIR}")
elseif(DEFINED SGX_ROOT AND NOT "${SGX_ROOT}" STREQUAL "" AND EXISTS "${SGX_ROOT}")
    set(SGX_PATH "${SGX_ROOT}")
elseif(DEFINED ENV{SGX_SDK} AND NOT "$ENV{SGX_SDK}" STREQUAL "" AND EXISTS "$ENV{SGX_SDK}")
    set(SGX_PATH "$ENV{SGX_SDK}")
elseif(DEFINED ENV{SGX_DIR} AND NOT "$ENV{SGX_DIR}" STREQUAL "" AND EXISTS "$ENV{SGX_DIR}")
    set(SGX_PATH "$ENV{SGX_DIR}")
elseif(DEFINED ENV{SGX_ROOT} AND NOT "$ENV{SGX_ROOT}" STREQUAL "" AND EXISTS "$ENV{SGX_ROOT}")
    set(SGX_PATH "$ENV{SGX_ROOT}")
else()
    set(SGX_PATH "/opt/intel/sgxsdk")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(SGX_COMMON_CFLAGS -m32)
    set(SGX_LIBRARY_PATH ${SGX_PATH}/lib32)
    set(SGX_ENCLAVE_SIGNER ${SGX_PATH}/bin/x86/sgx_sign)
    set(SGX_EDGER8R ${SGX_PATH}/bin/x86/sgx_edger8r)
else()
    set(SGX_COMMON_CFLAGS -m64)
    if(SGX_MODE STREQUAL "Debug")
      set(SGX_LIBRARY_PATH ${SGX_PATH}/lib64)
    elseif(SGX_MODE STREQUAL "PreRelease")
      if(UBUNTU_FOUND)
        set(SGX_LIBRARY_PATH "/lib/x86_64-linux-gnu")
      elseif(CENTOS_FOUND)
        set(SGX_LIBRARY_PATH "/lib64")
      else()
        set(SGX_LIBRARY_PATH "/lib/x86_64-linux-gnu")
      endif()
    elseif(SGX_MODE STREQUAL "Release")
      if(UBUNTU_FOUND)
        set(SGX_LIBRARY_PATH "/lib/x86_64-linux-gnu")
      elseif(CENTOS_FOUND)
        set(SGX_LIBRARY_PATH "/lib64")
      else()
        set(SGX_LIBRARY_PATH "/lib/x86_64-linux-gnu")
      endif()
    else()
      message(FATAL_ERROR "SGX_MODE ${SGX_MODE} is not Debug, PreRelease or Release.")
    endif()
    set(SGX_ENCLAVE_SIGNER ${SGX_PATH}/bin/x64/sgx_sign)
    set(SGX_EDGER8R ${SGX_PATH}/bin/x64/sgx_edger8r)
endif()

find_path(SGX_INCLUDE_DIR sgx.h "${SGX_PATH}/include" NO_DEFAULT_PATH)
find_path(SGX_LIBRARY_DIR libsgx_urts.so "${SGX_LIBRARY_PATH}" NO_DEFAULT_PATH)

if(SGX_INCLUDE_DIR AND SGX_LIBRARY_DIR)
    set(SGX_FOUND "YES")
    set(SGX_INCLUDE_DIR "${SGX_PATH}/include" CACHE PATH "Intel SGX include directory" FORCE)
    set(SGX_TLIBC_INCLUDE_DIR "${SGX_INCLUDE_DIR}/tlibc" CACHE PATH "Intel SGX tlibc include directory" FORCE)
    set(SGX_LIBCXX_INCLUDE_DIR "${SGX_INCLUDE_DIR}/libcxx" CACHE PATH "Intel SGX libcxx include directory" FORCE)
    set(SGX_INCLUDE_DIRS ${SGX_INCLUDE_DIR} ${SGX_TLIBC_INCLUDE_DIR} ${SGX_LIBCXX_INCLUDE_DIR})
    mark_as_advanced(SGX_INCLUDE_DIR SGX_TLIBC_INCLUDE_DIR SGX_LIBCXX_INCLUDE_DIR SGX_LIBRARY_DIR)
    message(STATUS "Found Intel SGX SDK.")
endif()

if(SGX_FOUND)
    #set(SGX_HW ON CACHE BOOL "Run SGX on hardware, OFF for simulation.")
    #set(SGX_MODE PreRelease CACHE STRING "SGX build mode: Debug; PreRelease; Release.")

    if(SGX_HW)
        set(SGX_URTS_LIB sgx_urts)
        set(SGX_USVC_LIB sgx_uae_service)
        set(SGX_TRTS_LIB sgx_trts)
        set(SGX_TSVC_LIB sgx_tservice)
    else()
        set(SGX_URTS_LIB sgx_urts_sim)
        set(SGX_USVC_LIB sgx_uae_service_sim)
        set(SGX_TRTS_LIB sgx_trts_sim)
        set(SGX_TSVC_LIB sgx_tservice_sim)
    endif()

    if(SGX_MODE STREQUAL "Debug")
        set(SGX_COMMON_CFLAGS "${SGX_COMMON_CFLAGS} -O2 -g -DDEBUG -UNDEBUG -UEDEBUG")
    elseif(SGX_MODE STREQUAL "PreRelease")
        set(SGX_COMMON_CFLAGS "${SGX_COMMON_CFLAGS} -O2 -UDEBUG -DNDEBUG -UEDEBUG")
    elseif(SGX_MODE STREQUAL "Release")
        set(SGX_COMMON_CFLAGS "${SGX_COMMON_CFLAGS} -O2 -UDEBUG -DNDEBUG -UEDEBUG")
    else()
        message(FATAL_ERROR "SGX_MODE ${SGX_MODE} is not Debug, PreRelease or Release.")
    endif()

    # C-10: Configurable SGX LVI (CVE-2020-0551) mitigation and linker hardening
    set(YPC_SGX_LVI_MITIGATION "AUTO" CACHE STRING
        "Intel SGX LVI (CVE-2020-0551) mitigation mode: AUTO; LOAD; CF; OFF")
    set(YPC_LVI_BINUTILS_DIR "/usr/local/bin" CACHE PATH
        "Directory containing LVI-mitigated GNU binutils (as/ld)")

    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(_ypc_sgx_libdir "lib32")
    else()
        set(_ypc_sgx_libdir "lib64")
    endif()
    set(SGX_TRUSTED_LIBRARY_PATH "${SGX_PATH}/${_ypc_sgx_libdir}")
    set(SGX_MITIGATION_CFLAGS "")
    set(SGX_MITIGATION_LDFLAGS "")

    string(TOUPPER "${YPC_SGX_LVI_MITIGATION}" _ypc_lvi_mode)
    # Intel SGX SDK only ships LVI-mitigated trusted libraries for HW mode (not *_sim).
    if(SGX_HW AND NOT _ypc_lvi_mode STREQUAL "OFF")
        unset(_ypc_lvi_as)
        if(EXISTS "${YPC_LVI_BINUTILS_DIR}/as")
            set(_ypc_lvi_as "${YPC_LVI_BINUTILS_DIR}/as")
        else()
            find_program(_ypc_lvi_as_found NAMES as)
            set(_ypc_lvi_as "${_ypc_lvi_as_found}")
        endif()
        set(_ypc_as_has_lvi FALSE)
        if(_ypc_lvi_as)
            execute_process(
                COMMAND "${_ypc_lvi_as}" --help
                OUTPUT_VARIABLE _ypc_as_help
                ERROR_VARIABLE _ypc_as_help_err
                RESULT_VARIABLE _ypc_as_rc)
            if(_ypc_as_rc EQUAL 0 AND _ypc_as_help MATCHES "mlfence-after-load")
                set(_ypc_as_has_lvi TRUE)
            endif()
        endif()

        set(_ypc_lvi_target_mode "")
        if(_ypc_lvi_mode STREQUAL "AUTO")
            if(_ypc_as_has_lvi AND EXISTS "${SGX_PATH}/${_ypc_sgx_libdir}/cve_2020_0551_load")
                set(_ypc_lvi_target_mode "LOAD")
            else()
                message(WARNING
                    "SGX LVI mitigation (CVE-2020-0551) inactive: assembler '${_ypc_lvi_as}' "
                    "does not support -mlfence-after-load=yes. Install Intel SGX mitigation "
                    "binutils into ${YPC_LVI_BINUTILS_DIR} (or pass -DYPC_LVI_BINUTILS_DIR=...) "
                    "and rebuild to enable full LVI hardening.")
            endif()
        elseif(_ypc_lvi_mode STREQUAL "LOAD" OR _ypc_lvi_mode STREQUAL "CF")
            string(TOLOWER "${_ypc_lvi_mode}" _ypc_lvi_lower)
            if(NOT _ypc_as_has_lvi)
                message(FATAL_ERROR
                    "YPC_SGX_LVI_MITIGATION=${_ypc_lvi_mode} requested, but assembler "
                    "'${_ypc_lvi_as}' lacks -mlfence-after-load support. Install Intel SGX "
                    "LVI mitigation binutils into ${YPC_LVI_BINUTILS_DIR}.")
            endif()
            if(NOT EXISTS "${SGX_PATH}/${_ypc_sgx_libdir}/cve_2020_0551_${_ypc_lvi_lower}")
                message(FATAL_ERROR
                    "YPC_SGX_LVI_MITIGATION=${_ypc_lvi_mode} requested, but "
                    "${SGX_PATH}/${_ypc_sgx_libdir}/cve_2020_0551_${_ypc_lvi_lower} does not exist.")
            endif()
            set(_ypc_lvi_target_mode "${_ypc_lvi_mode}")
        else()
            message(FATAL_ERROR
                "Invalid YPC_SGX_LVI_MITIGATION='${YPC_SGX_LVI_MITIGATION}' (expected AUTO, LOAD, CF, or OFF)")
        endif()

        if(_ypc_lvi_target_mode STREQUAL "LOAD")
            get_filename_component(_ypc_as_dir "${_ypc_lvi_as}" DIRECTORY)
            set(SGX_MITIGATION_CFLAGS
                "-B${_ypc_as_dir} -fcf-protection=none -mindirect-branch-register -mfunction-return=thunk-extern -fno-plt -Wa,-mlfence-after-load=yes -Wa,-mlfence-before-indirect-branch=memory -Wa,-mlfence-before-ret=shl")
            set(SGX_MITIGATION_LDFLAGS "-B${_ypc_as_dir}")
            set(SGX_TRUSTED_LIBRARY_PATH "${SGX_PATH}/${_ypc_sgx_libdir}/cve_2020_0551_load")
            message(STATUS "Enabled Intel SGX LVI mitigation: LOAD (${SGX_TRUSTED_LIBRARY_PATH})")
        elseif(_ypc_lvi_target_mode STREQUAL "CF")
            get_filename_component(_ypc_as_dir "${_ypc_lvi_as}" DIRECTORY)
            set(SGX_MITIGATION_CFLAGS
                "-B${_ypc_as_dir} -fcf-protection=none -mindirect-branch-register -mfunction-return=thunk-extern -fno-plt -Wa,-mlfence-before-indirect-branch=all -Wa,-mlfence-before-ret=shl")
            set(SGX_MITIGATION_LDFLAGS "-B${_ypc_as_dir}")
            set(SGX_TRUSTED_LIBRARY_PATH "${SGX_PATH}/${_ypc_sgx_libdir}/cve_2020_0551_cf")
            message(STATUS "Enabled Intel SGX LVI mitigation: CF (${SGX_TRUSTED_LIBRARY_PATH})")
        endif()
    elseif(NOT SGX_HW AND (_ypc_lvi_mode STREQUAL "LOAD" OR _ypc_lvi_mode STREQUAL "CF"))
        message(STATUS "Skipping SGX LVI mitigation (${_ypc_lvi_mode}) in Simulation mode (SGX_HW=OFF)")
    endif()

    set(SGX_ENCLAVE_SECURITY_LINK_FLAGS
        "${SGX_MITIGATION_LDFLAGS} -Wl,-z,relro,-z,now,-z,noexecstack -Wl,--gc-sections")

    set(ENCLAVE_INC_FLAGS "-I${SGX_INCLUDE_DIR} -I${SGX_TLIBC_INCLUDE_DIR} -I${SGX_LIBCXX_INCLUDE_DIR}")
    set(ENCLAVE_C_FLAGS "${SGX_COMMON_CFLAGS} -DYPC_SGX -nostdinc -fvisibility=hidden -fpie -ffunction-sections -fdata-sections -fstack-protector-strong ${SGX_MITIGATION_CFLAGS} ${ENCLAVE_INC_FLAGS}")
    set(ENCLAVE_CXX_FLAGS "${ENCLAVE_C_FLAGS} -nostdinc++ -std=c++11")

    set(APP_INC_FLAGS "-I${SGX_PATH}/include")
    set(_ypc_app_fortify "")
    if(NOT SGX_MODE STREQUAL "Debug")
        set(_ypc_app_fortify "-D_FORTIFY_SOURCE=2")
    endif()
    set(APP_C_FLAGS "${SGX_COMMON_CFLAGS} -fPIC -fstack-protector-strong ${_ypc_app_fortify} -Wno-attributes ${APP_INC_FLAGS}")
    set(APP_CXX_FLAGS "${APP_C_FLAGS}")

    # C-9: External/ephemeral enclave signing key resolution (separated KEYMGR vs APPLET)
    set(YPC_KEYMGR_SIGN_KEY "" CACHE FILEPATH
        "External RSA-3072 PEM private key used to sign keymgr enclaves in PreRelease/Debug (falls back to env YPC_KEYMGR_SIGN_KEY)")
    set(YPC_APPLET_SIGN_KEY "" CACHE FILEPATH
        "External RSA-3072 PEM private key used to sign analyzer applet enclaves in PreRelease/Debug (falls back to env YPC_APPLET_SIGN_KEY)")
    set(YPC_ALLOW_EPHEMERAL_DEV_KEYS "" CACHE STRING
        "Allow generating ephemeral per-build dev RSA-3072 keys (ON/OFF; empty falls back to env YPC_ALLOW_EPHEMERAL_DEV_KEYS, default OFF)")

    function(_ypc_compute_mrsigner_from_pem pem_file out_hex_var)
        find_program(_ypc_openssl NAMES openssl)
        find_program(_ypc_python3 NAMES python3)
        if(NOT _ypc_openssl OR NOT _ypc_python3)
            message(FATAL_ERROR "openssl and python3 are required to compute SGX MRSIGNER from ${pem_file}")
        endif()
        execute_process(
            COMMAND "${_ypc_python3}" -c
                "import hashlib, subprocess, sys; out = subprocess.check_output([sys.argv[1], 'rsa', '-in', sys.argv[2], '-modulus', '-noout'], text=True).strip(); mod = bytes.fromhex(out.split('=', 1)[1]); assert len(mod) == 384, len(mod); print(hashlib.sha256(mod[::-1]).hexdigest())"
                "${_ypc_openssl}" "${pem_file}"
            OUTPUT_VARIABLE _mrsigner_hex
            ERROR_VARIABLE _mrsigner_err
            RESULT_VARIABLE _mrsigner_rc
            OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _mrsigner_rc EQUAL 0)
            message(FATAL_ERROR "Failed to compute MRSIGNER for '${pem_file}': ${_mrsigner_err}")
        endif()
        set(${out_hex_var} "${_mrsigner_hex}" PARENT_SCOPE)
    endfunction()

    function(_ypc_resolve_signing_key role out_key_var)
        if(SGX_HW AND SGX_MODE STREQUAL "Release")
            set(${out_key_var} "" PARENT_SCOPE)
            return()
        endif()
        string(TOUPPER "${role}" _role_upper)
        if(_role_upper STREQUAL "KEYMGR")
            set(_explicit_key "${YPC_KEYMGR_SIGN_KEY}")
            set(_dev_key "${CMAKE_BINARY_DIR}/sgx_dev_keys/keymgr_dev_private.pem")
            set(_var_name "YPC_KEYMGR_SIGN_KEY")
        elseif(_role_upper STREQUAL "APPLET")
            set(_explicit_key "${YPC_APPLET_SIGN_KEY}")
            set(_dev_key "${CMAKE_BINARY_DIR}/sgx_dev_keys/applet_dev_private.pem")
            set(_var_name "YPC_APPLET_SIGN_KEY")
        else()
            message(FATAL_ERROR "Unsupported enclave signing ROLE '${role}' (expected KEYMGR or APPLET)")
        endif()

        if("${_explicit_key}" STREQUAL "" AND DEFINED ENV{${_var_name}} AND NOT "$ENV{${_var_name}}" STREQUAL "")
            set(_explicit_key "$ENV{${_var_name}}")
        endif()

        if(NOT "${_explicit_key}" STREQUAL "")
            get_filename_component(_resolved "${_explicit_key}" ABSOLUTE)
            if(NOT EXISTS "${_resolved}")
                message(FATAL_ERROR "${_var_name} points to non-existent file: ${_resolved}")
            endif()
            set(${out_key_var} "${_resolved}" PARENT_SCOPE)
            return()
        endif()

        set(_allow_ephemeral OFF)
        set(_eph_raw "${YPC_ALLOW_EPHEMERAL_DEV_KEYS}")
        if("${_eph_raw}" STREQUAL "" AND DEFINED ENV{YPC_ALLOW_EPHEMERAL_DEV_KEYS})
            set(_eph_raw "$ENV{YPC_ALLOW_EPHEMERAL_DEV_KEYS}")
        endif()
        if(NOT "${_eph_raw}" STREQUAL "")
            string(TOUPPER "${_eph_raw}" _eph_upper)
            if(_eph_upper MATCHES "^(1|ON|TRUE|YES)$")
                set(_allow_ephemeral ON)
            elseif(NOT _eph_upper MATCHES "^(0|OFF|FALSE|NO)$")
                message(FATAL_ERROR "Invalid YPC_ALLOW_EPHEMERAL_DEV_KEYS='${_eph_raw}' (expected ON or OFF)")
            endif()
        endif()

        if(SGX_MODE STREQUAL "Debug" OR _allow_ephemeral)
            if(NOT EXISTS "${_dev_key}")
                find_program(_ypc_openssl NAMES openssl)
                if(NOT _ypc_openssl)
                    message(FATAL_ERROR "openssl is required to generate ephemeral SGX dev signing key")
                endif()
                file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/sgx_dev_keys")
                execute_process(
                    COMMAND "${_ypc_openssl}" genrsa -out "${_dev_key}" -3 3072
                    RESULT_VARIABLE _gen_rc
                    ERROR_VARIABLE _gen_err)
                if(NOT _gen_rc EQUAL 0)
                    message(FATAL_ERROR "Failed to generate ephemeral SGX dev key '${_dev_key}': ${_gen_err}")
                endif()
                execute_process(COMMAND chmod 600 "${_dev_key}")
                message(STATUS "Generated ephemeral SGX ${_role_upper} dev signing key: ${_dev_key}")
            endif()
            set(${out_key_var} "${_dev_key}" PARENT_SCOPE)
            return()
        endif()

        message(FATAL_ERROR
            "No signing key configured for SGX ${_role_upper} enclaves in SGX_MODE=${SGX_MODE}. "
            "Committed repository keys were removed for security (C-9). "
            "Provide -D${_var_name}=/path/to/private.pem (or env ${_var_name}, separate keys for KEYMGR and APPLET), "
            "use SGX_MODE=Release for two-step offline signing, or pass "
            "-DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON (or env YPC_ALLOW_EPHEMERAL_DEV_KEYS=ON) for local non-production testing.")
    endfunction()

    function(_build_edl_obj edl edl_search_paths use_prefix edl_depends)
        get_filename_component(EDL_NAME ${edl} NAME_WE)
        get_filename_component(EDL_ABSPATH ${edl} ABSOLUTE)
        set(EDL_T_C "${CMAKE_CURRENT_BINARY_DIR}/${EDL_NAME}_t.c")
        set(SEARCH_PATHS "")
        foreach(path ${edl_search_paths})
            get_filename_component(ABSPATH ${path} ABSOLUTE)
            list(APPEND SEARCH_PATHS "${ABSPATH}")
        endforeach()
        list(APPEND SEARCH_PATHS "${SGX_PATH}/include")
        string(REPLACE ";" ":" SEARCH_PATHS "${SEARCH_PATHS}")
        if(${use_prefix})
            set(USE_PREFIX "--use-prefix")
        endif()
        add_custom_command(OUTPUT ${EDL_T_C}
                           COMMAND ${SGX_EDGER8R} ${USE_PREFIX} --trusted ${EDL_ABSPATH} --search-path ${SEARCH_PATHS}
                           DEPENDS ${EDL_ABSPATH} ${edl_depends}
                           WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
                           VERBATIM)

        add_library(${target}-edlobj OBJECT ${EDL_T_C})
        set_target_properties(${target}-edlobj PROPERTIES COMPILE_FLAGS ${ENCLAVE_C_FLAGS})
        target_include_directories(${target}-edlobj PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

        set_property(DIRECTORY APPEND PROPERTY ADDITIONAL_MAKE_CLEAN_FILES "${CMAKE_CURRENT_BINARY_DIR}/${EDL_NAME}_t.h")
    endfunction()

    # build trusted static library to be linked into enclave library
    function(add_trusted_library target)
        set(optionArgs USE_PREFIX)
        set(oneValueArgs EDL LDSCRIPT)
        set(multiValueArgs SRCS EDL_SEARCH_PATHS EDL_DEPENDS)
        cmake_parse_arguments("SGX" "${optionArgs}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
        if("${SGX_EDL}" STREQUAL "")
            message(FATAL_ERROR "${target}: SGX enclave edl file is not provided!")
        endif()
        if("${SGX_EDL_SEARCH_PATHS}" STREQUAL "")
            message(FATAL_ERROR "${target}: SGX enclave edl file search paths are not provided!")
        endif()
        if(NOT "${SGX_LDSCRIPT}" STREQUAL "")
            get_filename_component(LDS_ABSPATH ${SGX_LDSCRIPT} ABSOLUTE)
            set(LDSCRIPT_FLAG "-Wl,--version-script=${LDS_ABSPATH}")
        endif()

        _build_edl_obj("${SGX_EDL}" "${SGX_EDL_SEARCH_PATHS}"
                       "${SGX_USE_PREFIX}" "${SGX_EDL_DEPENDS}")

        add_library(${target} STATIC ${SGX_SRCS} $<TARGET_OBJECTS:${target}-edlobj>)
        set_target_properties(${target} PROPERTIES COMPILE_FLAGS ${ENCLAVE_CXX_FLAGS})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

              #-Wl,--whole-archive -l${SGX_TRTS_LIB} -Wl,--no-whole-archive \
              target_link_libraries(${target} PRIVATE "${SGX_COMMON_CFLAGS} \
            -Wl,--no-undefined -nostdlib -nodefaultlibs -nostartfiles -L${SGX_LIBRARY_PATH} \
            -Wl,--start-group -lsgx_tstdc -lsgx_tcxx -lsgx_tkey_exchange -lsgx_tcrypto -l${SGX_TSVC_LIB} -Wl,--end-group \
            -Wl,-Bstatic -Wl,-Bsymbolic -Wl,--no-undefined \
            -Wl,-pie,-eenclave_entry -Wl,--export-dynamic \
            ${LDSCRIPT_FLAG} \
            -Wl,--defsym,__ImageBase=0")
    endfunction()

    # build enclave shared library
    function(add_enclave_library target)
        set(optionArgs USE_PREFIX)
        set(oneValueArgs EDL LDSCRIPT)
        set(multiValueArgs SRCS TRUSTED_LIBS EDL_SEARCH_PATHS EDL_DEPENDS)
        cmake_parse_arguments("SGX" "${optionArgs}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
        if("${SGX_EDL}" STREQUAL "")
            message(FATAL_ERROR "${target}: SGX enclave edl file is not provided!")
        endif()
        if("${SGX_EDL_SEARCH_PATHS}" STREQUAL "")
            message(FATAL_ERROR "${target}: SGX enclave edl file search paths are not provided!")
        endif()
        if(NOT "${SGX_LDSCRIPT}" STREQUAL "")
            get_filename_component(LDS_ABSPATH ${SGX_LDSCRIPT} ABSOLUTE)
            set(LDSCRIPT_FLAG "-Wl,--version-script=${LDS_ABSPATH}")
        endif()

        _build_edl_obj("${SGX_EDL}" "${SGX_EDL_SEARCH_PATHS}"
                       "${SGX_USE_PREFIX}" "${SGX_EDL_DEPENDS}")

        add_library(${target} SHARED ${SGX_SRCS} $<TARGET_OBJECTS:${target}-edlobj>)
        set_target_properties(${target} PROPERTIES COMPILE_FLAGS ${ENCLAVE_CXX_FLAGS})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

        set(TLIB_LIST "")
        foreach(TLIB ${SGX_TRUSTED_LIBS})
            string(APPEND TLIB_LIST "$<TARGET_FILE:${TLIB}> ")
            add_dependencies(${target} ${TLIB})
        endforeach()

        target_link_libraries(${target} PRIVATE "${SGX_COMMON_CFLAGS} \
            ${SGX_ENCLAVE_SECURITY_LINK_FLAGS} \
            -Wl,--no-undefined -nostdlib -nodefaultlibs -nostartfiles \
            -L${SGX_TRUSTED_LIBRARY_PATH} -L${SGX_LIBRARY_PATH} \
            -Wl,--whole-archive -l${SGX_TRTS_LIB} -Wl,--no-whole-archive \
            -Wl,--start-group ${TLIB_LIST} -lsgx_tstdc -lsgx_tcxx -lsgx_tkey_exchange -lsgx_tcrypto -l${SGX_TSVC_LIB} -Wl,--end-group \
            -Wl,-Bstatic -Wl,-Bsymbolic -Wl,--no-undefined \
            -Wl,-pie,-eenclave_entry -Wl,--export-dynamic \
            ${LDSCRIPT_FLAG} \
            -Wl,--defsym,__ImageBase=0")
    endfunction()

    # build static library that to be linked to enclave, without any edl
    function(add_sgx_library target)
        set(optionArgs USE_PREFIX)
        set(oneValueArgs LDSCRIPT)
        set(multiValueArgs SRCS TRUSTED_LIBS)
        cmake_parse_arguments("SGX" "${optionArgs}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

        if(NOT "${SGX_LDSCRIPT}" STREQUAL "")
            get_filename_component(LDS_ABSPATH ${SGX_LDSCRIPT} ABSOLUTE)
            set(LDSCRIPT_FLAG "-Wl,--version-script=${LDS_ABSPATH}")
        endif()

        add_library(${target} STATIC ${SGX_SRCS})

        separate_arguments(_sgx_enclave_c_opts UNIX_COMMAND "${ENCLAVE_C_FLAGS}")
        separate_arguments(_sgx_enclave_cxx_opts UNIX_COMMAND "${ENCLAVE_CXX_FLAGS}")
        target_compile_options(${target} PRIVATE
          $<$<COMPILE_LANGUAGE:C>:${_sgx_enclave_c_opts}>
          $<$<COMPILE_LANGUAGE:CXX>:${_sgx_enclave_cxx_opts}>)

        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

              #-Wl,--whole-archive -l${SGX_TRTS_LIB} -Wl,--no-whole-archive \
              target_link_libraries(${target} PRIVATE "${SGX_COMMON_CFLAGS} \
            -Wl,--no-undefined -nostdlib -nodefaultlibs -nostartfiles -L${SGX_LIBRARY_PATH} \
            -Wl,--start-group -lsgx_tstdc -lsgx_tcxx -lsgx_tkey_exchange -lsgx_tcrypto -l${SGX_TSVC_LIB} -Wl,--end-group \
            -Wl,-Bstatic -Wl,-Bsymbolic -Wl,--no-undefined \
            -Wl,-pie,-eenclave_entry -Wl,--export-dynamic \
            ${LDSCRIPT_FLAG} \
            -Wl,--defsym,__ImageBase=0")
    endfunction()

    # sign the enclave, according to configurations one-step or two-step signing will be performed.
    # default one-step signing output enclave name is target.signed.so, change it with OUTPUT option.
    function(enclave_sign target)
        set(optionArgs NO_INSTALL_REGISTRY)
        set(oneValueArgs KEY ROLE CONFIG OUTPUT)
        cmake_parse_arguments("SGX" "${optionArgs}" "${oneValueArgs}" "" ${ARGN})
        if("${SGX_CONFIG}" STREQUAL "")
            message(FATAL_ERROR "${target}: SGX enclave config is not provided!")
        endif()
        if("${SGX_KEY}" STREQUAL "")
            if(NOT "${SGX_ROLE}" STREQUAL "")
                _ypc_resolve_signing_key("${SGX_ROLE}" KEY_ABSPATH)
            elseif(NOT SGX_HW OR NOT SGX_MODE STREQUAL "Release")
                message(FATAL_ERROR "Private key (KEY) or signing ROLE (KEYMGR|APPLET) is not provided!")
            endif()
        else()
            get_filename_component(KEY_ABSPATH ${SGX_KEY} ABSOLUTE)
        endif()
        if("${SGX_OUTPUT}" STREQUAL "")
            set(OUTPUT_NAME "${target}.signed.so")
        else()
            set(OUTPUT_NAME ${SGX_OUTPUT})
        endif()

        get_filename_component(CONFIG_ABSPATH ${SGX_CONFIG} ABSOLUTE)
        get_target_property(TARGET_OUTPUT_DIR ${target}
                            LIBRARY_OUTPUT_DIRECTORY)
        if(NOT TARGET_OUTPUT_DIR OR
           TARGET_OUTPUT_DIR STREQUAL "TARGET_OUTPUT_DIR-NOTFOUND")
            set(TARGET_OUTPUT_DIR "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
        endif()
        if(NOT IS_ABSOLUTE "${TARGET_OUTPUT_DIR}")
            get_filename_component(TARGET_OUTPUT_DIR "${TARGET_OUTPUT_DIR}"
                                   ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
        endif()

        if(SGX_HW AND SGX_MODE STREQUAL "Release")
            add_custom_target(${target}-sign ALL
                              BYPRODUCTS "${TARGET_OUTPUT_DIR}/${target}_hash.hex"
                              COMMAND ${SGX_ENCLAVE_SIGNER} gendata -config ${CONFIG_ABSPATH}
                                      -enclave $<TARGET_FILE:${target}> -out "${TARGET_OUTPUT_DIR}/${target}_hash.hex"
                              COMMAND ${CMAKE_COMMAND} -E cmake_echo_color
                                  --cyan "SGX production enclave first step signing finished, \
    use ${CMAKE_CURRENT_BINARY_DIR}/${target}_hash.hex for second step"
                              WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        else()
            add_custom_target(${target}-sign ALL
                              BYPRODUCTS "${TARGET_OUTPUT_DIR}/${OUTPUT_NAME}"
                              COMMAND ${SGX_ENCLAVE_SIGNER} sign -key ${KEY_ABSPATH} -config ${CONFIG_ABSPATH}
                              -enclave $<TARGET_FILE:${target}> -out "${TARGET_OUTPUT_DIR}/${OUTPUT_NAME}"
                              COMMAND ${SGX_ENCLAVE_SIGNER} dump -enclave "${TARGET_OUTPUT_DIR}/${OUTPUT_NAME}" -dumpfile /dev/null
                              WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        endif()
        add_dependencies(${target}-sign ${target})

        get_target_property(PARSER_MODULE_ID ${target}
                            FID_PARSER_MODULE_ID)
        get_target_property(PARSER_EDL ${target} FID_PARSER_EDL)
        get_target_property(PARSER_EDL_SEARCH_PATHS ${target}
                            FID_PARSER_EDL_SEARCH_PATHS)
        if(COMMAND fid_register_parser_enclave AND
           PARSER_MODULE_ID AND PARSER_EDL AND
           NOT PARSER_MODULE_ID STREQUAL "PARSER_MODULE_ID-NOTFOUND" AND
           NOT PARSER_EDL STREQUAL "PARSER_EDL-NOTFOUND")
            set(_fid_reg_extra_args)
            if(SGX_NO_INSTALL_REGISTRY)
                list(APPEND _fid_reg_extra_args NO_INSTALL_REGISTRY)
            endif()
            if(SGX_HW AND SGX_MODE STREQUAL "Release")
                fid_register_parser_enclave(
                    NAME ${target}
                    MODULE_ID ${PARSER_MODULE_ID}
                    ENCLAVE "${TARGET_OUTPUT_DIR}/${OUTPUT_NAME}"
                    EDL "${PARSER_EDL}"
                    EDL_SEARCH_PATHS ${PARSER_EDL_SEARCH_PATHS}
                    DEPENDS ${target}-sign
                    EXCLUDE_FROM_ALL OPTIONAL_INSTALL
                    ${_fid_reg_extra_args})
                message(STATUS
                    "${target}: after sgx_sign catsig, build target "
                    "${target}-parser-registry and run install again")
            else()
                fid_register_parser_enclave(
                    NAME ${target}
                    MODULE_ID ${PARSER_MODULE_ID}
                    ENCLAVE "${TARGET_OUTPUT_DIR}/${OUTPUT_NAME}"
                    EDL "${PARSER_EDL}"
                    EDL_SEARCH_PATHS ${PARSER_EDL_SEARCH_PATHS}
                    DEPENDS ${target}-sign
                    ${_fid_reg_extra_args})
            endif()
        endif()

        set(CLEAN_FILES "$<TARGET_FILE_DIR:${target}>/${OUTPUT_NAME};$<TARGET_FILE_DIR:${target}>/${target}_hash.hex")
        set_property(DIRECTORY APPEND PROPERTY ADDITIONAL_MAKE_CLEAN_FILES "${CLEAN_FILES}")
    endfunction()

    function(add_untrusted_library target mode)
        set(optionArgs USE_PREFIX)
        set(multiValueArgs SRCS EDL EDL_SEARCH_PATHS EDL_DEPENDS)
        cmake_parse_arguments("SGX" "${optionArgs}" "" "${multiValueArgs}" ${ARGN})
        if("${SGX_EDL}" STREQUAL "")
            message(FATAL_ERROR "SGX enclave edl file is not provided!")
        endif()
        if("${SGX_EDL_SEARCH_PATHS}" STREQUAL "")
            message(FATAL_ERROR "SGX enclave edl file search paths are not provided!")
        endif()

        set(EDL_U_SRCS "")
        foreach(EDL ${SGX_EDL})
            get_filename_component(EDL_NAME ${EDL} NAME_WE)
            get_filename_component(EDL_ABSPATH ${EDL} ABSOLUTE)
            set(EDL_U_C "${CMAKE_CURRENT_BINARY_DIR}/${EDL_NAME}_u.c")
            set(SEARCH_PATHS "")
            foreach(path ${SGX_EDL_SEARCH_PATHS})
                get_filename_component(ABSPATH ${path} ABSOLUTE)
                list(APPEND SEARCH_PATHS "${ABSPATH}")
            endforeach()
            list(APPEND SEARCH_PATHS "${SGX_PATH}/include")
            string(REPLACE ";" ":" SEARCH_PATHS "${SEARCH_PATHS}")
            if(${SGX_USE_PREFIX})
                set(USE_PREFIX "--use-prefix")
            endif()
            add_custom_command(OUTPUT ${EDL_U_C}
                               COMMAND ${SGX_EDGER8R} ${USE_PREFIX} --untrusted ${EDL_ABSPATH} --search-path ${SEARCH_PATHS}
                               DEPENDS ${EDL_ABSPATH} ${SGX_EDL_DEPENDS}
                               WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
                               VERBATIM)

            list(APPEND EDL_U_SRCS ${EDL_U_C})
        endforeach()

        add_library(${target} ${mode} ${SGX_SRCS} ${EDL_U_SRCS})
        set_target_properties(${target} PROPERTIES COMPILE_FLAGS ${APP_CXX_FLAGS})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
        target_link_libraries(${target} PRIVATE "${SGX_COMMON_CFLAGS} \
                                         -L${SGX_LIBRARY_PATH} \
                                         -l${SGX_URTS_LIB} \
                                         -l${SGX_USVC_LIB} \
                                         -lsgx_ukey_exchange \
                                         -lpthread")

        set_property(DIRECTORY APPEND PROPERTY ADDITIONAL_MAKE_CLEAN_FILES "${CMAKE_CURRENT_BINARY_DIR}/${EDL_NAME}_u.h")
    endfunction()

    function(add_untrusted_executable target)
        set(optionArgs USE_PREFIX)
        set(multiValueArgs SRCS EDL EDL_SEARCH_PATHS EDL_DEPENDS)
        cmake_parse_arguments("SGX" "${optionArgs}" "" "${multiValueArgs}" ${ARGN})
        if("${SGX_EDL}" STREQUAL "")
            message(FATAL_ERROR "SGX enclave edl file is not provided!")
        endif()
        if("${SGX_EDL_SEARCH_PATHS}" STREQUAL "")
            message(FATAL_ERROR "SGX enclave edl file search paths are not provided!")
        endif()

        set(EDL_U_SRCS "")
        foreach(EDL ${SGX_EDL})
            get_filename_component(EDL_NAME ${EDL} NAME_WE)
            get_filename_component(EDL_ABSPATH ${EDL} ABSOLUTE)
            set(EDL_U_C "${CMAKE_CURRENT_BINARY_DIR}/${EDL_NAME}_u.c")
            set(EDL_U_H "${CMAKE_CURRENT_BINARY_DIR}/${EDL_NAME}_u.h")
            set(SEARCH_PATHS "")
            foreach(path ${SGX_EDL_SEARCH_PATHS})
                get_filename_component(ABSPATH ${path} ABSOLUTE)
                list(APPEND SEARCH_PATHS "${ABSPATH}")
            endforeach()
            list(APPEND SEARCH_PATHS "${SGX_PATH}/include")
            string(REPLACE ";" ":" SEARCH_PATHS "${SEARCH_PATHS}")
            if(${SGX_USE_PREFIX})
                set(USE_PREFIX "--use-prefix")
            endif()
            add_custom_command(OUTPUT ${EDL_U_C}
                               COMMAND ${SGX_EDGER8R} ${USE_PREFIX} --untrusted ${EDL_ABSPATH} --search-path ${SEARCH_PATHS}
                               DEPENDS ${EDL_ABSPATH} ${SGX_EDL_DEPENDS}
                               WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
                               VERBATIM)

            list(APPEND EDL_U_SRCS ${EDL_U_C})
            list(APPEND EDL_U_HDRS ${EDL_U_H})
        endforeach()

        add_executable(${target} ${SGX_SRCS} ${EDL_U_SRCS})
        set_target_properties(${target} PROPERTIES COMPILE_FLAGS ${APP_CXX_FLAGS})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
        target_link_libraries(${target} PRIVATE "${SGX_COMMON_CFLAGS} \
                                         -L${SGX_LIBRARY_PATH} \
                                         -l${SGX_URTS_LIB} \
                                         -l${SGX_USVC_LIB} \
                                         -lsgx_ukey_exchange \
                                         -lpthread")
        set_property(DIRECTORY APPEND PROPERTY ADDITIONAL_MAKE_CLEAN_FILES ${EDL_U_HDRS})
    endfunction()

    function(add_sgx_executable target)
        set(optionArgs USE_PREFIX)
        set(multiValueArgs SRCS)
        cmake_parse_arguments("SGX" "${optionArgs}" "" "${multiValueArgs}" ${ARGN})

        add_executable(${target} ${SGX_SRCS})
        set_target_properties(${target} PROPERTIES COMPILE_FLAGS ${APP_CXX_FLAGS})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
        target_link_libraries(${target} PRIVATE "${SGX_COMMON_CFLAGS} \
                                         -L${SGX_LIBRARY_PATH} \
                                         -l${SGX_URTS_LIB} \
                                         -l${SGX_USVC_LIB} \
                                         -lsgx_ukey_exchange \
                                         -lpthread")
    endfunction()

else(SGX_FOUND)
    message(WARNING "Intel SGX SDK not found!")
    if(SGX_FIND_REQUIRED)
        message(FATAL_ERROR "Could NOT find Intel SGX SDK!")
    endif()
endif(SGX_FOUND)
