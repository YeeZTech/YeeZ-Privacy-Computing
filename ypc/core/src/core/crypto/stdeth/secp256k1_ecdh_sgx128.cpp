#include "ypc/corecommon/crypto/stdeth/secp256k1_ecdh_sgx128.h"
#include "openssl.h"
#include "ypc/common/endian.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/secp256k1/secp256k1.h"
#include "ypc/stbox/tsgx/secp256k1/secp256k1_ecdh.h"
#include <openssl/crypto.h>

#define AAD_MAC_TEXT_LEN 64
static char aad_mac_text[AAD_MAC_TEXT_LEN] = "tech.yeez.key.manager";

#define MAC_KEY_SIZE 16
static uint8_t cmac_key[MAC_KEY_SIZE] = "yeez.tech.stbox";
#define EC_DERIVATION_BUFFER_SIZE(label_length) ((label_length) + 4)

namespace ypc {
namespace crypto {
extern secp256k1_context *init_secp256k1_context();

static int ecdh_hash_function_sha256(unsigned char *output,
                                     const unsigned char *x,
                                     const unsigned char *y, void *data) {
  (void)data;
  uint8_t buf[33];
  unsigned char version = (y[31] & 0x01) | 0x02;
  buf[0] = version;
  memcpy(buf + 1, x, 32);
  int ret = ::ypc::openssl::sgx::sha256_msg(buf, 33, output);
  OPENSSL_cleanse(buf, sizeof(buf));
  return ret == 0 ? 1 : 0;
}

int derive_key(const uint8_t *shared_key, size_t shared_key_len,
               const char *label, uint32_t label_length,
               uint8_t *derived_128bit_key) {
  int se_ret = 0;
  ypc::bytes key_derive_key(16);

  se_ret = ::ypc::openssl::sgx::rijndael128_cmac_msg(
      cmac_key, shared_key, shared_key_len, key_derive_key.data());
  if (se_ret != 0) {
    OPENSSL_cleanse(key_derive_key.data(), key_derive_key.size());
    return se_ret;
  }

  uint32_t derivation_buffer_length = EC_DERIVATION_BUFFER_SIZE(label_length);
  ypc::bytes p_derivation_buffer(derivation_buffer_length);
  memset(p_derivation_buffer.data(), 0, p_derivation_buffer.size());
  /*counter = 0x01 */
  p_derivation_buffer[0] = 0x01;
  /*label*/
  memcpy(&p_derivation_buffer[1], label, label_length);
  /*output_key_len=0x0080*/
  p_derivation_buffer[p_derivation_buffer.size() - 3] = 0;
  const uint16_t out_bits = 0x0080;
  memcpy(&p_derivation_buffer[derivation_buffer_length - 2], &out_bits,
         sizeof(out_bits));

  se_ret = ::ypc::openssl::sgx::rijndael128_cmac_msg(
      key_derive_key.data(), p_derivation_buffer.data(),
      derivation_buffer_length, derived_128bit_key);
  OPENSSL_cleanse(key_derive_key.data(), key_derive_key.size());
  OPENSSL_cleanse(p_derivation_buffer.data(), p_derivation_buffer.size());
  if (se_ret != 0) {
    OPENSSL_cleanse(derived_128bit_key, 16);
    return se_ret;
  }
  return 0;
}

uint32_t secp256k1_ecdh_sgx128::ecdh_shared_key(
    const uint8_t *skey, uint32_t skey_size, const uint8_t *public_key,
    uint32_t pkey_size, uint8_t *shared_key, uint32_t shared_key_size) {
  if (skey == nullptr || public_key == nullptr || shared_key == nullptr) {
    return stbox::stx_status::invalid_parameter;
  }
  if (shared_key_size != 16) {
    LOG(ERROR) << "invalid aes key size " << shared_key_size << ", expect 16";
    return stbox::stx_status::ecc_invalid_aes_key_size;
  }
  if (skey_size != 32) {
    LOG(ERROR) << "invalid skey size " << skey_size << ", expect 32";
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  if (pkey_size != 64) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect 64";
    return stbox::stx_status::ecc_invalid_pkey_size;
  }


  auto *ctx = init_secp256k1_context();
  if (ctx == nullptr) {
    LOG(ERROR) << "secp256k1 context is null";
    return stbox::stx_status::ecc_invalid_ctx_or_skey;
  }
  uint8_t uncompressed[65] = {0};
  uncompressed[0] = SECP256K1_TAG_PUBKEY_UNCOMPRESSED;
  memcpy(uncompressed + 1, public_key, sizeof(secp256k1_pubkey));
  secp256k1_pubkey lpkey = {};
  if (secp256k1_ec_pubkey_parse(ctx, &lpkey, uncompressed,
                                sizeof(uncompressed)) != 1) {
    LOG(ERROR) << "invalid secp256k1 peer public key";
    return stbox::stx_status::ecc_secp256k1_ecdh_error;
  }
  bytes ec256_dh_shared_key(32);
  auto se_ret = secp256k1_ecdh(ctx, ec256_dh_shared_key.data(), &lpkey, skey,
                               ecdh_hash_function_sha256, NULL);

  if (0 == se_ret) {
    OPENSSL_cleanse(ec256_dh_shared_key.data(), ec256_dh_shared_key.size());
    LOG(ERROR) << "secp256k1_ecdh failed";
    return stbox::stx_status::ecc_secp256k1_ecdh_error;
  }
  uint32_t aad_mac_len = strlen(aad_mac_text);
  se_ret = derive_key(ec256_dh_shared_key.data(), ec256_dh_shared_key.size(),
                      aad_mac_text, aad_mac_len, shared_key);
  OPENSSL_cleanse(ec256_dh_shared_key.data(), ec256_dh_shared_key.size());
  return se_ret;
}
}
} // namespace ypc
