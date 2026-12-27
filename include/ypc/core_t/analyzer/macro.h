#include "sgx_utils.h"
#include "ypc/core_t/analyzer/helper/ecall_impl_helper.h"
#include "ypc/stbox/exception.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/log.h"
#include "ypc/stbox/tsgx/util.h"
#include "ypc/version.h"
#include <exception>
#include <mutex>

#define YPC_ECALL_CATCH_STATUS(fn_name)                                        \
  catch (const stbox::st_error &e) {                                           \
    LOG(ERROR) << fn_name << " got st_error: " << e.what();                    \
    return static_cast<uint32_t>(e.status());                                  \
  }                                                                            \
  catch (const std::exception &e) {                                            \
    LOG(ERROR) << fn_name << " got exception: " << e.what();                   \
    return static_cast<uint32_t>(stbox::stx_status::error_unexpected);         \
  }                                                                            \
  catch (...) {                                                                \
    LOG(ERROR) << fn_name << " got unknown exception";                         \
    return static_cast<uint32_t>(stbox::stx_status::error_unexpected);         \
  }

#define COMMON_PARSER_IMPL(pw)                                                 \
  static std::mutex g_ypc_parser_ecall_mutex;                                  \
  uint32_t begin_parse_data_item() {                                           \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      stbox::bytes hash(get_enclave_hash_size());                              \
      uint32_t ret = get_enclave_hash(hash.data(), hash.size());               \
      if (ret != SGX_SUCCESS) {                                                \
        return ret;                                                            \
      }                                                                        \
      pw.set_enclave_hash(hash.data(), hash.size());                           \
      return pw.begin_parse_data_item();                                       \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("begin_parse_data_item")                            \
  }                                                                            \
  uint32_t end_parse_data_item() {                                             \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      return pw.end_parse_data_item();                                         \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("end_parse_data_item")                              \
  }                                                                            \
                                                                               \
  uint32_t get_enclave_hash_size() { return SGX_HASH_SIZE; }                   \
  uint32_t get_enclave_hash(uint8_t *hash, uint32_t hash_size) {               \
    try {                                                                      \
      auto enclave_hash = stbox::get_enclave_hash();                           \
      if (hash == nullptr || hash_size != enclave_hash.size()) {               \
        return static_cast<uint32_t>(                                          \
            stbox::stx_status::out_buffer_length_error);                       \
      }                                                                        \
      memcpy(hash, enclave_hash.data(), enclave_hash.size());                  \
      return SGX_SUCCESS;                                                      \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("get_enclave_hash")                                 \
  }                                                                            \
                                                                               \
  uint32_t get_analyze_result_size() {                                         \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      return pw.get_analyze_result_size();                                     \
    } catch (const std::exception &e) {                                        \
      LOG(ERROR) << "get_analyze_result_size got exception: " << e.what();     \
      return 0;                                                                \
    } catch (...) {                                                            \
      LOG(ERROR) << "get_analyze_result_size got unknown exception";           \
      return 0;                                                                \
    }                                                                          \
  }                                                                            \
  uint32_t get_analyze_result(uint8_t *res, uint32_t res_size) {               \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      return pw.get_analyze_result(res, res_size);                             \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("get_analyze_result")                               \
  }                                                                            \
  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {   \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      return call_init_data_source_helper<decltype(pw)>::call(                 \
          pw, data_source_info, len);                                          \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("init_data_source")                                 \
  }                                                                            \
  uint32_t init_model(const uint8_t *model, uint32_t len) {                    \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      return call_init_model_helper<decltype(pw)>::call(pw, model, len);       \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("init_model")                                       \
  }                                                                            \
  uint32_t get_parser_type() {                                                 \
    try {                                                                      \
      return pw.get_parser_type();                                             \
    } catch (...) {                                                            \
      return 0;                                                                \
    }                                                                          \
  }

#define YPC_PARSER_IMPL(...)                                                   \
  JOIN(YPC_PARSER_IMPL_, PP_NARG(__VA_ARGS__))(__VA_ARGS__)

#define YPC_PARSER_IMPL_1(pw)                                                  \
  COMMON_PARSER_IMPL(pw)                                                       \
  uint32_t parse_data_item(const uint8_t *input_param, uint32_t len) {         \
    try {                                                                      \
      std::lock_guard<std::mutex> lock(g_ypc_parser_ecall_mutex);              \
      return pw.parse_data_item(input_param, len);                             \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("parse_data_item")                                  \
  }
