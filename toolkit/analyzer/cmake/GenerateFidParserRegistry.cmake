cmake_minimum_required(VERSION 3.15)

function(_fid_json_escape input output)
  string(REPLACE "\\" "\\\\" value "${input}")
  string(REPLACE "\"" "\\\"" value "${value}")
  set(${output} "${value}" PARENT_SCOPE)
endfunction()

find_program(FID_CHMOD_EXECUTABLE NAMES chmod)
if(NOT FID_CHMOD_EXECUTABLE)
  message(FATAL_ERROR "chmod is required to secure parser registry files")
endif()
function(_fid_set_registry_mode path mode)
  execute_process(COMMAND "${FID_CHMOD_EXECUTABLE}" "${mode}" "${path}"
                  RESULT_VARIABLE chmod_result)
  if(NOT chmod_result EQUAL 0)
    message(FATAL_ERROR "Cannot set parser registry permissions on ${path}")
  endif()
endfunction()

function(_fid_sign_registry_fragment target_file sign_key)
  find_program(FID_OPENSSL_EXECUTABLE NAMES openssl)
  if(NOT FID_OPENSSL_EXECUTABLE)
    message(FATAL_ERROR "openssl is required to sign parser registry fragments")
  endif()
  set(sig_temp "${target_file}.sig.tmp")
  execute_process(
    COMMAND "${FID_OPENSSL_EXECUTABLE}" pkey -in "${sign_key}" -text -noout
    OUTPUT_VARIABLE key_text
    ERROR_VARIABLE key_err
    RESULT_VARIABLE key_rc)
  if(NOT key_rc EQUAL 0)
    message(FATAL_ERROR "Failed to inspect signing key ${sign_key}: ${key_err}")
  endif()
  if(key_text MATCHES "ED25519|ED448")
    execute_process(
      COMMAND "${FID_OPENSSL_EXECUTABLE}" pkeyutl -help
      OUTPUT_VARIABLE pkeyutl_help
      ERROR_VARIABLE pkeyutl_help_err)
    if("${pkeyutl_help}${pkeyutl_help_err}" MATCHES "-rawin")
      execute_process(
        COMMAND "${FID_OPENSSL_EXECUTABLE}" pkeyutl -sign -rawin
          -inkey "${sign_key}" -in "${target_file}" -out "${sig_temp}"
        RESULT_VARIABLE sign_result
        ERROR_VARIABLE sign_error)
    else()
      find_program(FID_PYTHON3_EXECUTABLE NAMES python3)
      if(NOT FID_PYTHON3_EXECUTABLE)
        message(FATAL_ERROR "python3 is required to sign Ed25519/Ed448 fragments with OpenSSL < 3.0")
      endif()
      execute_process(
        COMMAND "${FID_PYTHON3_EXECUTABLE}" -c
          "import ctypes,ctypes.util,sys; lib=ctypes.CDLL(ctypes.util.find_library('crypto') or 'libcrypto.so.1.1'); lib.BIO_new_mem_buf.argtypes=[ctypes.c_void_p,ctypes.c_int]; lib.BIO_new_mem_buf.restype=ctypes.c_void_p; lib.BIO_free.argtypes=[ctypes.c_void_p]; lib.PEM_read_bio_PrivateKey.argtypes=[ctypes.c_void_p]*4; lib.PEM_read_bio_PrivateKey.restype=ctypes.c_void_p; lib.EVP_PKEY_free.argtypes=[ctypes.c_void_p]; lib.EVP_MD_CTX_new.restype=ctypes.c_void_p; lib.EVP_MD_CTX_free.argtypes=[ctypes.c_void_p]; lib.EVP_DigestSignInit.argtypes=[ctypes.c_void_p]*5; lib.EVP_DigestSignInit.restype=ctypes.c_int; lib.EVP_DigestSign.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.POINTER(ctypes.c_size_t),ctypes.c_void_p,ctypes.c_size_t]; lib.EVP_DigestSign.restype=ctypes.c_int; pem=open(sys.argv[1],'rb').read(); data=open(sys.argv[2],'rb').read(); bio=lib.BIO_new_mem_buf(pem,len(pem)); pkey=lib.PEM_read_bio_PrivateKey(bio,None,None,None); lib.BIO_free(bio); assert pkey; ctx=lib.EVP_MD_CTX_new(); assert lib.EVP_DigestSignInit(ctx,None,None,None,pkey)==1; n=ctypes.c_size_t(0); assert lib.EVP_DigestSign(ctx,None,ctypes.byref(n),data,len(data))==1; buf=ctypes.create_string_buffer(n.value); assert lib.EVP_DigestSign(ctx,buf,ctypes.byref(n),data,len(data))==1; open(sys.argv[3],'wb').write(buf.raw[:n.value]); lib.EVP_MD_CTX_free(ctx); lib.EVP_PKEY_free(pkey)"
          "${sign_key}" "${target_file}" "${sig_temp}"
        RESULT_VARIABLE sign_result
        ERROR_VARIABLE sign_error)
    endif()
  else()
    execute_process(
      COMMAND "${FID_OPENSSL_EXECUTABLE}" dgst -sha256
        -sign "${sign_key}" -out "${sig_temp}" "${target_file}"
      RESULT_VARIABLE sign_result
      ERROR_VARIABLE sign_error)
  endif()
  if(NOT sign_result EQUAL 0)
    file(REMOVE "${sig_temp}")
    message(FATAL_ERROR "Failed to sign ${target_file}: ${sign_error}")
  endif()
  file(RENAME "${sig_temp}" "${target_file}.sig")
  _fid_set_registry_mode("${target_file}.sig" 0644)
