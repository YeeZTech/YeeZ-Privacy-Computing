// Shared SM4-GCM implementation included by both host (core_gmssl) and
// enclave (core_t_gmssl) translation units. The including unit must define:
//   static uint32_t sm4_generate_iv(uint8_t *iv, uint32_t len);
#include <cstring>

namespace ypc {
namespace crypto {
namespace {
constexpr size_t kSm4AadMacTextLen = 64;
constexpr size_t kSm4AadMacPrefixPos = 24;
constexpr char kSm4AadMacText[kSm4AadMacTextLen] = "tech.yeez.key.manager";

inline void build_sm4_aad(uint32_t prefix, uint8_t (&mac_text)[kSm4AadMacTextLen]) {
  std::memcpy(mac_text, kSm4AadMacText, kSm4AadMacTextLen);
  mac_text[kSm4AadMacPrefixPos + 0] = static_cast<uint8_t>(prefix & 0xffu);
  mac_text[kSm4AadMacPrefixPos + 1] =
      static_cast<uint8_t>((prefix >> 8U) & 0xffu);
  mac_text[kSm4AadMacPrefixPos + 2] =
      static_cast<uint8_t>((prefix >> 16U) & 0xffu);
  mac_text[kSm4AadMacPrefixPos + 3] =
      static_cast<uint8_t>((prefix >> 24U) & 0xffu);
}
} // namespace

uint32_t sm4_aes::encrypt_with_prefix(const uint8_t *key, uint32_t key_size,
                                      const uint8_t *data, uint32_t data_size,
                                      uint32_t prefix, uint8_t *cipher,
                                      uint32_t cipher_size, uint8_t *out_mac) {
  if (key == nullptr || cipher == nullptr || out_mac == nullptr ||
      (data_size > 0 && data == nullptr)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (key_size != get_key_size()) {
    LOG(ERROR) << "invalid key size: " << key_size << ", expect 16!";
    return stbox::stx_status::ecc_invalid_aes_key_size;
  }

  if (static_cast<uint64_t>(cipher_size) !=
      static_cast<uint64_t>(data_size) + INITIALIZATION_VECTOR_SIZE) {
    LOG(ERROR)
        << "cipher size should equal to data_size + INITIALIZATION_VECTOR_SIZE";
    return stbox::stx_status::aes_invalid_cipher_size;
  }

  uint8_t mac_text[kSm4AadMacTextLen] = {0};
  build_sm4_aad(prefix, mac_text);
  uint8_t *p_iv_text = cipher + data_size;
  uint32_t rand_ret = sm4_generate_iv(p_iv_text, INITIALIZATION_VECTOR_SIZE);
  if (rand_ret != stbox::stx_status::success) {
    return rand_ret;
  }

  SM4_KEY sm4_key = {};
  sm4_set_encrypt_key(&sm4_key, key);
  int ret =
      sm4_gcm_encrypt(&sm4_key, p_iv_text, INITIALIZATION_VECTOR_SIZE, mac_text,
                      kSm4AadMacTextLen, data, data_size, cipher, 16, out_mac);
  gmssl_secure_clear(&sm4_key, sizeof(sm4_key));
  if (ret != 1) {
    return stbox::stx_status::sm4_encrypt_error;
  }
  return stbox::stx_status::success;
}

uint32_t sm4_aes::decrypt_with_prefix(const uint8_t *key, uint32_t key_size,
                                      const uint8_t *cipher,
                                      uint32_t cipher_size, uint32_t prefix,
                                      uint8_t *data, uint32_t data_size,
                                      const uint8_t *in_mac) {
  if (key == nullptr || cipher == nullptr || in_mac == nullptr ||
      (data_size > 0 && data == nullptr)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (key_size != get_key_size()) {
    LOG(ERROR) << "invalid key size: " << key_size << ", expect 16!";
    return stbox::stx_status::ecc_invalid_aes_key_size;
  }

  if (static_cast<uint64_t>(cipher_size) !=
      static_cast<uint64_t>(data_size) + INITIALIZATION_VECTOR_SIZE) {
    LOG(ERROR)
        << "cipher size should equal to data_size + INITIALIZATION_VECTOR_SIZE";
    return stbox::stx_status::aes_invalid_data_size;
  }
  uint8_t mac_text[kSm4AadMacTextLen] = {0};
  build_sm4_aad(prefix, mac_text);
  const uint8_t *p_iv_text = cipher + data_size;

  SM4_KEY sm4_key = {};
  sm4_set_encrypt_key(&sm4_key, key);
  int ret = sm4_gcm_decrypt(&sm4_key, p_iv_text, INITIALIZATION_VECTOR_SIZE,
                            mac_text, kSm4AadMacTextLen, cipher, data_size,
                            in_mac, get_mac_code_size(), data);
  gmssl_secure_clear(&sm4_key, sizeof(sm4_key));
  if (ret != 1) {
    return stbox::stx_status::sm4_decrypt_error;
  }
  return stbox::stx_status::success;
}

} // namespace crypto
} // namespace ypc
