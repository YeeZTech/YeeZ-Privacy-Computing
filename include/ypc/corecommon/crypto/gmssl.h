#pragma once
#include "ypc/corecommon/crypto/gmssl/sm2_ecc.h"
#include "ypc/corecommon/crypto/gmssl/sm3_hash.h"
#include "ypc/corecommon/crypto/gmssl/sm4_aes.h"
#include "ypc/corecommon/crypto/crypto_pack.h"

namespace ypc {
namespace crypto {
namespace internal {
template <> struct sign_impl<sm3_hash, sm2_ecc> {
  typedef sm3_hash hash_t;
  typedef sm2_ecc ecc_t;

public:
  static uint32_t get_signature_size() { return ecc_t::get_signature_size(); }

  static uint32_t sign_message(const uint8_t *skey, uint32_t skey_size,
                               const uint8_t *data, uint32_t data_size,
                               uint8_t *sig, uint32_t sig_size) {
    return ecc_t::sign_message_with_id(skey, skey_size, data, data_size, sig,
                                       sig_size);
  }

  static uint32_t verify_signature(const uint8_t *data, uint32_t data_size,
                                   const uint8_t *sig, uint32_t sig_size,
                                   const uint8_t *public_key,
                                   uint32_t pkey_size) {
    return ecc_t::verify_signature_with_id(data, data_size, sig, sig_size,
                                           public_key, pkey_size);
  }

  template <typename BytesType>
  static uint32_t sign_message(const BytesType &skey, const BytesType &data,
                               BytesType &sig) {
    sig = BytesType(ecc_t::get_signature_size());
    return sign_message(skey.data(), skey.size(), data.data(), data.size(),
                        sig.data(), sig.size());
  }

  template <typename BytesType>
  static uint32_t verify_signature(const BytesType &data, const BytesType &sig,
                                   const BytesType &public_key) {
    return verify_signature(data.data(), data.size(), sig.data(), sig.size(),
                            public_key.data(), public_key.size());
  }
};
} // namespace internal

typedef crypto_pack<sm2_ecc, sm3_hash, sm4_aes, sm2_ecc>
    gmssl_sgx_crypto;
}
} // namespace ypc
