#include "ypc/stbox/exception.h"
#include "ypc/stbox/scope_guard.h"
#include <cstring>
#include <exception>

#ifndef YPC_SEAL_AAD
#define YPC_SEAL_AAD "tech.yeez.key.manager"
#endif

#define ECC_ECALL_CATCH(fn_name)                                               \
  catch (const std::bad_alloc &) {                                             \
    return static_cast<uint32_t>(stbox::stx_status::error_out_of_memory);      \
  }                                                                            \
  catch (const stbox::st_error &e) {                                           \
    return static_cast<uint32_t>(e.status());                                  \
  }                                                                            \
  catch (const std::exception &) {                                             \
    return static_cast<uint32_t>(stbox::stx_status::error_unexpected);         \
  }                                                                            \
  catch (...) {                                                                \
    return static_cast<uint32_t>(stbox::stx_status::error_unexpected);         \
  }

uint64_t stbox_ecc_version() { return YPC_ECC_T_VERSION.data(); }
uint32_t get_ecc_public_key_size() { return ecc::get_public_key_size(); }
uint32_t get_ecc_sealed_private_key_size() {
  return sealer::get_sealed_data_size_with_aad(ecc::get_private_key_size(),
                                               YPC_SEAL_AAD);
}

uint32_t get_ecc_signature_size() { return ecc::get_signature_size(); }

