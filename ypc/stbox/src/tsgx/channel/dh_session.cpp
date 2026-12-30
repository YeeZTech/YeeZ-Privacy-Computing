#include "ypc/stbox/tsgx/channel/dh_session.h"
#include <cstdint>
#include <cstring>
#include <limits>
#include <sgx_tcrypto.h>

namespace stbox {
namespace {
constexpr size_t kMaxDhPayloadSize = static_cast<size_t>(16) * 1024 * 1024;
constexpr uint8_t kDirC2S[4] = {'C', '2', 'S', 0x01};
constexpr uint8_t kDirS2C[4] = {'S', '2', 'C', 0x02};
constexpr size_t kDhIvSize = 12;
constexpr size_t kDhAadSize = 20;

static_assert(sizeof(sgx_aes_gcm_data_t::reserved) == kDhIvSize,
              "sgx_aes_gcm_data_t::reserved must be 12 bytes");

void build_dh_iv(uint8_t iv[kDhIvSize], const uint8_t dir[4], uint64_t seq) {
  memcpy(iv, dir, 4);
  memcpy(iv + 4, &seq, sizeof(seq));
}

void build_dh_aad(uint8_t aad[kDhAadSize], uint32_t session_id,
                  const uint8_t iv[kDhIvSize], uint32_t payload_size) {
  memcpy(aad, &session_id, sizeof(session_id));
  memcpy(aad + 4, iv, kDhIvSize);
  memcpy(aad + 16, &payload_size, sizeof(payload_size));
}
} // namespace

dh_session::dh_session()
    : m_state(), m_session_id(0), m_status(session_status::closed),
      m_send_request_ocall_set(false), m_verify_peer_enclave_trust_set(false),
      m_self_identity(), m_peer_identity() {}

dh_session::~dh_session() {
  std::lock_guard<std::mutex> lock(m_mutex);
  close_and_wipe_locked();
}

void dh_session::close_and_wipe_locked() {
  m_status = session_status::closed;
  memset_s(&m_state, sizeof(m_state), 0, sizeof(m_state));
}

stx_status dh_session::send_request_recv_response(const char *inp_buff,
                                                  size_t inp_buff_len,
                                                  size_t max_out_buff_size,
                                                  bytes &out_buff) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (!m_send_request_ocall_set || !m_verify_peer_enclave_trust_set) {
    return stx_status::invalid_parameter_error;
  }
  if (m_status != session_status::active) {
    return stx_status::invalid_session;
  }
  if ((inp_buff_len > 0 && inp_buff == nullptr) ||
      inp_buff_len > kMaxDhPayloadSize ||
      max_out_buff_size > kMaxDhPayloadSize) {
    return stx_status::invalid_parameter_error;
  }
  if (m_state.active.send_seq == std::numeric_limits<uint64_t>::max() ||
      m_state.active.recv_seq == std::numeric_limits<uint64_t>::max()) {
    close_and_wipe_locked();
    return stx_status::invalid_session;
  }

  secure_message_t *req_message = nullptr;
  secure_message_t *resp_message = nullptr;
  const size_t req_alloc_size = sizeof(secure_message_t) + inp_buff_len;
  const size_t resp_alloc_size = sizeof(secure_message_t) + max_out_buff_size;
  scope_guard _req([&req_message, req_alloc_size]() {
    if (req_message != nullptr) {
      memset_s(req_message, req_alloc_size, 0, req_alloc_size);
      free(req_message);
      req_message = nullptr;
    }
  });
  scope_guard _res([&resp_message, resp_alloc_size]() {
    if (resp_message != nullptr) {
      memset_s(resp_message, resp_alloc_size, 0, resp_alloc_size);
      free(resp_message);
      resp_message = nullptr;
    }
  });

  req_message = static_cast<secure_message_t *>(malloc(req_alloc_size));
  if (req_message == nullptr) {
    return stx_status::malloc_error;
  }
  memset(req_message, 0, req_alloc_size);

  resp_message = static_cast<secure_message_t *>(malloc(resp_alloc_size));
  if (resp_message == nullptr) {
    return stx_status::malloc_error;
  }
  memset(resp_message, 0, resp_alloc_size);

  const auto data2encrypt_length = static_cast<uint32_t>(inp_buff_len);
  const uint64_t req_seq = m_state.active.send_seq;
  m_state.active.send_seq++;

  req_message->session_id = m_session_id;
  req_message->message_aes_gcm_data.payload_size = data2encrypt_length;

  auto *req_iv =
      reinterpret_cast<uint8_t *>(req_message->message_aes_gcm_data.reserved);
  build_dh_iv(req_iv, kDirC2S, req_seq);
  uint8_t req_aad[kDhAadSize] = {0};
  build_dh_aad(req_aad, m_session_id, req_iv, data2encrypt_length);

