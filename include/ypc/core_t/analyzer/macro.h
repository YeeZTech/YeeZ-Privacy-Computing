#pragma once
#include "sgx_utils.h"
#include "ypc/core_t/analyzer/eparser_t_interface.h"
#include "ypc/core_t/analyzer/helper/ecall_impl_helper.h"
#include "ypc/stbox/exception.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/log.h"
#include "ypc/stbox/tsgx/util.h"
#include "ypc/version.h"
#include <cstring>
#include <exception>
#include <mutex>
#include <type_traits>

#define YPC_ECALL_SAFE_LOG_ERROR(expr)                                         \
  do {                                                                         \
    try {                                                                      \
      LOG(ERROR) << expr;                                                      \
    } catch (...) {                                                            \
    }                                                                          \
  } while (0)

#define YPC_ECALL_CATCH_STATUS(fn_name)                                        \
  catch (const stbox::st_error &e) {                                           \
    const uint32_t st = static_cast<uint32_t>(e.status());                     \
    YPC_ECALL_SAFE_LOG_ERROR(fn_name << " got st_error: " << e.what());        \
    return st;                                                                 \
  }                                                                            \
  catch (const std::exception &e) {                                            \
    YPC_ECALL_SAFE_LOG_ERROR(fn_name << " got exception: " << e.what());       \
    return static_cast<uint32_t>(stbox::stx_status::error_unexpected);         \
  }                                                                            \
  catch (...) {                                                                \
    YPC_ECALL_SAFE_LOG_ERROR(fn_name << " got unknown exception");             \
    return static_cast<uint32_t>(stbox::stx_status::error_unexpected);         \
  }

#define YPC_PARSER_TRY_LOCK_OR_RETURN(ret_val)                                 \
  std::unique_lock<std::mutex> lock(g_ypc_parser_ecall_mutex,                  \
                                    std::try_to_lock);                         \
  if (!lock.owns_lock()) {                                                     \
    return (ret_val);                                                          \
  }

#define COMMON_PARSER_IMPL(pw)                                                 \
  static std::mutex g_ypc_parser_ecall_mutex;                                  \
  uint32_t begin_parse_data_item() {                                           \
    try {                                                                      \
      YPC_PARSER_TRY_LOCK_OR_RETURN(static_cast<uint32_t>(                     \
          stbox::stx_status::invalid_request_type_error));                     \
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
      YPC_PARSER_TRY_LOCK_OR_RETURN(static_cast<uint32_t>(                     \
          stbox::stx_status::invalid_request_type_error));                     \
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
      YPC_PARSER_TRY_LOCK_OR_RETURN(0U);                                       \
      return pw.get_analyze_result_size();                                     \
    } catch (const std::exception &e) {                                        \
      YPC_ECALL_SAFE_LOG_ERROR("get_analyze_result_size got exception: "       \
                               << e.what());                                   \
      return 0;                                                                \
    } catch (...) {                                                            \
      YPC_ECALL_SAFE_LOG_ERROR(                                                \
          "get_analyze_result_size got unknown exception");                    \
      return 0;                                                                \
    }                                                                          \
  }                                                                            \
  uint32_t get_analyze_result(uint8_t *res, uint32_t res_size) {               \
    try {                                                                      \
      YPC_PARSER_TRY_LOCK_OR_RETURN(static_cast<uint32_t>(                     \
          stbox::stx_status::invalid_request_type_error));                     \
      return pw.get_analyze_result(res, res_size);                             \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("get_analyze_result")                               \
  }                                                                            \
  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {   \
    try {                                                                      \
      YPC_PARSER_TRY_LOCK_OR_RETURN(static_cast<uint32_t>(                     \
          stbox::stx_status::invalid_request_type_error));                     \
      using pw_t = typename std::remove_reference<decltype(pw)>::type;         \
      return call_init_data_source_helper<pw_t>::call(pw, data_source_info,    \
                                                      len);                    \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("init_data_source")                                 \
  }                                                                            \
  uint32_t init_model(const uint8_t *model, uint32_t len) {                    \
    try {                                                                      \
      YPC_PARSER_TRY_LOCK_OR_RETURN(static_cast<uint32_t>(                     \
          stbox::stx_status::invalid_request_type_error));                     \
      using pw_t = typename std::remove_reference<decltype(pw)>::type;         \
      return call_init_model_helper<pw_t>::call(pw, model, len);               \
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
      YPC_PARSER_TRY_LOCK_OR_RETURN(static_cast<uint32_t>(                     \
          stbox::stx_status::invalid_request_type_error));                     \
      return pw.parse_data_item(input_param, len);                             \
    }                                                                          \
    YPC_ECALL_CATCH_STATUS("parse_data_item")                                  \
  }