endfunction()

foreach(required FID_REGISTRY_KIND FID_REGISTRY_OUTPUT MODULE_ID
                 EDL_FINGERPRINT)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "GenerateFidParserRegistry: ${required} is required")
  endif()
endforeach()

get_filename_component(registry_directory "${FID_REGISTRY_OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${registry_directory}")
_fid_set_registry_mode("${registry_directory}" 0755)
set(registry_temp "${FID_REGISTRY_OUTPUT}.tmp")
file(REMOVE "${registry_temp}")
_fid_json_escape("${MODULE_ID}" module_id_json)
_fid_json_escape("${EDL_FINGERPRINT}" fingerprint_json)

if(FID_REGISTRY_KIND STREQUAL "MODULE")
  foreach(required PLUGIN_FILE RELATIVE_LIBRARY_PATH)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
      message(FATAL_ERROR "GenerateFidParserRegistry: ${required} is required")
    endif()
  endforeach()
  if(NOT EXISTS "${PLUGIN_FILE}")
    message(FATAL_ERROR "Parser plugin does not exist: ${PLUGIN_FILE}")
  endif()
  file(SHA256 "${PLUGIN_FILE}" plugin_sha256)
  _fid_json_escape("${RELATIVE_LIBRARY_PATH}" library_path_json)
  file(WRITE "${registry_temp}"
    "{\n"
    "  \"schema_version\": 1,\n"
    "  \"type\": \"parser_module\",\n"
    "  \"module_id\": \"${module_id_json}\",\n"
    "  \"abi_major\": 1,\n"
    "  \"abi_minor\": 0,\n"
    "  \"edl_fingerprint\": \"${fingerprint_json}\",\n"
    "  \"relative_library_path\": \"${library_path_json}\",\n"
    "  \"library_sha256\": \"${plugin_sha256}\"\n"
    "}\n")
  file(RENAME "${registry_temp}" "${FID_REGISTRY_OUTPUT}")
  _fid_set_registry_mode("${FID_REGISTRY_OUTPUT}" 0644)
  if(DEFINED FID_REGISTRY_SIGN_KEY AND NOT "${FID_REGISTRY_SIGN_KEY}" STREQUAL "")
    _fid_sign_registry_fragment("${FID_REGISTRY_OUTPUT}" "${FID_REGISTRY_SIGN_KEY}")
  endif()
