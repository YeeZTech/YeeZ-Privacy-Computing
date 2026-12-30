#pragma once
#include "ypc/common/endian.h"
#include "ypc/common/signature_domain.h"
#include "ypc/core_t/analyzer/helper/parser_type_traits.h"
#include "ypc/core_t/analyzer/var/enclave_hash_var.h"
#include "ypc/core_t/analyzer/var/encrypted_param_var.h"
#include "ypc/core_t/analyzer/var/model_var.h"
#include "ypc/core_t/analyzer/var/request_key_var.h"
#include "ypc/core_t/analyzer/var/result_var.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_status.h"
#include <cstring>

namespace ypc {
namespace internal {
template <typename Crypto>
class offchain_file_result : virtual public request_key_var<true>,
                             virtual public enclave_hash_var,
                             virtual public result_var,
                             virtual public encrypted_param_var,
                             virtual public data_hash_var,
                             virtual public model_hash_var {
  typedef Crypto crypto;
  typedef request_key_var<true> request_key_var_t;
  using ntt = nt<stbox::bytes>;

public:
  uint32_t generate_result() {
    auto pkg =
        ypc::make_package<typename ntt::offchain_result_package_t>::from_bytes(
            result_var::m_result);
    // Wipe serialized plaintext key from result_var::m_result immediately.
    if (!result_var::m_result.empty() && result_var::m_result.data() != nullptr) {
      memset_s(result_var::m_result.data(), result_var::m_result.size(), 0,
               result_var::m_result.size());
    }
    result_var::m_result = stbox::bytes();

    auto file_result_hash = pkg.get<ntt::encrypted_result_hash>();
    m_tmp_pkey = pkg.get<ntt::pkey>();
    auto skey = pkg.get<ntt::result_encrypt_key>();
    stbox::scope_guard _wipe_skey([&skey]() {
      if (!skey.empty()) {
        memset_s(skey.data(), skey.size(), 0, skey.size());
      }
    });
    auto rs = pkg.get<ntt::encrypted_result>();
    stbox::scope_guard _wipe_rs([&rs]() {
      if (!rs.empty()) {
        memset_s(rs.data(), rs.size(), 0, rs.size());
      }
    });

    stbox::bytes derived_tmp_pkey;
    auto status = crypto::generate_pkey_from_skey(skey, derived_tmp_pkey);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error verifying tmp skey: " << status;
      return status;
    }
    if (derived_tmp_pkey != m_tmp_pkey) {
      LOG(ERROR) << "offchain_file_result tmp skey/pkey mismatch";
      return stbox::stx_status::kmgr_pkey_skey_mismatch;
    }

    status = crypto::encrypt_message_with_prefix(
        m_tmp_pkey, rs, utc::crypto_prefix_arbitrary, m_encrypted_result_str);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for encrypt_message: " << status;
      return status;
    }

    // Bind both the offchain file hash and the encrypted metadata payload.
    status = crypto::hash_256(file_result_hash + m_encrypted_result_str,
                              m_encrypted_result_hash);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for hash_256 offchain_file_result: " << status;
      return status;
    }

    stbox::bytes pkey_a;
    status = crypto::generate_pkey_from_skey(m_private_key, pkey_a);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for generate_pkey_from_skey: " << status;
      return status;
    }
    status = crypto::encrypt_message_with_prefix(
        pkey_a, skey, utc::crypto_prefix_arbitrary, m_encrypted_tmp_skey);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for encrypt_message: " << status;
      return status;
    }

    stbox::bytes cost_gas_str(sizeof(m_cost_gas));
    memcpy((uint8_t *)&cost_gas_str[0], (uint8_t *)&m_cost_gas,
           sizeof(m_cost_gas));
    ypc::utc::endian_swap(cost_gas_str);
#ifdef YPC_SIGNATURE_PROTOCOL_V2
    auto cost_msg = ypc::utc::domain_message<stbox::bytes>(
        ypc::utc::kDomainCostV2,
        {m_encrypted_param, m_data_hash, model_hash_var::m_model_hash,
         m_enclave_hash, cost_gas_str});
