#include "ekeymgr_t.h" /* print_string */
#include "ypc/common/access_policy.h"
#include "ypc/common/crypto_prefix.h"
#include "ypc/common/signature_domain.h"
#include "ypc/core_t/ecommon/signer_verify.h"
#include "ypc/keymgr/default/enclave/common.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/exception.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_common.h"

#include "ypc/stbox/tsgx/channel/dh_session_responder.h"
#include "ypc/stbox/tsgx/crypto/seal_sgx.h"
#include "ypc/stbox/tsgx/crypto/seal.h"
#include "ypc/stbox/tsgx/log.h"
#include "ypc/stbox/tsgx/util.h"
#include "ypc/version.h"

#include <sgx_report.h>
#include <sgx_utils.h>

#include <stdarg.h>
#include <stdio.h> /* vsnprintf */
#include <stdlib.h>
#include <mutex>
#include <string.h>
#include <unordered_map>

#define SECP256K1_PRIVATE_KEY_SIZE 32
#define INITIALIZATION_VECTOR_SIZE 12
#define SGX_AES_GCM_128BIT_TAG_T_SIZE sizeof(sgx_aes_gcm_128bit_tag_t)

extern "C" {
#include "ypc/stbox/keccak/keccak.h"
}

using stx_status = stbox::stx_status;
using scope_guard = stbox::scope_guard;
using intel_sgx = stbox::crypto::intel_sgx;

constexpr size_t kMaxPrivateKeyEntries = 4096;

std::mutex g_dh_resp_mutex;
std::mutex g_policy_mutex;
std::mutex g_key_table_mutex;

std::shared_ptr<stbox::dh_session_responder> dh_resp_session(nullptr);
std::shared_ptr<ypc::nt<stbox::bytes>::access_list_package_t>
    access_control_policy;

uint64_t get_keymgr_version(){
  return YPC_KEYMGR_T_VERSION.data();
}

uint32_t set_access_control_policy(uint8_t *policy, uint32_t in_size) {
  if (policy == nullptr || in_size == 0) {
    return stbox::stx_status::invalid_parameter;
  }
  try {
    using ntt = ypc::nt<stbox::bytes>;
    auto parsed = std::make_shared<ntt::access_list_package_t>();
    *parsed = ypc::make_package<ntt::access_list_package_t>::from_bytes(
        policy, in_size);
    const auto tag = parsed->get<ntt::access_list_type>();
    if (tag != ypc::utc::access_policy_whitelist &&
        tag != ypc::utc::access_policy_blacklist) {
      LOG(ERROR) << "invalid access_list_type: " << tag;
      return stbox::stx_status::invalid_parameter;
    }
    constexpr size_t kMaxAccessPolicyItems = 1024;
    const auto &items = parsed->get<ntt::access_list>();
    if (items.size() > kMaxAccessPolicyItems) {
      LOG(ERROR) << "access_list exceeds maximum size: " << items.size();
      return stbox::stx_status::invalid_parameter;
    }
    for (const auto &item : items) {
      const auto dtype = item.get<ntt::access_data_type>();
      if (dtype != ypc::utc::access_policy_signer &&
          dtype != ypc::utc::access_policy_enclave) {
        LOG(ERROR) << "invalid access_data_type: " << static_cast<uint32_t>(dtype);
        return stbox::stx_status::invalid_parameter;
      }
      const auto &digest = item.get<ntt::data>();
      if (digest.size() != sizeof(sgx_measurement_t)) {
        LOG(ERROR) << "invalid access policy digest length: " << digest.size();
        return stbox::stx_status::invalid_parameter;
      }
    }
    {
      std::lock_guard<std::mutex> lock(g_policy_mutex);
      access_control_policy = parsed;
    }
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "st_error when set_access_control_policy: " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "error when make_package::from_bytes " << e.what();
    return stbox::stx_status::invalid_parameter;
  } catch (...) {
    LOG(ERROR) << "unknown error when set_access_control_policy";
    return stbox::stx_status::invalid_parameter;
  }
  return stbox::stx_status::success;
}

