#include "ypc/stbox/tsgx/channel/dh_session_initiator.h"
#include "ypc/stbox/tsgx/log.h"
#include <cstring>

namespace stbox {

dh_session_initiator::dh_session_initiator(
    const session_request_func_t &ocall_session_request,
    const exchange_report_func_t &ocall_exchange_report,
    const send_request_func_t &ocall_send_request,
    const end_session_func_t &ocall_end_session)
    : dh_session(), m_session_request_ocall(ocall_session_request),
      m_exchange_report_ocall(ocall_exchange_report),
      m_end_session_ocall(ocall_end_session) {
  set_send_request_func(ocall_send_request);
}

stx_status dh_session_initiator::create_session() {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (!m_verify_peer_enclave_trust_set ||
      m_verify_peer_enclave_trust == nullptr) {
    return stx_status::invalid_parameter_error;
  }
  if (m_status != session_status::closed) {
    return stx_status::invalid_session;
  }

  sgx_dh_msg1_t dh_msg1 = {};
  sgx_key_128bit_t dh_aek = {};
  sgx_dh_msg2_t dh_msg2 = {};
  sgx_dh_msg3_t dh_msg3 = {};
  uint32_t session_id = 0;
  uint32_t retstatus = 0;
  sgx_status_t status = SGX_SUCCESS;
  sgx_dh_session_t sgx_dh_session = {};
  sgx_dh_session_enclave_identity_t responder_identity = {};

  scope_guard _wipe([&dh_aek, &sgx_dh_session]() {
    memset_s(&dh_aek, sizeof(dh_aek), 0, sizeof(dh_aek));
    memset_s(&sgx_dh_session, sizeof(sgx_dh_session), 0,
             sizeof(sgx_dh_session));
  });

  bool cleanup_remote = false;
  scope_guard _end_remote([this, &cleanup_remote, &session_id]() {
    if (cleanup_remote) {
      try {
        (void)m_end_session_ocall(session_id);
      } catch (...) {
      }
    }
  });

  status = sgx_dh_init_session(SGX_DH_SESSION_INITIATOR, &sgx_dh_session);
  if (SGX_SUCCESS != status) {
    return static_cast<stx_status>(status);
  }

  retstatus = m_session_request_ocall(&dh_msg1, &session_id);
  if (static_cast<stx_status>(retstatus) != stx_status::success) {
    return static_cast<stx_status>(retstatus);
  }
  cleanup_remote = true;

  status = sgx_dh_initiator_proc_msg1(&dh_msg1, &dh_msg2, &sgx_dh_session);
  if (SGX_SUCCESS != status) {
    return static_cast<stx_status>(status);
  }

  retstatus = m_exchange_report_ocall(&dh_msg2, &dh_msg3, session_id);
  if (static_cast<stx_status>(retstatus) != stx_status::success) {
    return static_cast<stx_status>(retstatus);
  }

  // Reject variable-length additional_prop before proc_msg3 reads past dh_msg3
  if (dh_msg3.msg3_body.additional_prop_length != 0) {
    return stx_status::invalid_parameter_error;
  }

  status = sgx_dh_initiator_proc_msg3(&dh_msg3, &sgx_dh_session, &dh_aek,
                                      &responder_identity);
  if (SGX_SUCCESS != status) {
    return static_cast<stx_status>(status);
  }

  if (m_verify_peer_enclave_trust(&responder_identity) != stx_status::success) {
    return stx_status::invalid_session;
  }

  memset_s(&m_state, sizeof(m_state), 0, sizeof(m_state));
  memcpy(&m_peer_identity, &responder_identity, sizeof(responder_identity));
  memcpy(m_state.active.AEK, &dh_aek, sizeof(sgx_key_128bit_t));
  m_session_id = session_id;
  m_state.active.send_seq = 1;
  m_state.active.recv_seq = 1;
  m_status = session_status::active;
  cleanup_remote = false;
  return stx_status::success;
}

stx_status dh_session_initiator::close_session() {
  std::lock_guard<std::mutex> lock(m_mutex);
  const uint32_t sid = m_session_id;
  const bool had_session = (m_status != session_status::closed);
  close_and_wipe_locked();
  m_session_id = 0;
  if (!had_session) {
    return stx_status::success;
  }
  const uint32_t retstatus = m_end_session_ocall(sid);
  if (static_cast<stx_status>(retstatus) != stx_status::success) {
    return static_cast<stx_status>(retstatus);
  }
  return stx_status::success;
}
} // namespace stbox
