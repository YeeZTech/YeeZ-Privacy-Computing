#pragma once
#include "ypc/common/endian.h"
#include "ypc/common/signature_domain.h"
#include "ypc/core_t/analyzer/helper/parser_type_traits.h"
#include "ypc/core_t/analyzer/var/enclave_hash_var.h"
#include "ypc/core_t/analyzer/var/encrypted_param_var.h"
#include "ypc/core_t/analyzer/var/internal_key_var.h"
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
class offchain_result : virtual public request_key_var<true>,
                        virtual public enclave_hash_var,
                        virtual public result_var,
                        virtual public encrypted_param_var,
                        virtual public data_hash_var,
                        virtual public model_hash_var,
                        virtual public internal_key_var<Crypto> {
  typedef Crypto crypto;
  typedef request_key_var<true> request_key_var_t;
  typedef internal_key_var<Crypto> internal_key_t;

public:
  uint32_t generate_result() {
    m_tmp_pkey = internal_key_t::get_internal_public_key();

    auto rs = result_var::m_result;
    auto status = crypto::encrypt_message_with_prefix(
        m_tmp_pkey, rs, utc::crypto_prefix_arbitrary, m_encrypted_result_str);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for encrypt_message: " << status;
      return status;
    }

    status = crypto::hash_256(m_encrypted_result_str, m_encrypted_result_hash);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for hash_256: " << status;
      return status;
    }

    stbox::bytes pkey_a;
    status = crypto::generate_pkey_from_skey(m_private_key, pkey_a);
    if (status != stbox::stx_status::success) {
      LOG(ERROR) << "error for generate_pkey_from_skey: " << status;
      return status;
    }
    m_encrypted_tmp_skey = internal_key_t::export_internal_key(pkey_a);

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

    auto pkg = get_result_pkg();
    ff::net::marshaler lm(ff::net::marshaler::length_retriver);
    pkg.arch(lm);
    m_result_bytes = stbox::bytes(lm.get_length());
    if (!m_result_bytes.empty()) {
      ff::net::marshaler ld(reinterpret_cast<char *>(m_result_bytes.data()),
                            m_result_bytes.size(),
                            ff::net::marshaler::serializer);
      pkg.arch(ld);
    }
    return stbox::stx_status::success;
  }

  nt<stbox::bytes>::offchain_result_package_t get_result_pkg() {
    using ntt = nt<stbox::bytes>;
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
using offchain_result = internal::offchain_result<Crypto>;

template <typename Crypto> struct result_type_traits<offchain_result<Crypto>> {
  constexpr static uint32_t value = ypc::utc::offchain_result_parser;
};
} // namespace ypc
