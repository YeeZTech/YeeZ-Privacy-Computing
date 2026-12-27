#pragma once
#include "ypc/common/crypto_prefix.h"
#include "ypc/common/signature_domain.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/stx_status.h"
#include <cstring>

namespace ypc {
namespace internal {
template <typename Crypto>
class internal_key_var : virtual public analyzer_context {
  typedef Crypto ecc;

public:
  typedef nt<stbox::bytes> ntt;

  internal_key_var() { rotate_internal_key(); }

  ~internal_key_var() { reset_internal_key(); }

  void reset_internal_key() {
    if (!m_private_key.empty()) {
      memset_s(m_private_key.data(), m_private_key.size(), 0,
               m_private_key.size());
    }
    m_private_key = stbox::bytes();
    m_public_key = stbox::bytes();
  }

  void rotate_internal_key() {
    reset_internal_key();
    stbox::bytes next_skey;
    auto ret = ecc::gen_private_key(next_skey);
    if (ret != 0U) {
      LOG(ERROR) << "gen_private_key failed: " << stbox::status_string(ret);
      throw std::runtime_error("gen_private_key failed");
    }

    stbox::bytes next_pkey;
    ret = ecc::generate_pkey_from_skey(next_skey, next_pkey);
    if (ret != 0U) {
      if (!next_skey.empty()) {
        memset_s(next_skey.data(), next_skey.size(), 0, next_skey.size());
      }
      LOG(ERROR) << "generate_pkey_from_skey failed: "
                 << stbox::status_string(ret);
      throw std::runtime_error("generate_pkey_from_skey failed");
    }
    m_private_key = std::move(next_skey);
    m_public_key = std::move(next_pkey);
  }

  virtual const stbox::bytes &get_internal_public_key() const {
    return m_public_key;
  }
  virtual const stbox::bytes &get_internal_private_key() const {
    return m_private_key;
  }

  virtual ntt::shu_info_t
  forward_internal_key(const stbox::bytes &dian_pkey,
                       const stbox::bytes &target_enclave_hash) {
    stbox::bytes encrypted_skey;
    auto ret = ecc::encrypt_message_with_prefix(
        dian_pkey, m_private_key, utc::crypto_prefix_forward, encrypted_skey);
    if (ret != stbox::stx_status::success) {
      LOG(ERROR) << "error for encrypt_message: " << stbox::status_string(ret);
      throw std::runtime_error("error for encrypt_message");
    }

#ifdef YPC_SIGNATURE_PROTOCOL_V2
    stbox::bytes cipher_hash;
    ret = ecc::hash_256(encrypted_skey, cipher_hash);
    if (ret != 0U) {
      LOG(ERROR) << "hash_256 failed: " << stbox::status_string(ret);
      throw std::runtime_error("error for hash_256");
    }
    stbox::bytes to_sign_msg = ypc::utc::domain_message<stbox::bytes>(
        ypc::utc::kDomainForwardV2,
        {dian_pkey, target_enclave_hash, cipher_hash});
#else
    stbox::bytes to_sign_msg = dian_pkey + target_enclave_hash;
#endif
    stbox::bytes sig;
    ret = ecc::sign_message(m_private_key, to_sign_msg, sig);
    if (ret != 0U) {
      LOG(ERROR) << "sign_message failed: " << stbox::status_string(ret);
      throw std::runtime_error("error for sign_message");
    }
    ntt::shu_info_t shu;
    shu.set<ntt::pkey, ntt::encrypted_shu_skey, ntt::shu_forward_signature,
            ntt::enclave_hash>(m_public_key, encrypted_skey, sig,
                               target_enclave_hash);
    return shu;
  }

  virtual stbox::bytes export_internal_key(const stbox::bytes &shu_pkey) {
    stbox::bytes m_encrypted_skey;
    auto ret = ecc::encrypt_message_with_prefix(shu_pkey, m_private_key,
                                                utc::crypto_prefix_arbitrary,
                                                m_encrypted_skey);
    if (ret != stbox::stx_status::success) {
      LOG(ERROR) << "error for encrypt_message: " << stbox::status_string(ret);
      throw std::runtime_error("encrypt_message failed");
    }
    return m_encrypted_skey;
  }

protected:
  stbox::bytes m_private_key;
  stbox::bytes m_public_key;
};
} // namespace internal
} // namespace ypc