elseif(FID_REGISTRY_KIND STREQUAL "ENCLAVE")
  foreach(required ENCLAVE_FILE SGX_SIGNER ENCLAVE_NAME)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
      message(FATAL_ERROR "GenerateFidParserRegistry: ${required} is required")
    endif()
  endforeach()
  if(NOT EXISTS "${ENCLAVE_FILE}")
    message(FATAL_ERROR "Signed enclave does not exist: ${ENCLAVE_FILE}")
  endif()
  if(NOT EXISTS "${SGX_SIGNER}")
    message(FATAL_ERROR "SGX signer does not exist: ${SGX_SIGNER}")
  endif()

  file(SHA256 "${ENCLAVE_FILE}" enclave_sha256)
  set(dump_file "${FID_REGISTRY_OUTPUT}.sgx-dump")
  set(css_file "${FID_REGISTRY_OUTPUT}.sgx-css")
  execute_process(
    COMMAND "${SGX_SIGNER}" dump -enclave "${ENCLAVE_FILE}"
            -dumpfile "${dump_file}" -cssfile "${css_file}"
    RESULT_VARIABLE dump_result
    OUTPUT_VARIABLE dump_stdout
    ERROR_VARIABLE dump_stderr)
  if(NOT dump_result EQUAL 0 OR NOT EXISTS "${dump_file}")
    file(REMOVE "${dump_file}" "${css_file}")
    message(FATAL_ERROR
      "Unable to extract MRENCLAVE from ${ENCLAVE_FILE}: ${dump_stderr}")
  endif()
  file(READ "${dump_file}" dump_text)
  string(FIND "${dump_text}"
    "metadata->enclave_css.body.enclave_hash.m:" marker_offset)
  if(marker_offset EQUAL -1)
    file(REMOVE "${dump_file}" "${css_file}")
    message(FATAL_ERROR "MRENCLAVE marker missing in sgx_sign dump")
  endif()
  string(SUBSTRING "${dump_text}" ${marker_offset} 512 hash_section)
  string(REGEX MATCHALL "0x[0-9a-fA-F][0-9a-fA-F]" hash_bytes
         "${hash_section}")
  list(LENGTH hash_bytes hash_byte_count)
  if(hash_byte_count LESS 32)
    file(REMOVE "${dump_file}" "${css_file}")
    message(FATAL_ERROR "Incomplete MRENCLAVE in sgx_sign dump")
  endif()
  set(mrenclave "")
  foreach(index RANGE 0 31)
    list(GET hash_bytes ${index} byte)
    string(SUBSTRING "${byte}" 2 2 byte)
    string(APPEND mrenclave "${byte}")
  endforeach()
  string(TOLOWER "${mrenclave}" mrenclave)
  # Extract MRSIGNER, ProdID, ISVSVN, and Debug bit from SIGSTRUCT CSS file
  find_program(FID_PYTHON3_EXECUTABLE NAMES python3)
  if(NOT FID_PYTHON3_EXECUTABLE)
    file(REMOVE "${dump_file}" "${css_file}")
    message(FATAL_ERROR "python3 is required to extract SGX SIGSTRUCT metadata")
  endif()
  if(NOT EXISTS "${css_file}")
    file(REMOVE "${dump_file}" "${css_file}")
    message(FATAL_ERROR "sgx_sign dump did not produce CSS file: ${css_file}")
  endif()
  execute_process(
    COMMAND "${FID_PYTHON3_EXECUTABLE}" -c
      "import hashlib, struct, sys; css = open(sys.argv[1], 'rb').read(); assert len(css) >= 1028; mrsigner = hashlib.sha256(css[128:512]).hexdigest(); body = css[900:1028]; flags = struct.unpack_from('<Q', body, 28)[0]; prod_id, svn = struct.unpack_from('<HH', body, 124); print(mrsigner, prod_id, svn, 'true' if (flags & 2) else 'false')"
      "${css_file}"
    OUTPUT_VARIABLE css_meta
    ERROR_VARIABLE css_err
    RESULT_VARIABLE css_rc
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  file(REMOVE "${dump_file}" "${css_file}")
  if(NOT css_rc EQUAL 0)
    message(FATAL_ERROR "Failed to parse SGX SIGSTRUCT metadata for ${ENCLAVE_FILE}: ${css_err}")
  endif()
  string(REPLACE " " ";" css_parts "${css_meta}")
  list(LENGTH css_parts css_part_count)
  if(NOT css_part_count EQUAL 4)
    message(FATAL_ERROR "Unexpected SGX SIGSTRUCT metadata output for ${ENCLAVE_FILE}: ${css_meta}")
  endif()
  list(GET css_parts 0 mrsigner)
  list(GET css_parts 1 isv_prod_id)
  list(GET css_parts 2 isv_svn)
  list(GET css_parts 3 enclave_debug)

  _fid_json_escape("${ENCLAVE_NAME}" enclave_name_json)
  set(extra_meta "")
  if(NOT "${mrsigner}" STREQUAL "")
    string(CONCAT extra_meta
      ",\n"
      "  \"mrsigner\": \"${mrsigner}\",\n"
      "  \"isv_prod_id\": ${isv_prod_id},\n"
      "  \"isv_svn\": ${isv_svn},\n"
      "  \"debug\": ${enclave_debug}")
  endif()
  file(WRITE "${registry_temp}"
    "{\n"
    "  \"schema_version\": 1,\n"
    "  \"type\": \"parser_enclave\",\n"
    "  \"module_id\": \"${module_id_json}\",\n"
    "  \"edl_fingerprint\": \"${fingerprint_json}\",\n"
    "  \"enclave_name\": \"${enclave_name_json}\",\n"
    "  \"signed_file_sha256\": \"${enclave_sha256}\",\n"
    "  \"mrenclave\": \"${mrenclave}\"${extra_meta}\n"
    "}\n")
  file(RENAME "${registry_temp}" "${FID_REGISTRY_OUTPUT}")
  _fid_set_registry_mode("${FID_REGISTRY_OUTPUT}" 0644)
  if(DEFINED FID_REGISTRY_SIGN_KEY AND NOT "${FID_REGISTRY_SIGN_KEY}" STREQUAL "")
    _fid_sign_registry_fragment("${FID_REGISTRY_OUTPUT}" "${FID_REGISTRY_SIGN_KEY}")
  endif()
else()
  message(FATAL_ERROR
    "GenerateFidParserRegistry: unsupported kind ${FID_REGISTRY_KIND}")
endif()
