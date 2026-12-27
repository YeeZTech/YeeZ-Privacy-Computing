#include "ypc/core_t/analyzer/internal/keymgr_session.h"
#include "ypc/common/access_policy.h"
#include "ypc/core_t/analyzer/yaenclave_t_interface.h"
#include "ypc/core_t/ecommon/signer_verify.h"

namespace ypc {
namespace internal {

#ifndef YPC_EXPECTED_KEYMGR_PROD_ID
#define YPC_EXPECTED_KEYMGR_PROD_ID 0
#endif
#ifndef YPC_MIN_KEYMGR_ISVSVN
#define YPC_MIN_KEYMGR_ISVSVN YPC_MIN_PEER_ISVSVN
#endif

stbox::stx_status km_verify_peer_enclave_trust(
    sgx_dh_session_enclave_identity_t *peer_enclave_identity) {
  if (peer_enclave_identity == nullptr) {
    LOG(ERROR) << "verify key manager enclave failed";
    return stbox::stx_status::invalid_parameter_error;
  }
  constexpr int32_t kExpectedProdId = YPC_EXPECTED_KEYMGR_PROD_ID;
  constexpr auto kMinIsvSvn = static_cast<uint16_t>(YPC_MIN_KEYMGR_ISVSVN);
#ifdef YPC_TRUSTED_KEYMGR_MRSIGNER
  using ntt = ypc::nt<stbox::bytes>;
  stbox::hex_bytes hex_signer(YPC_TRUSTED_KEYMGR_MRSIGNER);
  stbox::bytes trusted_signer = hex_signer.as<stbox::bytes>();
  if (trusted_signer.size() != sizeof(sgx_measurement_t)) {
    LOG(ERROR) << "invalid YPC_TRUSTED_KEYMGR_MRSIGNER length";
    return stbox::stx_status::enclave_trust_error;
  }
  auto policy = std::make_shared<ntt::access_list_package_t>();
  policy->set<ntt::access_list_type>(ypc::utc::access_policy_whitelist);
  ntt::access_item_t item;
  item.set<ntt::access_data_type>(ypc::utc::access_policy_signer);
  item.set<ntt::data>(trusted_signer);
  std::vector<ntt::access_item_t> list;
  list.push_back(item);
  policy->set<ntt::access_list>(list);
  if (!ypc::is_certified_signer(peer_enclave_identity, policy, kExpectedProdId,
                                kMinIsvSvn)) {
    LOG(ERROR) << "key manager enclave failed trusted MRSIGNER/ProdID/SVN verification";
    return stbox::stx_status::enclave_trust_error;
  }
#else
  if (!ypc::is_certified_signer(peer_enclave_identity, nullptr, kExpectedProdId,
                                kMinIsvSvn)) {
    LOG(ERROR) << "key manager enclave failed signer/ProdID/SVN verification";
    return stbox::stx_status::enclave_trust_error;
  }
#endif
  return stbox::stx_status::success;
}
uint32_t keymgr_session::init_keymgr_session() {
  if (keymgr_var::m_keymgr_session != nullptr) {
    return stbox::stx_status::success;
  }

  std::unique_ptr<stbox::dh_session_initiator> session(
      new stbox::dh_session_initiator(
          stbox::ocall_cast<uint32_t>(km_session_request_ocall),
          stbox::ocall_cast<uint32_t>(km_exchange_report_ocall),
          stbox::ocall_cast<uint32_t>(km_send_request_ocall),
          stbox::ocall_cast<uint32_t>(km_end_session_ocall)));
  session->set_verify_peer(km_verify_peer_enclave_trust);

  LOG(INFO) << "done init keymgr session";

  auto t = session->create_session();
  LOG(INFO) << "done create keymgr session";
  if (t != stbox::stx_status::success) {
    return t;
  }
  keymgr_var::m_keymgr_session = std::move(session);
  return stbox::stx_status::success;
}
uint32_t keymgr_session::close_keymgr_session() {
  if (keymgr_var::m_keymgr_session == nullptr) {
    return stbox::stx_status::success;
  }
  auto ret = keymgr_var::m_keymgr_session->close_session();
  keymgr_var::m_keymgr_session.reset();
  return ret;
}

} // namespace internal
} // namespace ypc
