#pragma once
#include <cstdint>

namespace ypc {
namespace crypto {
struct sm2_ecc {
  inline static uint32_t get_private_key_size() { return 32; }
  inline static uint32_t get_public_key_size() { return 64; }

  static uint32_t gen_private_key(uint32_t skey_size, uint8_t *skey);

  static uint32_t generate_pkey_from_skey(const uint8_t *skey,
                                          uint32_t skey_size, uint8_t *pkey,
                                          uint32_t pkey_size);

  inline static uint32_t get_signature_size() { return 64; }

  static uint32_t sign_message(const uint8_t *skey, uint32_t skey_size,
                               const uint8_t *data, uint32_t data_size,
                               uint8_t *sig, uint32_t sig_size);

  static uint32_t verify_signature(const uint8_t *data, uint32_t data_size,
                                   const uint8_t *sig, uint32_t sig_size,
                                   const uint8_t *public_key,
                                   uint32_t pkey_size);

  static uint32_t sign_message_with_id(const uint8_t *skey, uint32_t skey_size,
                                       const uint8_t *data, uint32_t data_size,
                                       uint8_t *sig, uint32_t sig_size,
                                       const char *id = nullptr,
                                       uint32_t id_len = 0);

  static uint32_t verify_signature_with_id(const uint8_t *data,
                                           uint32_t data_size,
                                           const uint8_t *sig,
                                           uint32_t sig_size,
                                           const uint8_t *public_key,
                                           uint32_t pkey_size,
                                           const char *id = nullptr,
                                           uint32_t id_len = 0);

  inline static uint32_t get_ecdh_shared_key_size() { return 16; }
  static uint32_t ecdh_shared_key(const uint8_t *skey, uint32_t skey_size,
                                  const uint8_t *public_key, uint32_t pkey_size,
                                  uint8_t *shared_key,
                                  uint32_t shared_key_size);
};
} // namespace crypto
} // namespace ypc