#else
    auto cost_msg =
        m_encrypted_param + m_data_hash + m_enclave_hash + cost_gas_str;
#endif
    status =
        crypto::sign_message(m_private_key, cost_msg, m_cost_signature_str);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for sign cost: " << status;
      return status;
    }

#ifdef YPC_SIGNATURE_PROTOCOL_V2
    auto msg = ypc::utc::domain_message<stbox::bytes>(
        ypc::utc::kDomainResultOffchainV2,
        {m_encrypted_tmp_skey, m_encrypted_result_hash, m_encrypted_param,
         m_data_hash, model_hash_var::m_model_hash, m_enclave_hash,
         cost_gas_str});
#else
    auto msg = m_encrypted_tmp_skey + m_encrypted_result_hash +
               m_encrypted_param + m_data_hash + cost_gas_str + m_enclave_hash;
#endif
    status = crypto::sign_message(m_private_key, msg, m_result_signature_str);
    if (status != stbox::stx_status::success) {
      return static_cast<uint32_t>(status);
    }

    auto out_pkg = get_result_pkg();
    ff::net::marshaler lm(ff::net::marshaler::length_retriver);
    out_pkg.arch(lm);
    m_result_bytes = stbox::bytes(lm.get_length());
    if (!m_result_bytes.empty()) {
      ff::net::marshaler ld(reinterpret_cast<char *>(m_result_bytes.data()),
                            m_result_bytes.size(),
                            ff::net::marshaler::serializer);
      out_pkg.arch(ld);
    }
    return stbox::stx_status::success;
  }

  nt<stbox::bytes>::offchain_result_package_t get_result_pkg() {
    typename ntt::offchain_result_package_t pkg;
    pkg.set<ntt::encrypted_result>(m_encrypted_result_str);
    pkg.set<ntt::encrypted_result_hash>(m_encrypted_result_hash);
    pkg.set<ntt::data_hash>(data_hash_var::m_data_hash);
    pkg.set<ntt::result_signature>(m_result_signature_str);
    pkg.set<ntt::cost_signature>(m_cost_signature_str);
    pkg.set<ntt::result_encrypt_key>(m_encrypted_tmp_skey);
    pkg.set<ntt::pkey>(m_tmp_pkey);
    return pkg;
  }

  uint32_t get_analyze_result(uint8_t *result, uint32_t size) {
    if (size != m_result_bytes.size()) {
      return stbox::stx_status::out_buffer_length_error;
    }
    if (size > 0 && result == nullptr) {
      return stbox::stx_status::invalid_parameter;
    }
    if (size > 0) {
      memcpy(result, m_result_bytes.data(), size);
    }
    return stbox::stx_status::success;
  }

  void reset_result() {
    result_var::reset_result_var();
    m_encrypted_tmp_skey = stbox::bytes();
    m_tmp_pkey = stbox::bytes();
    m_encrypted_result_str = stbox::bytes();
    m_encrypted_result_hash = stbox::bytes();
    m_cost_signature_str = stbox::bytes();
    m_result_signature_str = stbox::bytes();
    m_result_bytes = stbox::bytes();
  }

  uint32_t get_analyze_result_size() { return m_result_bytes.size(); }

protected:
  stbox::bytes m_encrypted_tmp_skey;
  stbox::bytes m_tmp_pkey;
  stbox::bytes m_encrypted_result_str;
  stbox::bytes m_encrypted_result_hash;
  stbox::bytes m_cost_signature_str;
  stbox::bytes m_result_signature_str;
  stbox::bytes m_result_bytes;
};
} // namespace internal
template <typename Crypto>
using offchain_file_result = internal::offchain_file_result<Crypto>;

template <typename Crypto>
struct result_type_traits<offchain_file_result<Crypto>> {
  constexpr static uint32_t value = ypc::utc::offchain_result_parser;
};
} // namespace ypc
