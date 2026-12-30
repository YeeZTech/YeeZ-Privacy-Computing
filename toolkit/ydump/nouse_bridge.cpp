#include "ypc/core/sgx/parser_sgx_module.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/channel/dh_cdef.h"
#include <cstring>
#include <sgx_dh.h>
#include <sgx_urts.h>

using stx_status = stbox::stx_status;

extern "C" {

uint32_t km_session_request_ocall(sgx_dh_msg1_t *dh_msg1, uint32_t *session_id);
uint32_t km_exchange_report_ocall(sgx_dh_msg2_t *dh_msg2,
                                  sgx_dh_msg3_t *dh_msg3, uint32_t session_id);
uint32_t km_send_request_ocall(uint32_t session_id,
                               secure_message_t *req_message,
                               size_t req_message_size, size_t max_payload_size,
                               secure_message_t *resp_message,
                               size_t resp_message_size);
uint32_t km_end_session_ocall(uint32_t session_id);

uint32_t next_data_batch(const uint8_t *data_hash, uint32_t hash_size,
                         uint8_t **data, uint32_t *len);
}

uint32_t km_session_request_ocall(sgx_dh_msg1_t *dh_msg1,
                                  uint32_t *session_id) {
  if (dh_msg1 != nullptr) {
    std::memset(dh_msg1, 0, sizeof(*dh_msg1));
  }
  if (session_id != nullptr) {
    *session_id = 0;
  }
  return stx_status::no_such_feature;
}
uint32_t km_exchange_report_ocall(sgx_dh_msg2_t *dh_msg2,
                                  sgx_dh_msg3_t *dh_msg3, uint32_t session_id) {
  (void)dh_msg2;
  (void)session_id;
  if (dh_msg3 != nullptr) {
    std::memset(dh_msg3, 0, sizeof(*dh_msg3));
  }
  return stx_status::no_such_feature;
}
uint32_t km_send_request_ocall(uint32_t session_id,
                               secure_message_t *req_message,
                               size_t req_message_size, size_t max_payload_size,
                               secure_message_t *resp_message,
                               size_t resp_message_size) {
  (void)session_id;
  (void)req_message;
  (void)req_message_size;
  (void)max_payload_size;
  if (resp_message != nullptr && resp_message_size > 0) {
    std::memset(resp_message, 0, resp_message_size);
  }
  return stx_status::no_such_feature;
}
uint32_t km_end_session_ocall(uint32_t session_id) {
  (void)session_id;
  return stx_status::no_such_feature;
}

uint32_t next_data_batch(const uint8_t *data_hash, uint32_t hash_size,
                         uint8_t **data, uint32_t *len) {
  (void)data_hash;
  (void)hash_size;
  if (data != nullptr) {
    *data = nullptr;
  }
  if (len != nullptr) {
    *len = 0;
  }
  return stx_status::no_such_feature;
}