  uint8_t dummy_byte = 0;
  const uint8_t *src_ptr =
      data2encrypt_length > 0 ? reinterpret_cast<const uint8_t *>(inp_buff)
                              : &dummy_byte;
  sgx_status_t status = sgx_rijndael128GCM_encrypt(
      &m_state.active.AEK, src_ptr, data2encrypt_length,
      reinterpret_cast<uint8_t *>(&(req_message->message_aes_gcm_data.payload)),
      req_iv, kDhIvSize, req_aad, sizeof(req_aad),
      &(req_message->message_aes_gcm_data.payload_tag));
  if (SGX_SUCCESS != status) {
    close_and_wipe_locked();
    return static_cast<stx_status>(status);
  }

  uint32_t retstatus = 0;
  try {
    retstatus = m_send_request_ocall(
        m_session_id, req_message, req_alloc_size, max_out_buff_size,
        resp_message, resp_alloc_size);
  } catch (...) {
    close_and_wipe_locked();
    throw;
  }
  if (static_cast<stx_status>(retstatus) != stx_status::success) {
    close_and_wipe_locked();
    return static_cast<stx_status>(retstatus);
  }

  if (resp_message->session_id != m_session_id) {
    close_and_wipe_locked();
    return stx_status::invalid_session;
  }
  const uint32_t decrypted_data_length =
      resp_message->message_aes_gcm_data.payload_size;
  if (decrypted_data_length > max_out_buff_size) {
    close_and_wipe_locked();
    return stx_status::out_buffer_length_error;
  }

  const auto *resp_iv = reinterpret_cast<const uint8_t *>(
      resp_message->message_aes_gcm_data.reserved);
  if (memcmp(resp_iv, kDirS2C, sizeof(kDirS2C)) != 0) {
    close_and_wipe_locked();
    return stx_status::invalid_parameter_error;
  }
  uint64_t resp_seq = 0;
  memcpy(&resp_seq, resp_iv + 4, sizeof(resp_seq));
  if (resp_seq != req_seq || resp_seq != m_state.active.recv_seq) {
    close_and_wipe_locked();
    return stx_status::invalid_parameter_error;
  }

  uint8_t resp_aad[kDhAadSize] = {0};
  build_dh_aad(resp_aad, m_session_id, resp_iv, decrypted_data_length);

  bytes decrypted(decrypted_data_length);
  uint8_t *dst_ptr = decrypted_data_length > 0 ? decrypted.data() : &dummy_byte;
  status = sgx_rijndael128GCM_decrypt(
      &m_state.active.AEK, resp_message->message_aes_gcm_data.payload,
      decrypted_data_length, dst_ptr, resp_iv, kDhIvSize, resp_aad,
      sizeof(resp_aad), &resp_message->message_aes_gcm_data.payload_tag);
  if (SGX_SUCCESS != status) {
    if (decrypted_data_length > 0 && decrypted.data() != nullptr) {
      memset_s(decrypted.data(), decrypted.size(), 0, decrypted.size());
    }
    close_and_wipe_locked();
    return static_cast<stx_status>(status);
  }

  m_state.active.recv_seq++;
  out_buff = std::move(decrypted);
  return stx_status::success;
}

