#pragma once
#include "ypc/common/limits.h"
#include "ypc/core_t/analyzer/analyzer_context.h"
#include "ypc/core_t/analyzer/var/enclave_hash_var.h"
#include "ypc/core_t/analyzer/var/keymgr_var.h"
#include "ypc/core_t/analyzer/var/request_key_var.h"
#include "ypc/core_t/ecommon/package.h"
#include "ypc/corecommon/package.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_status.h"
#include <cstring>
#include "ypc/stbox/tsgx/channel/dh_session_initiator.h"
#include "ypc/stbox/tsgx/ocall.h"

namespace ypc {
namespace internal {

template <typename Crypto>
class keymgr_interface : virtual public enclave_hash_var,
                         virtual public keymgr_var,
                         virtual public request_key_var<true>,
                         virtual public analyzer_context {
  typedef Crypto ecc;

public:
  virtual uint32_t
  request_private_key_for_public_key(const stbox::bytes &pubkey,
                                     stbox::bytes &private_key,
                                     stbox::bytes &dian_pkey) {
    stbox::bytes request_msg = ypc::make_bytes<stbox::bytes>::for_package<
        request_skey_from_pkey_pkg_t, nt<stbox::bytes>::pkey>(pubkey);

    if (keymgr_var::m_keymgr_session == nullptr) {
      LOG(ERROR) << "keymgr session is not initialized";
      return stbox::stx_status::invalid_session;
    }
    const size_t expected_resp_size =
        ecc::get_private_key_size() + ecc::get_public_key_size();
    stbox::bytes recv_bytes;
    stbox::bytes tmp_private_key;
    stbox::scope_guard _wipe_recv([&recv_bytes, &tmp_private_key]() {
      if (!recv_bytes.empty()) {
        memset_s(recv_bytes.data(), recv_bytes.size(), 0, recv_bytes.size());
      }
      if (!tmp_private_key.empty()) {
        memset_s(tmp_private_key.data(), tmp_private_key.size(), 0,
                 tmp_private_key.size());
      }
    });
    auto status = keymgr_var::m_keymgr_session->send_request_recv_response(
        (char *)request_msg.data(), request_msg.size(), expected_resp_size,
        recv_bytes);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for m_keymgr_session->send_request_recv_response: "
                 << stbox::status_string(status);
      return status;
    }
    if (recv_bytes.size() != expected_resp_size) {
      return stbox::stx_status::ecc_invalid_skey_size;
    }
    tmp_private_key =
        stbox::bytes(recv_bytes.data(), ecc::get_private_key_size());
    stbox::bytes tmp_dian_pkey(recv_bytes.data() + ecc::get_private_key_size(),
                               ecc::get_public_key_size());
    stbox::bytes check_pkey;
    status = (stbox::stx_status)ecc::generate_pkey_from_skey(tmp_private_key,
                                                             check_pkey);
    if (status) {
      LOG(ERROR) << "error for generate_ecc_pkey_from_skey: " << status;
      return status;
    }

    if (pubkey != check_pkey) {
      LOG(ERROR) << "check failed, invalid private key";
      return stbox::stx_status::kmgr_session_inconsistency_pkey_skey;
    }
    private_key = std::move(tmp_private_key);
    dian_pkey = std::move(tmp_dian_pkey);
    return status;
  }
};
} // namespace internal
} // namespace ypc
