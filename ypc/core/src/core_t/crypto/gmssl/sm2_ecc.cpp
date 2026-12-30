#include "ypc/corecommon/crypto/gmssl/sm2_ecc.h"
#include "ypc/common/byte.h"
#include "ypc/corecommon/crypto/gmssl/sm3_hash.h"
extern "C" {
#include "ypc/stbox/gmssl/mem.h"
}
#include "ypc/stbox/gmssl/sm2.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/log.h"

namespace ypc {
namespace crypto {

uint32_t sm2_ecc::gen_private_key(uint32_t skey_size, uint8_t *skey) {
  if (skey == nullptr) {
    return stbox::stx_status::invalid_parameter;
  }
  if (skey_size != get_private_key_size() ||
      skey_size != sizeof(SM2_KEY::private_key)) {
    LOG(ERROR) << "invalid skey size " << skey_size << ", expect "
               << get_private_key_size();
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  SM2_KEY tmp;
  int res = sm2_key_generate(&tmp);
  if (res == -1) {
    gmssl_secure_clear(&tmp, sizeof(tmp));
    return stbox::stx_status::sm2_empty_key;
  }
  memcpy(skey, tmp.private_key, sizeof(tmp.private_key));
  gmssl_secure_clear(&tmp, sizeof(tmp));
  return stbox::stx_status::success;
}

uint32_t sm2_ecc::generate_pkey_from_skey(const uint8_t *skey,
                                          uint32_t skey_size, uint8_t *pkey,
                                          uint32_t pkey_size) {
  if (skey == nullptr || pkey == nullptr) {
    return stbox::stx_status::invalid_parameter;
  }
  if (skey_size != get_private_key_size()) {
    LOG(ERROR) << "invalid skey size " << skey_size << ", expect "
               << get_private_key_size();
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  if (pkey_size != sizeof(SM2_POINT) || pkey_size != get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << sizeof(SM2_POINT);
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  SM2_KEY tmp;
  int res = sm2_key_set_private_key(&tmp, skey);
  if (res == -1) {
    gmssl_secure_clear(&tmp, sizeof(tmp));
    return stbox::stx_status::sm2_point_generate_error;
  }
  memcpy(pkey, &tmp.public_key, sizeof(tmp.public_key));
  gmssl_secure_clear(&tmp, sizeof(tmp));
  return stbox::stx_status::success;
}

uint32_t sm2_ecc::sign_message(const uint8_t *skey, uint32_t skey_size,
                               const uint8_t *data, uint32_t data_size,
                               uint8_t *sig, uint32_t sig_size) {
  if (skey == nullptr || data == nullptr || sig == nullptr) {
    return stbox::stx_status::invalid_parameter;
  }
  if (skey_size != get_private_key_size()) {
    LOG(ERROR) << "invalid skey size " << skey_size << ", expect "
               << get_private_key_size();
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  if (data_size != sm3_hash::get_msg_hash_size()) {
    LOG(ERROR) << "invalid data size " << data_size << ", expect "
               << sm3_hash::get_msg_hash_size();
    return stbox::stx_status::ecc_sign_invalid_data_size;
  }
  if (sig_size != sizeof(SM2_SIGNATURE) || sig_size != get_signature_size()) {
    LOG(ERROR) << "invalid sig size " << sig_size << ", expect "
               << sizeof(SM2_SIGNATURE);
    return stbox::stx_status::out_buffer_length_error;
  }
  SM2_KEY key;
  int res = sm2_key_set_private_key(&key, skey);
  if (res == -1) {
    gmssl_secure_clear(&key, sizeof(key));
    return stbox::stx_status::sm2_point_generate_error;
  }

  SM2_SIGNATURE sm2_sig;
  int sign_res = sm2_do_sign(&key, data, &sm2_sig);
  gmssl_secure_clear(&key, sizeof(key));
  if (sign_res == -1) {
    return stbox::stx_status::sm2_sign_error;
  }
  memcpy(sig, &sm2_sig, sizeof(SM2_SIGNATURE));

  return stbox::stx_status::success;
}

uint32_t sm2_ecc::verify_signature(const uint8_t *data, uint32_t data_size,
                                   const uint8_t *sig, uint32_t sig_size,
                                   const uint8_t *public_key,
                                   uint32_t pkey_size) {
  if (data == nullptr || sig == nullptr || public_key == nullptr) {
    return stbox::stx_status::invalid_parameter;
  }
  if (data_size != sm3_hash::get_msg_hash_size()) {
    LOG(ERROR) << "invalid data size " << data_size << ", expect "
               << sm3_hash::get_msg_hash_size();
    return stbox::stx_status::ecc_verify_invalid_data_size;
  }
  if (sig_size != sizeof(SM2_SIGNATURE) || sig_size != get_signature_size()) {
    LOG(ERROR) << "invalid sig size " << sig_size << ", expect "
               << sizeof(SM2_SIGNATURE);
    return stbox::stx_status::invalid_parameter;
  }
  if (pkey_size != sizeof(SM2_POINT) || pkey_size != get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << sizeof(SM2_POINT);
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  SM2_KEY key;
  SM2_POINT sm2_public_key;
  memcpy(&sm2_public_key, public_key, sizeof(SM2_POINT));
  int res = sm2_key_set_public_key(&key, &sm2_public_key);
  if (res == -1) {
    return stbox::stx_status::sm2_empty_public_error;
  }

  SM2_SIGNATURE sm2_sig;
  memcpy(&sm2_sig, sig, sizeof(SM2_SIGNATURE));
  int verify_res = sm2_do_verify(&key, data, &sm2_sig);
  if (verify_res == -1) {
    return stbox::stx_status::sm2_verify_error;
  }
  if (verify_res == 0) {
    return stbox::stx_status::sm2_get_false_sign;
  }
  return stbox::stx_status::success;
}

uint32_t sm2_ecc::sign_message_with_id(const uint8_t *skey, uint32_t skey_size,
                                       const uint8_t *data, uint32_t data_size,
                                       uint8_t *sig, uint32_t sig_size,
                                       const char *id, uint32_t id_len) {
  if (skey == nullptr || sig == nullptr || (data_size > 0 && data == nullptr)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (skey_size != get_private_key_size()) {
    LOG(ERROR) << "invalid skey size " << skey_size << ", expect "
               << get_private_key_size();
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  if (sig_size != sizeof(SM2_SIGNATURE) || sig_size != get_signature_size()) {
    LOG(ERROR) << "invalid sig size " << sig_size << ", expect "
               << sizeof(SM2_SIGNATURE);
    return stbox::stx_status::out_buffer_length_error;
  }
  const char *effective_id = (id != nullptr) ? id : SM2_DEFAULT_ID;
  const size_t effective_id_len =
      (id != nullptr) ? static_cast<size_t>(id_len) : SM2_DEFAULT_ID_LENGTH;
  if (effective_id_len == 0 || effective_id_len > SM2_MAX_ID_LENGTH) {
    return stbox::stx_status::invalid_parameter;
  }

  SM2_KEY key = {};
  if (sm2_key_set_private_key(&key, skey) != 1) {
    gmssl_secure_clear(&key, sizeof(key));
    return stbox::stx_status::sm2_point_generate_error;
  }

  uint8_t z[SM3_DIGEST_SIZE] = {0};
  if (sm2_compute_z(z, &key.public_key, effective_id, effective_id_len) != 1) {
    gmssl_secure_clear(&key, sizeof(key));
    return stbox::stx_status::sm2_sign_error;
  }

  SM3_CTX sm3_ctx;
  uint8_t dgst[SM3_DIGEST_SIZE] = {0};
  sm3_init(&sm3_ctx);
  sm3_update(&sm3_ctx, z, sizeof(z));
  if (data_size > 0) {
    sm3_update(&sm3_ctx, data, data_size);
  }
  sm3_finish(&sm3_ctx, dgst);

  SM2_SIGNATURE sm2_sig = {};
  int sign_res = sm2_do_sign(&key, dgst, &sm2_sig);
  gmssl_secure_clear(&key, sizeof(key));
  gmssl_secure_clear(&sm3_ctx, sizeof(sm3_ctx));
  gmssl_secure_clear(dgst, sizeof(dgst));
  gmssl_secure_clear(z, sizeof(z));
  if (sign_res != 1) {
    return stbox::stx_status::sm2_sign_error;
  }
  memcpy(sig, &sm2_sig, sizeof(SM2_SIGNATURE));
  return stbox::stx_status::success;
}

uint32_t sm2_ecc::verify_signature_with_id(const uint8_t *data,
                                           uint32_t data_size,
                                           const uint8_t *sig,
                                           uint32_t sig_size,
                                           const uint8_t *public_key,
                                           uint32_t pkey_size,
                                           const char *id, uint32_t id_len) {
  if (sig == nullptr || public_key == nullptr ||
      (data_size > 0 && data == nullptr)) {
    return stbox::stx_status::invalid_parameter;
  }
  if (sig_size != sizeof(SM2_SIGNATURE) || sig_size != get_signature_size()) {
    LOG(ERROR) << "invalid sig size " << sig_size << ", expect "
               << sizeof(SM2_SIGNATURE);
    return stbox::stx_status::invalid_parameter;
  }
  if (pkey_size != sizeof(SM2_POINT) || pkey_size != get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << sizeof(SM2_POINT);
    return stbox::stx_status::ecc_invalid_pkey_size;
  }
  const char *effective_id = (id != nullptr) ? id : SM2_DEFAULT_ID;
  const size_t effective_id_len =
      (id != nullptr) ? static_cast<size_t>(id_len) : SM2_DEFAULT_ID_LENGTH;
  if (effective_id_len == 0 || effective_id_len > SM2_MAX_ID_LENGTH) {
    return stbox::stx_status::invalid_parameter;
  }

  SM2_KEY key = {};
  SM2_POINT sm2_public_key = {};
  memcpy(&sm2_public_key, public_key, sizeof(SM2_POINT));
  if (sm2_key_set_public_key(&key, &sm2_public_key) != 1) {
    return stbox::stx_status::sm2_empty_public_error;
  }

  uint8_t z[SM3_DIGEST_SIZE] = {0};
  if (sm2_compute_z(z, &key.public_key, effective_id, effective_id_len) != 1) {
    return stbox::stx_status::sm2_verify_error;
  }

  SM3_CTX sm3_ctx;
  uint8_t dgst[SM3_DIGEST_SIZE] = {0};
  sm3_init(&sm3_ctx);
  sm3_update(&sm3_ctx, z, sizeof(z));
  if (data_size > 0) {
    sm3_update(&sm3_ctx, data, data_size);
  }
  sm3_finish(&sm3_ctx, dgst);

  SM2_SIGNATURE sm2_sig = {};
  memcpy(&sm2_sig, sig, sizeof(SM2_SIGNATURE));
  int verify_res = sm2_do_verify(&key, dgst, &sm2_sig);
  if (verify_res == -1) {
    return stbox::stx_status::sm2_verify_error;
  }
  if (verify_res == 0) {
    return stbox::stx_status::sm2_get_false_sign;
  }
  return stbox::stx_status::success;
}

uint32_t sm2_ecc::ecdh_shared_key(const uint8_t *skey, uint32_t skey_size,
                                  const uint8_t *public_key, uint32_t pkey_size,
                                  uint8_t *shared_key,
                                  uint32_t shared_key_size) {
  if (skey == nullptr || public_key == nullptr || shared_key == nullptr) {
    return stbox::stx_status::invalid_parameter;
  }
  if (shared_key_size != sm2_ecc::get_ecdh_shared_key_size()) {
    LOG(ERROR) << "invalid aes key size " << shared_key_size << ", expect "
               << sm2_ecc::get_ecdh_shared_key_size();
    return stbox::stx_status::ecc_invalid_aes_key_size;
  }
  if (skey_size != sm2_ecc::get_private_key_size()) {
    LOG(ERROR) << "invalid skey size " << skey_size << ", expect "
               << sm2_ecc::get_private_key_size();
    return stbox::stx_status::ecc_invalid_skey_size;
  }
  if (pkey_size != sm2_ecc::get_public_key_size()) {
    LOG(ERROR) << "invalid pkey size " << pkey_size << ", expect "
               << sm2_ecc::get_public_key_size();
    return stbox::stx_status::ecc_invalid_pkey_size;
  }

  SM2_POINT peer_public = {};
  SM2_POINT out = {};
  memcpy(&peer_public, public_key, pkey_size);
  if (sm2_point_is_on_curve(&peer_public) != 1) {
    LOG(ERROR) << "invalid SM2 peer public key";
    return stbox::stx_status::sm2_shared_key_error;
  }

  SM2_KEY key = {};
  int res = sm2_key_set_private_key(&key, skey);
  if (res == -1) {
    gmssl_secure_clear(&key, sizeof(key));
    return stbox::stx_status::sm2_point_generate_error;
  }

  int ecdh_res = sm2_ecdh(&key, &peer_public, &out);
  gmssl_secure_clear(&key, sizeof(key));
  if (ecdh_res == -1) {
    return stbox::stx_status::sm2_shared_key_error;
  }

  uint8_t tmp_shared_key[sizeof(SM2_POINT)];
  uint8_t hash[SM3_DIGEST_SIZE];
  memcpy(tmp_shared_key, &out, sizeof(SM2_POINT));
  gmssl_secure_clear(&out, sizeof(out));
  uint32_t hash_ret =
      sm3_hash::msg_hash(tmp_shared_key, sizeof(tmp_shared_key), hash,
                         sizeof(hash));
  gmssl_secure_clear(tmp_shared_key, sizeof(tmp_shared_key));
  if (hash_ret != stbox::stx_status::success) {
    gmssl_secure_clear(hash, sizeof(hash));
    return hash_ret;
  }
  memcpy(shared_key, hash, shared_key_size);
  gmssl_secure_clear(hash, sizeof(hash));
  return stbox::stx_status::success;
}

} // namespace crypto
} // namespace ypc

