#include "ypc/stbox/tsgx/channel/dh_session_responder.h"
#include <cstring>

namespace stbox {
stx_status
dh_session_responder_instance::session_request(sgx_dh_msg1_t *dh_msg1,
                                               uint32_t session_id) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (dh_msg1 == nullptr) {
    return stx_status::invalid_parameter_error;
  }
  sgx_dh_session_t sgx_dh_session = {};
  scope_guard _wipe([&sgx_dh_session]() {
    memset_s(&sgx_dh_session, sizeof(sgx_dh_session), 0,
             sizeof(sgx_dh_session));
  });

  sgx_status_t status =
      sgx_dh_init_session(SGX_DH_SESSION_RESPONDER, &sgx_dh_session);
  if (SGX_SUCCESS != status) {
    return static_cast<stx_status>(status);
  }

  status = sgx_dh_responder_gen_msg1(dh_msg1, &sgx_dh_session);
  if (SGX_SUCCESS != status) {
    return static_cast<stx_status>(status);
  }

  memcpy(&m_state.in_progress.dh_session, &sgx_dh_session,
         sizeof(sgx_dh_session_t));
  m_session_id = session_id;
  m_status = session_status::in_progress;
  return stx_status::success;
}

stx_status
dh_session_responder_instance::exchange_report(sgx_dh_msg2_t *dh_msg2,
                                               sgx_dh_msg3_t *dh_msg3) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (dh_msg2 == nullptr || dh_msg3 == nullptr) {
    return stx_status::invalid_parameter_error;
  }
  if (m_status != session_status::in_progress) {
    return stx_status::invalid_session;
  }

  sgx_key_128bit_t dh_aek = {};
  sgx_dh_session_enclave_identity_t initiator_identity = {};
  scope_guard _wipe_aek([&dh_aek]() {
    memset_s(&dh_aek, sizeof(dh_aek), 0, sizeof(dh_aek));
  });

  memset(dh_msg3, 0, sizeof(sgx_dh_msg3_t));
  dh_msg3->msg3_body.additional_prop_length = 0;

  sgx_status_t se_ret = sgx_dh_responder_proc_msg2(
      dh_msg2, dh_msg3, &m_state.in_progress.dh_session, &dh_aek,
      &initiator_identity);
  if (se_ret != SGX_SUCCESS) {
    memset_s(dh_msg3, sizeof(sgx_dh_msg3_t), 0, sizeof(sgx_dh_msg3_t));
    close_and_wipe_locked();
    return static_cast<stx_status>(se_ret);
  }
  if (!m_verify_peer_enclave_trust_set ||
      m_verify_peer_enclave_trust == nullptr ||
      m_verify_peer_enclave_trust(&initiator_identity) != stx_status::success) {
    memset_s(dh_msg3, sizeof(sgx_dh_msg3_t), 0, sizeof(sgx_dh_msg3_t));
    close_and_wipe_locked();
    return stx_status::invalid_session;
  }

  memset_s(&m_state, sizeof(m_state), 0, sizeof(m_state));
  memcpy(m_state.active.AEK, &dh_aek, sizeof(sgx_key_128bit_t));
  m_state.active.send_seq = 1;
  m_state.active.recv_seq = 1;
  memcpy(&m_peer_identity, &initiator_identity, sizeof(initiator_identity));
  m_status = session_status::active;
  return stx_status::success;
}

stx_status dh_session_responder_instance::end_session() {
  std::lock_guard<std::mutex> lock(m_mutex);
  close_and_wipe_locked();
  return stx_status::success;
}