#ifndef YPC_EXPECTED_APPLET_PROD_ID
#define YPC_EXPECTED_APPLET_PROD_ID 2
#endif
#ifndef YPC_MIN_APPLET_ISVSVN
#define YPC_MIN_APPLET_ISVSVN YPC_MIN_PEER_ISVSVN
#endif

stbox::stx_status verify_peer_enclave_trust(
    sgx_dh_session_enclave_identity_t *peer_enclave_identity) {
  if (peer_enclave_identity == nullptr) {
    LOG(ERROR) << "(!peer_enclave_identity): invalid peer enclave identity";
    return stbox::stx_status::invalid_parameter_error;
  }

  std::shared_ptr<ypc::nt<stbox::bytes>::access_list_package_t> policy_snapshot;
  {
    std::lock_guard<std::mutex> lock(g_policy_mutex);
    policy_snapshot = access_control_policy;
  }
  std::shared_ptr<ypc::nt<stbox::bytes>::access_list_package_t> baseline_policy;
#ifdef YPC_TRUSTED_APPLET_MRSIGNER
  {
    using ntt_local = ypc::nt<stbox::bytes>;
    stbox::bytes trusted_signer;
    try {
      stbox::hex_bytes hex_signer(YPC_TRUSTED_APPLET_MRSIGNER);
      if (hex_signer.size() != 2 * sizeof(sgx_measurement_t)) {
        LOG(ERROR) << "invalid YPC_TRUSTED_APPLET_MRSIGNER hex length";
        return stbox::stx_status::enclave_trust_error;
      }
      trusted_signer = hex_signer.as<stbox::bytes>();
    } catch (...) {
      LOG(ERROR) << "invalid YPC_TRUSTED_APPLET_MRSIGNER hex";
      return stbox::stx_status::enclave_trust_error;
    }
    if (trusted_signer.size() != sizeof(sgx_measurement_t)) {
      LOG(ERROR) << "invalid YPC_TRUSTED_APPLET_MRSIGNER length";
      return stbox::stx_status::enclave_trust_error;
    }
    baseline_policy = std::make_shared<ntt_local::access_list_package_t>();
    baseline_policy->set<ntt_local::access_list_type>(
        ypc::utc::access_policy_whitelist);
    ntt_local::access_item_t item;
    item.set<ntt_local::access_data_type>(ypc::utc::access_policy_signer);
    item.set<ntt_local::data>(trusted_signer);
    std::vector<ntt_local::access_item_t> list;
    list.push_back(item);
    baseline_policy->set<ntt_local::access_list>(list);
  }
#endif
  constexpr int32_t kExpectedProdId = YPC_EXPECTED_APPLET_PROD_ID;
  constexpr auto kMinIsvSvn = static_cast<uint16_t>(YPC_MIN_APPLET_ISVSVN);
  // Always enforce the compiled-in MRSIGNER (or self_signer) baseline first;
  // host-supplied access_control_policy can only tighten (intersect) it.
  if (!ypc::is_certified_signer(peer_enclave_identity, baseline_policy,
                                kExpectedProdId, kMinIsvSvn)) {
    return stbox::stx_status::enclave_trust_error;
  }
  if (policy_snapshot &&
      !ypc::is_certified_signer(peer_enclave_identity, policy_snapshot,
                                kExpectedProdId, kMinIsvSvn)) {
    return stbox::stx_status::enclave_trust_error;
  }
  return stbox::stx_status::success;
}

std::shared_ptr<stbox::dh_session_responder> get_dh_resp_session() {
  std::lock_guard<std::mutex> lock(g_dh_resp_mutex);
  if (dh_resp_session == nullptr) {
    dh_resp_session = std::make_shared<stbox::dh_session_responder>();
    dh_resp_session->set_verify_peer(verify_peer_enclave_trust);
  }
  return dh_resp_session;
}