uint32_t generate_ecc_key_pair(uint8_t *public_key, uint32_t pkey_size,
                               uint8_t *sealed_private_key,
                               uint32_t sealed_size) {
  try {
  if (public_key == NULL || sealed_private_key == NULL) {
    return stbox::stx_status::invalid_parameter;
  }
  if (pkey_size != ecc::get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << ecc::get_public_key_size();
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  uint32_t expected_sealed_size = sealer::get_sealed_data_size_with_aad(
      ecc::get_private_key_size(), YPC_SEAL_AAD);
  if (sealed_size < expected_sealed_size) {
    LOG(ERROR) << "invalid sealed size " << sealed_size << ", expect at least "
               << expected_sealed_size;
    return stbox::stx_status::out_buffer_length_error;
  }
  sgx_status_t se_ret;

  stbox::bytes skey;
  stbox::scope_guard _wipe_skey([&skey]() {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
  });

  se_ret = (sgx_status_t)ecc::gen_private_key(skey);
  if (se_ret) {
    LOG(ERROR) << "failed to gen private key " << se_ret;
    return se_ret;
  }

  se_ret = (sgx_status_t)ecc::generate_pkey_from_skey(skey.data(), skey.size(),
                                                      public_key, pkey_size);

  if (se_ret) {
    LOG(ERROR) << "failed to gen public key " << se_ret;
    return se_ret;
  }
  return sealer::seal_data_with_aad(skey.data(), skey.size(),
                                    sealed_private_key, sealed_size,
                                    YPC_SEAL_AAD);
  }
  ECC_ECALL_CATCH("generate_ecc_key_pair")
}

uint32_t generate_ecc_pkey_from_sealed_skey(uint8_t *sealed_key,
                                            uint32_t sealed_size, uint8_t *pkey,
                                            uint32_t pkey_size) {
  try {
  if (sealed_key == NULL || pkey == NULL) {
    return stbox::stx_status::invalid_parameter;
  }
  if (pkey_size != ecc::get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << ecc::get_public_key_size();
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  stbox::bytes skey(ecc::get_private_key_size());
  stbox::scope_guard _wipe_skey([&skey]() {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
  });
  auto se_ret = sealer::unseal_data_with_aad(
      sealed_key, sealed_size, skey.data(), skey.size(), YPC_SEAL_AAD);
  if (se_ret) {
    LOG(ERROR) << "failed to unseal private key " << se_ret;
    return se_ret;
  }

  se_ret =
      ecc::generate_pkey_from_skey(skey.data(), skey.size(), pkey, pkey_size);

  return se_ret;
  }
  ECC_ECALL_CATCH("generate_ecc_pkey_from_sealed_skey")
}

uint32_t sign_message(uint8_t *sealed_private_key, uint32_t sealed_size,
                      uint8_t *data, uint32_t data_size, uint8_t *sig,
                      uint32_t sig_size) {
#ifndef YPC_ENABLE_UNSAFE_ECC_ORACLE
  (void)sealed_private_key;
  (void)sealed_size;
  (void)data;
  (void)data_size;
  (void)sig;
  (void)sig_size;
  LOG(ERROR) << "sign_message ECALL is disabled to protect sealed keys (H-4)";
  return static_cast<uint32_t>(stbox::stx_status::invalid_request_type_error);
#else
  try {
  if (sealed_private_key == NULL || sig == NULL ||
      (data_size > 0 && data == NULL)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (sig_size != ecc::get_signature_size()) {
    LOG(ERROR) << "invalid sig size " << sig_size << ", expect "
               << ecc::get_signature_size();
    return stbox::stx_status::out_buffer_length_error;
  }
  stbox::bytes skey(ecc::get_private_key_size());
  stbox::scope_guard _wipe_skey([&skey]() {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
  });
  auto se_ret = sealer::unseal_data_with_aad(
      sealed_private_key, sealed_size, skey.data(), skey.size(), YPC_SEAL_AAD);
  if (se_ret) {
    LOG(ERROR) << "failed to unseal private key " << se_ret;
    return se_ret;
  }
  return ecc::sign_message(skey.data(), skey.size(), data, data_size, sig,
                           sig_size);
  }
  ECC_ECALL_CATCH("sign_message")
#endif
}

uint32_t verify_signature(uint8_t *data, uint32_t data_size, uint8_t *sig,
                          uint32_t sig_size, uint8_t *public_key,
                          uint32_t pkey_size) {
  try {
  if (sig == NULL || public_key == NULL || (data_size > 0 && data == NULL)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (sig_size != ecc::get_signature_size()) {
    LOG(ERROR) << "invalid sig size " << sig_size << ", expect "
               << ecc::get_signature_size();
    return stbox::stx_status::invalid_parameter;
  }
  if (pkey_size != ecc::get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << ecc::get_public_key_size();
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  return ecc::verify_signature(data, data_size, sig, sig_size, public_key,
                               pkey_size);
  }
  ECC_ECALL_CATCH("verify_signature")
}

uint32_t get_encrypted_message_size(uint32_t data_size) {
  return ecc::get_encrypt_message_size_with_prefix(data_size);
}

uint32_t encrypt_message(uint8_t *public_key, uint32_t pkey_size, uint8_t *data,
                         uint32_t data_size, uint8_t *cipher,
                         uint32_t cipher_size) {
  try {
  if (public_key == NULL || cipher == NULL ||
      (data_size > 0 && data == NULL)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (pkey_size != ecc::get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << ecc::get_public_key_size();
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  return ecc::encrypt_message_with_prefix(
      public_key, pkey_size, data, data_size, ypc::utc::crypto_prefix_arbitrary,
      cipher, cipher_size);
  }
  ECC_ECALL_CATCH("encrypt_message")
}

uint32_t get_decrypted_message_size(uint32_t cipher_size) {
  return ecc::get_decrypt_message_size_with_prefix(cipher_size);
}

uint32_t decrypt_message(uint8_t *sealed_private_key, uint32_t sealed_size,
                         uint8_t *cipher, uint32_t cipher_size, uint8_t *data,
                         uint32_t data_size) {
#ifndef YPC_ENABLE_UNSAFE_ECC_ORACLE
  (void)sealed_private_key;
  (void)sealed_size;
  (void)cipher;
  (void)cipher_size;
  (void)data;
  (void)data_size;
  LOG(ERROR) << "decrypt_message ECALL is disabled to protect sealed keys (H-4)";
  return static_cast<uint32_t>(stbox::stx_status::invalid_request_type_error);
#else
  try {
  if (sealed_private_key == NULL || cipher == NULL ||
      (data_size > 0 && data == NULL)) {
    return stbox::stx_status::invalid_parameter;
  }
  stbox::bytes skey(ecc::get_private_key_size());
  stbox::scope_guard _wipe_skey([&skey]() {
    if (!skey.empty()) {
      memset_s(skey.data(), skey.size(), 0, skey.size());
    }
  });
  auto se_ret = sealer::unseal_data_with_aad(
      sealed_private_key, sealed_size, skey.data(), skey.size(), YPC_SEAL_AAD);
  if (se_ret) {
    LOG(ERROR) << "failed to unseal private key " << se_ret;
    return se_ret;
  }

  se_ret = ecc::decrypt_message_with_prefix(skey.data(), skey.size(), cipher,
                                            cipher_size, data, data_size,
                                            ypc::utc::crypto_prefix_arbitrary);
  return se_ret;
  }
  ECC_ECALL_CATCH("decrypt_message")
#endif
}