stx_status dh_session_responder::session_request(sgx_dh_msg1_t *dh_msg1,
                                                 uint32_t *session_id) {
  if (session_id == nullptr || dh_msg1 == nullptr) {
    return stx_status::invalid_parameter_error;
  }

  send_request_func_t send_cb;
  verify_peer_func_t verify_cb;
  {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    send_cb = m_send_request_ocall;
    verify_cb = m_verify_peer_enclave_trust;
  }

  // Generate DH msg1 outside m_sessions_mutex so EC keygen does not stall
  // unrelated concurrent sessions.
  auto p = std::make_shared<dh_session_responder_instance>();
  p->set_send_request_func(send_cb);
  p->set_verify_peer(verify_cb);
  auto status = p->session_request(dh_msg1, 0);
  if (status != stx_status::success) {
    return status;
  }

  std::shared_ptr<dh_session_responder_instance> evicted;
  uint32_t sid = 0;
  {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    if (m_all_sessions.size() >= kMaxActiveSessions) {
      for (auto it = m_all_sessions.begin(); it != m_all_sessions.end();) {
        if (it->second->is_closed()) {
          it = m_all_sessions.erase(it);
        } else {
          ++it;
        }
      }
    }
    if (m_all_sessions.size() >= kMaxActiveSessions) {
      auto oldest_half_open = m_all_sessions.end();
      for (auto it = m_all_sessions.begin(); it != m_all_sessions.end(); ++it) {
        if (it->second->is_in_progress()) {
          if (oldest_half_open == m_all_sessions.end() ||
              it->second->order() < oldest_half_open->second->order()) {
            oldest_half_open = it;
          }
        }
      }
      if (oldest_half_open != m_all_sessions.end()) {
        evicted = std::move(oldest_half_open->second);
        m_all_sessions.erase(oldest_half_open);
      } else {
        memset_s(dh_msg1, sizeof(sgx_dh_msg1_t), 0, sizeof(sgx_dh_msg1_t));
        p->end_session();
        return stx_status::no_available_session_error;
      }
    }

    for (size_t attempts = 0; attempts <= kMaxActiveSessions + 1; ++attempts) {
      if (m_next_session_id == 0) {
        m_next_session_id = 1;
      }
      const uint32_t candidate = m_next_session_id++;
      if (m_all_sessions.find(candidate) == m_all_sessions.end()) {
        sid = candidate;
        break;
      }
    }
    if (sid == 0) {
      memset_s(dh_msg1, sizeof(sgx_dh_msg1_t), 0, sizeof(sgx_dh_msg1_t));
      p->end_session();
      return stx_status::no_available_session_error;
    }

    p->set_session_id(sid);
    p->set_order(m_next_order++);
    m_all_sessions.insert(std::make_pair(sid, p));
    *session_id = sid;
  }

  if (evicted) {
    evicted->end_session();
  }
  return stx_status::success;
}

stx_status dh_session_responder::exchange_report(sgx_dh_msg2_t *dh_msg2,
                                                 sgx_dh_msg3_t *dh_msg3,
                                                 uint32_t session_id) {
  if (dh_msg2 == nullptr || dh_msg3 == nullptr) {
    return stx_status::invalid_parameter_error;
  }
  std::shared_ptr<dh_session_responder_instance> sess;
  {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    auto it = m_all_sessions.find(session_id);
    if (it == m_all_sessions.end()) {
      return stx_status::invalid_session;
    }
    sess = it->second;
  }

  auto ret = sess->exchange_report(dh_msg2, dh_msg3);
  if (ret != stx_status::success) {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    auto it = m_all_sessions.find(session_id);
    if (it != m_all_sessions.end() && it->second == sess) {
      m_all_sessions.erase(it);
    }
  }
  return ret;
}

stx_status dh_session_responder::generate_response(
    secure_message_t *req_message, size_t req_message_size,
    const dh_session::handler_func_t &handler, size_t max_payload_size,
    secure_message_t *resp_message, size_t resp_message_size,
    uint32_t session_id) {
  std::shared_ptr<dh_session_responder_instance> sess;
  {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    auto it = m_all_sessions.find(session_id);
    if (it == m_all_sessions.end()) {
      return stx_status::invalid_session;
    }
    sess = it->second;
  }

  auto ret = sess->generate_response(req_message, req_message_size, handler,
                                     max_payload_size, resp_message,
                                     resp_message_size);
  if (sess->is_closed()) {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    auto it = m_all_sessions.find(session_id);
    if (it != m_all_sessions.end() && it->second == sess) {
      m_all_sessions.erase(it);
    }
  }
  return ret;
}

stx_status dh_session_responder::end_session(uint32_t session_id) {
  std::shared_ptr<dh_session_responder_instance> sess;
  {
    std::lock_guard<std::mutex> lock(m_sessions_mutex);
    auto it = m_all_sessions.find(session_id);
    if (it == m_all_sessions.end()) {
      return stx_status::invalid_session;
    }
    sess = it->second;
    m_all_sessions.erase(it);
  }
  return sess->end_session();
}
} // namespace stbox