uint32_t msession_request(sgx_dh_msg1_t *dh_msg1, uint32_t *session_id) {
  try {
    return static_cast<uint32_t>(
        get_dh_resp_session()->session_request(dh_msg1, session_id));
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "session_request get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "session_request get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "session_request get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}
uint32_t mexchange_report(sgx_dh_msg2_t *dh_msg2, sgx_dh_msg3_t *dh_msg3,
                          uint32_t session_id) {
  try {
    return static_cast<uint32_t>(
        get_dh_resp_session()->exchange_report(dh_msg2, dh_msg3, session_id));
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "exchange_report get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "exchange_report get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "exchange_report get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}

uint32_t load_key_pair_if_not_exist(uint8_t *pkey_ptr, uint32_t pkey_size,
                                    uint8_t *skey_ptr, uint32_t *skey_size) {
  *skey_size = ecc::get_private_key_size();
  if (!skey_ptr) {
    return SGX_SUCCESS;
  }

#ifndef YPC_SEAL_AAD
#define YPC_SEAL_AAD "tech.yeez.key.manager"
#endif
  uint32_t sealed_size = stbox::crypto::raw_device_sealer<
      stbox::crypto::intel_sgx>::get_sealed_data_size_with_aad(*skey_size,
                                                               YPC_SEAL_AAD);
  stbox::bytes sealed_key(sealed_size);

  std::string key_path(KEY_PATH);
  uint32_t ret = stbox::ocall_cast<uint32_t>(ocall_load_key_pair)(
      key_path.c_str(), key_path.size(), pkey_ptr, pkey_size, sealed_key.data(),
      sealed_size);
  if (ret != 0) {
    LOG(ERROR) << "failed to load key pair: " << stbox::status_string(ret);
    return ret;
  }

  ret = stbox::crypto::raw_device_sealer<stbox::crypto::intel_sgx>::
      unseal_data_with_aad(sealed_key.data(), sealed_key.size(), skey_ptr,
                           *skey_size, YPC_SEAL_AAD);
  if (ret) {
    LOG(ERROR) << "unseal_data got: " << stbox::status_string(ret);
  }
  return ret;
}

uint32_t load_and_check_key_pair(const uint8_t *pkey, uint32_t pkey_size,
                                 stbox::bytes &skey) {
  if (pkey == nullptr || pkey_size != ecc::get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << ecc::get_public_key_size();
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  uint32_t skey_size;
  auto se_ret = (sgx_status_t)load_key_pair_if_not_exist(
      (uint8_t *)pkey, pkey_size, nullptr, &skey_size);
  if (se_ret) {
    return se_ret;
  }
  skey = stbox::bytes(skey_size);

  se_ret = (sgx_status_t)load_key_pair_if_not_exist((uint8_t *)pkey, pkey_size,
                                                    skey.data(), &skey_size);
  if (se_ret) {
    LOG(ERROR) << "load_key_pair_if_not_exist got: "
               << stbox::status_string(se_ret);
    return se_ret;
  }

  stbox::bytes expect_pkey;
  auto ret = ecc::generate_pkey_from_skey(skey, expect_pkey);
  if (ret != 0) {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
    skey = stbox::bytes();
    LOG(ERROR) << "generate_pkey_from_skey failed, exit code: " << ret;
    return ret;
  }
  if (expect_pkey.size() != pkey_size ||
      memcmp(expect_pkey.data(), pkey, expect_pkey.size()) != 0) {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
    skey = stbox::bytes();
    return stbox::stx_status::kmgr_pkey_skey_mismatch;
  }
  return stbox::stx_status::success;
}
typedef ::ypc::nt<stbox::bytes> ntt;
define_nt(shu_skey_nt, stbox::bytes);
define_nt(dian_pkey_nt, stbox::bytes);

typedef ff::util::ntobject<dian_pkey_nt, shu_skey_nt> private_key_info_t;
std::unordered_map<stbox::bytes, private_key_info_t>
    private_key_table; //<public_key+enclave_hash, private_key>

uint32_t forward_private_key(const uint8_t *encrypted_private_key,
                             uint32_t cipher_size, const uint8_t *epublic_key,
                             uint32_t epkey_size, const uint8_t *ehash,
                             uint32_t ehash_size, const uint8_t *sig,
                             uint32_t sig_size) {
  try {
  if (encrypted_private_key == nullptr || epublic_key == nullptr ||
      ehash == nullptr || sig == nullptr || cipher_size == 0 ||
      epkey_size == 0 || ehash_size != sizeof(sgx_measurement_t) ||
      sig_size == 0) {
    return stbox::stx_status::invalid_parameter;
  }
  uint32_t se_ret = SGX_SUCCESS;

  stbox::bytes skey;
  stbox::bytes forward_skey;
  stbox::scope_guard _wipe_keys([&skey, &forward_skey]() {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
    if (!forward_skey.empty()) {
      memset_s(forward_skey.data(), forward_skey.size(), 0, forward_skey.size());
    }
  });

  se_ret = load_and_check_key_pair(epublic_key, epkey_size, skey);
  if (se_ret) {
    return se_ret;
  }

  if (cipher_size !=
      ecc::get_encrypt_message_size_with_prefix(ecc::get_private_key_size())) {
    LOG(ERROR) << "invalid encrypted_private_key cipher_size: " << cipher_size;
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  uint32_t decrypted_size =
      ecc::get_decrypt_message_size_with_prefix(cipher_size);
  if (decrypted_size != ecc::get_private_key_size()) {
    LOG(ERROR) << "invalid decrypted private key size: " << decrypted_size;
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  forward_skey = stbox::bytes(decrypted_size);
  se_ret = (sgx_status_t)ecc::decrypt_message_with_prefix(
      skey.data(), skey.size(), encrypted_private_key, cipher_size,
      forward_skey.data(), decrypted_size, ::ypc::utc::crypto_prefix_forward);
  if (se_ret) {
    LOG(ERROR) << "decrypt_message_with_prefix forward returns "
               << stbox::status_string(se_ret);
    return se_ret;
  }

  stbox::bytes forward_pub_key;
  se_ret = ecc::generate_pkey_from_skey(forward_skey, forward_pub_key);
  if (se_ret) {
    LOG(ERROR) << "generate_pkey_from_skey returns "
               << stbox::status_string(se_ret);
    return se_ret;
  }

#ifdef YPC_SIGNATURE_PROTOCOL_V2
  stbox::bytes cipher_hash;
  se_ret = ecc::hash_256(stbox::bytes(encrypted_private_key, cipher_size),
                         cipher_hash);
  if (se_ret != 0) {
    LOG(ERROR) << "hash_256 for forward ciphertext failed: "
               << stbox::status_string(se_ret);
    return se_ret;
  }
  stbox::bytes all = ypc::utc::domain_message<stbox::bytes>(
      ypc::utc::kDomainForwardV2,
      {stbox::bytes(epublic_key, epkey_size), stbox::bytes(ehash, ehash_size),
       cipher_hash});
#else
  stbox::bytes all =
      stbox::bytes(epublic_key, epkey_size) + stbox::bytes(ehash, ehash_size);
#endif

  se_ret = (sgx_status_t)ecc::verify_signature(all.data(), all.size(), sig,
                                               sig_size, forward_pub_key.data(),
                                               forward_pub_key.size());
  if (se_ret != 0) {
    LOG(ERROR) << "Invalid forward signature: " << stbox::status_string(se_ret);
    return se_ret;
  }

  const size_t msg_key_size = forward_pub_key.size() + ehash_size;
  stbox::bytes str_msg_key(msg_key_size);
  memcpy(str_msg_key.data(), forward_pub_key.data(), forward_pub_key.size());
  memcpy(str_msg_key.data() + forward_pub_key.size(), ehash, ehash_size);

  {
    std::lock_guard<std::mutex> lock(g_key_table_mutex);
    if (private_key_table.find(str_msg_key) != private_key_table.end()) {
      LOG(WARNING) << "key already exist";
      return se_ret;
    }
    if (private_key_table.size() >= kMaxPrivateKeyEntries) {
      LOG(ERROR) << "private_key_table reached capacity limit";
      return stbox::stx_status::error_out_of_memory;
    }
    private_key_info_t pki;
    pki.set<shu_skey_nt, dian_pkey_nt>(forward_skey,
                                       stbox::bytes(epublic_key, epkey_size));
    private_key_table.insert(std::make_pair(str_msg_key, pki));
  }
  LOG(INFO) << "forward private key succ!";

  return se_ret;
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "forward_private_key get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "forward_private_key get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "forward_private_key get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}

stbox::bytes handle_pkg(const uint8_t *data, size_t data_len,
                        stbox::dh_session *context) {

  sgx_package_handler pkg_handler;
  stbox::bytes ret;
  stbox::bytes any_enclave_hash;
  ecc::hash_256(stbox::bytes("any enclave"), any_enclave_hash);

  pkg_handler.add_to_handle_pkg<request_skey_from_pkey_pkg_t>(
      [context, &ret,
       &any_enclave_hash](std::shared_ptr<request_skey_from_pkey_pkg_t> f) {
        auto pkey = f->template get<ypc::nt<stbox::bytes>::pkey>();
        stbox::bytes str_msg_key(pkey.size() + sizeof(sgx_measurement_t));
        memcpy(&str_msg_key[0], pkey.data(), pkey.size());
        memcpy(&str_msg_key[pkey.size()], &context->peer_identity().mr_enclave,
               sizeof(sgx_measurement_t));

        {
          std::lock_guard<std::mutex> lock(g_key_table_mutex);
          auto iter = private_key_table.find(str_msg_key);
          if (iter != private_key_table.end()) {
            ret = iter->second.get<shu_skey_nt>() +
                  iter->second.get<dian_pkey_nt>();
            return;
          }
          LOG(INFO) << "Peer enclave not in key table, try to use enclave "
                    << any_enclave_hash;

          str_msg_key = pkey + any_enclave_hash;
          iter = private_key_table.find(str_msg_key);
          if (iter != private_key_table.end()) {
            ret = iter->second.get<shu_skey_nt>() +
                  iter->second.get<dian_pkey_nt>();
            return;
          }
        }
        LOG(INFO) << "try to find " << str_msg_key << " failed";
        LOG(ERROR)
            << "Request private key not exist in private key table! pubkey: "
            << pkey;
        throw std::runtime_error(
            "Request private key not exist in private key table!");
      });

  pkg_handler.handle_pkg(data, data_len);
  return ret;
}

uint32_t mgenerate_response(secure_message_t *req_message,
                            size_t req_message_size, size_t max_payload_size,
                            secure_message_t *resp_message,
                            size_t resp_message_size, uint32_t session_id) {
  try {
    return static_cast<uint32_t>(get_dh_resp_session()->generate_response(
        req_message, req_message_size, handle_pkg, max_payload_size,
        resp_message, resp_message_size, session_id));
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "generate_response get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "generate_response get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "generate_response get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}
uint32_t mend_session(uint32_t session_id) {
  try {
    return static_cast<uint32_t>(
        get_dh_resp_session()->end_session(session_id));
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "end_session get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "end_session get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "end_session get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}

uint32_t create_report_for_pkey(const sgx_target_info_t *p_qe3_target,
                                const uint8_t *pkey, uint32_t pkey_size,
                                sgx_report_t *p_report) {
  try {
    if (p_qe3_target == nullptr || pkey == nullptr || p_report == nullptr) {
      return SGX_ERROR_INVALID_PARAMETER;
    }
    stbox::bytes skey;
    stbox::scope_guard _wipe_skey([&skey]() {
      if (!skey.empty()) {
        memset_s(skey.data(), skey.size(), 0, skey.size());
      }
    });
    auto se_ret = load_and_check_key_pair(pkey, pkey_size, skey);
    if (se_ret != 0) {
      LOG(ERROR) << "load and check key pair error: " << se_ret;
      return se_ret;
    }

    sgx_report_data_t report_data = {0};
    // TODO we may add more info here, like version
    stbox::bytes hash;
    auto all = stbox::bytes(pkey, pkey_size) + stbox::get_enclave_hash();
    se_ret = ecc::hash_256(all, hash);
    if (se_ret != 0) {
      LOG(ERROR) << "hash_256 error: " << se_ret;
      return se_ret;
    }
    memcpy(report_data.d, hash.data(), hash.size());

    sgx_status_t sgx_error =
        sgx_create_report(p_qe3_target, &report_data, p_report);
    return sgx_error;
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "create_report_for_pkey get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "create_report_for_pkey get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "create_report_for_pkey get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}

uint32_t check_key_pair_valid(const uint8_t *sealed_private_key,
                              uint32_t sealed_size, const uint8_t *public_key,
                              uint32_t pkey_size) {
  try {
    if (sealed_private_key == nullptr || public_key == nullptr) {
      return stbox::stx_status::invalid_parameter;
    }
    if (pkey_size != ecc::get_public_key_size()) {
      return stbox::stx_status::ecc_invalid_pkey_size;
    }
    const uint32_t expected_sealed =
        stbox::crypto::raw_device_sealer<stbox::crypto::intel_sgx>::
            get_sealed_data_size_with_aad(ecc::get_private_key_size(),
                                          YPC_SEAL_AAD);
    if (sealed_size < expected_sealed) {
      return stbox::stx_status::invalid_parameter;
    }
    stbox::bytes skey(ecc::get_private_key_size());
    stbox::scope_guard _wipe_skey([&skey]() {
      if (!skey.empty()) {
        memset_s(skey.data(), skey.size(), 0, skey.size());
      }
    });
    uint32_t ret = stbox::crypto::raw_device_sealer<stbox::crypto::intel_sgx>::
        unseal_data_with_aad(sealed_private_key, sealed_size, skey.data(),
                             skey.size(), YPC_SEAL_AAD);
    if (ret != 0U) {
      return ret;
    }
    stbox::bytes derived_pkey;
    ret = ecc::generate_pkey_from_skey(skey, derived_pkey);
    if (ret != 0U) {
      return ret;
    }
    if (derived_pkey.size() != pkey_size ||
        memcmp(derived_pkey.data(), public_key, pkey_size) != 0) {
      return stbox::stx_status::kmgr_pkey_skey_mismatch;
    }
    const stbox::bytes probe("ypc-keymgr-self-check");
    stbox::bytes cipher;
    ret = ecc::encrypt_message_with_prefix(
        derived_pkey, probe, ::ypc::utc::crypto_prefix_arbitrary, cipher);
    if (ret != 0U) {
      return ret;
    }
    stbox::bytes decrypted;
    ret = ecc::decrypt_message_with_prefix(
        skey, cipher, decrypted, ::ypc::utc::crypto_prefix_arbitrary);
    if (ret != 0U) {
      return ret;
    }
    if (decrypted != probe) {
      return stbox::stx_status::error_unexpected;
    }
    return stbox::stx_status::success;
  } catch (const stbox::st_error &e) {
    LOG(ERROR) << "check_key_pair_valid get st_error " << e.what();
    return static_cast<uint32_t>(e.status());
  } catch (const std::exception &e) {
    LOG(ERROR) << "check_key_pair_valid get exception " << e.what();
    return static_cast<uint32_t>(stx_status::error_unexpected);
  } catch (...) {
    LOG(ERROR) << "check_key_pair_valid get unknown exception";
    return static_cast<uint32_t>(stx_status::error_unexpected);
  }
}