stx_status dh_session::generate_response(secure_message_t *req_message,
                                         size_t req_message_size,
                                         const handler_func_t &handler,
                                         size_t max_payload_size,
                                         secure_message_t *resp_message,
                                         size_t resp_message_size) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (req_message == nullptr || resp_message == nullptr) {
    return stx_status::invalid_parameter_error;
  }
  if (req_message_size < sizeof(secure_message_t) ||
      resp_message_size < sizeof(secure_message_t)) {
    return stx_status::invalid_parameter_error;
  }
  if (m_status != session_status::active) {
    return stx_status::invalid_session;
  }
  if (m_state.active.send_seq == std::numeric_limits<uint64_t>::max() ||
      m_state.active.recv_seq == std::numeric_limits<uint64_t>::max()) {
    close_and_wipe_locked();
    return stx_status::invalid_session;
  }

  if (req_message->session_id != m_session_id) {
    close_and_wipe_locked();
    return stx_status::invalid_session;
  }

  const size_t expected_payload_size =
      req_message_size - sizeof(secure_message_t);
  const uint32_t decrypted_data_length =
      req_message->message_aes_gcm_data.payload_size;
  if (expected_payload_size != decrypted_data_length ||
      decrypted_data_length > kMaxDhPayloadSize) {
    close_and_wipe_locked();
    return stx_status::invalid_parameter_error;
  }

  const auto *req_iv = reinterpret_cast<const uint8_t *>(
      req_message->message_aes_gcm_data.reserved);
  if (memcmp(req_iv, kDirC2S, sizeof(kDirC2S)) != 0) {
    close_and_wipe_locked();
    return stx_status::invalid_parameter_error;
  }
  uint64_t req_seq = 0;
  memcpy(&req_seq, req_iv + 4, sizeof(req_seq));
  if (req_seq != m_state.active.recv_seq) {
    close_and_wipe_locked();
    return stx_status::invalid_parameter_error;
  }

  uint8_t req_aad[kDhAadSize] = {0};
  build_dh_aad(req_aad, m_session_id, req_iv, decrypted_data_length);

  uint8_t *decrypted_data = nullptr;
  const size_t dec_alloc_size =
      decrypted_data_length > 0 ? decrypted_data_length : 1;
  decrypted_data = static_cast<uint8_t *>(malloc(dec_alloc_size));
  if (decrypted_data == nullptr) {
    return stx_status::malloc_error;
  }
  scope_guard _dd([&decrypted_data, dec_alloc_size]() {
    if (decrypted_data != nullptr) {
      memset_s(decrypted_data, dec_alloc_size, 0, dec_alloc_size);
      free(decrypted_data);
      decrypted_data = nullptr;
    }
  });
  memset(decrypted_data, 0, dec_alloc_size);

  sgx_status_t status = sgx_rijndael128GCM_decrypt(
      &m_state.active.AEK, req_message->message_aes_gcm_data.payload,
      decrypted_data_length, decrypted_data, req_iv, kDhIvSize, req_aad,
      sizeof(req_aad), &req_message->message_aes_gcm_data.payload_tag);
  if (SGX_SUCCESS != status) {
    close_and_wipe_locked();
    return static_cast<stx_status>(status);
  }

  // Request verified and consumed; advance recv_seq before invoking handler.
  m_state.active.recv_seq++;

  bytes resp_str;
  try {
    resp_str = handler(decrypted_data, decrypted_data_length, this);
  } catch (...) {
    close_and_wipe_locked();
    throw;
  }
  scope_guard _wipe_resp([&resp_str]() {
    if (!resp_str.empty() && resp_str.data() != nullptr) {
      memset_s(resp_str.data(), resp_str.size(), 0, resp_str.size());
    }
  });

  const size_t resp_data_length = resp_str.size();
  if (resp_data_length > max_payload_size ||
      resp_data_length > kMaxDhPayloadSize) {
    close_and_wipe_locked();
    return stx_status::out_buffer_length_error;
  }
  const size_t resp_message_calc_size =
      sizeof(secure_message_t) + resp_data_length;
  if (resp_message_calc_size > resp_message_size) {
    close_and_wipe_locked();
    return stx_status::out_buffer_length_error;
  }

  auto *temp_resp_message =
      static_cast<secure_message_t *>(malloc(resp_message_calc_size));
  if (temp_resp_message == nullptr) {
    close_and_wipe_locked();
    return stx_status::malloc_error;
  }
  scope_guard _t([&temp_resp_message, resp_message_calc_size]() {
    if (temp_resp_message != nullptr) {
      memset_s(temp_resp_message, resp_message_calc_size, 0,
               resp_message_calc_size);
      free(temp_resp_message);
      temp_resp_message = nullptr;
    }
  });
  memset(temp_resp_message, 0, resp_message_calc_size);

  const auto data2encrypt_length = static_cast<uint32_t>(resp_data_length);
  const uint64_t resp_seq = m_state.active.send_seq;
  m_state.active.send_seq++;

  temp_resp_message->session_id = m_session_id;
  temp_resp_message->message_aes_gcm_data.payload_size = data2encrypt_length;

  auto *resp_iv = reinterpret_cast<uint8_t *>(
      temp_resp_message->message_aes_gcm_data.reserved);
  build_dh_iv(resp_iv, kDirS2C, resp_seq);
  uint8_t resp_aad[kDhAadSize] = {0};
  build_dh_aad(resp_aad, m_session_id, resp_iv, data2encrypt_length);

  uint8_t dummy_byte = 0;
  const uint8_t *resp_src =
      data2encrypt_length > 0 ? resp_str.data() : &dummy_byte;
  status = sgx_rijndael128GCM_encrypt(
      &m_state.active.AEK, resp_src, data2encrypt_length,
      reinterpret_cast<uint8_t *>(
          &(temp_resp_message->message_aes_gcm_data.payload)),
      resp_iv, kDhIvSize, resp_aad, sizeof(resp_aad),
      &(temp_resp_message->message_aes_gcm_data.payload_tag));
  if (SGX_SUCCESS != status) {
    close_and_wipe_locked();
    return static_cast<stx_status>(status);
  }

  memset(resp_message, 0, resp_message_calc_size);
  memcpy(resp_message, temp_resp_message, resp_message_calc_size);
  return stx_status::success;
}
} // namespace stbox
