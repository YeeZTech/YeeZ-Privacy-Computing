#include "ypc/stbox/tsgx/crypto/seal_sgx.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/log.h"
#include <cstring>
#include <sgx_tcrypto.h>
#include <sgx_trts.h>
#include <sgx_tseal.h>

namespace stbox {
namespace crypto {

uint32_t raw_device_sealer<intel_sgx>::get_sealed_data_size_with_aad(
    uint32_t data_size, const char *aad) {
  if (aad == nullptr) {
    return UINT32_MAX;
  }
  const size_t aad_len = strlen(aad);
  if (aad_len == 0 || aad_len > 256u) {
    return UINT32_MAX;
  }
  return sgx_calc_sealed_data_size(static_cast<uint32_t>(aad_len), data_size);
}

uint32_t
raw_device_sealer<intel_sgx>::get_sealed_data_size(uint32_t data_size) {
  return get_sealed_data_size_with_aad(data_size, kDefaultSealAad);
}

uint32_t raw_device_sealer<intel_sgx>::seal_data_with_aad(
    const uint8_t *data, uint32_t data_size, uint8_t *sealed_data,
    uint32_t sealed_size, const char *aad) {
  if (data == nullptr || sealed_data == nullptr || aad == nullptr) {
    return SGX_ERROR_INVALID_PARAMETER;
  }
  const size_t aad_len = strlen(aad);
  if (aad_len == 0 || aad_len > 256u) {
    return SGX_ERROR_INVALID_PARAMETER;
  }
  uint32_t expected_sealed_size = get_sealed_data_size_with_aad(data_size, aad);
  if (expected_sealed_size == UINT32_MAX ||
      sealed_size < expected_sealed_size) {
    LOG(ERROR) << "invalid sealed_size: " << sealed_size
               << ", expect at least " << expected_sealed_size;
    return stbox::stx_status::out_buffer_length_error;
  }

  sgx_status_t se_ret = sgx_seal_data(
      static_cast<uint32_t>(aad_len), reinterpret_cast<const uint8_t *>(aad),
      data_size, data, sealed_size,
      reinterpret_cast<sgx_sealed_data_t *>(sealed_data));
  return se_ret;
}

uint32_t raw_device_sealer<intel_sgx>::seal_data(const uint8_t *data,
                                                 uint32_t data_size,
                                                 uint8_t *sealed_data,
                                                 uint32_t sealed_size) {
  return seal_data_with_aad(data, data_size, sealed_data, sealed_size,
                            kDefaultSealAad);
}

uint32_t raw_device_sealer<intel_sgx>::get_unsealed_data_size(
    const uint8_t *sealed_data, uint32_t sealed_data_size) {
  if (sealed_data == nullptr || sealed_data_size < sizeof(sgx_sealed_data_t)) {
    return UINT32_MAX;
  }
  const auto *hdr = reinterpret_cast<const sgx_sealed_data_t *>(sealed_data);
  uint32_t aad_mac_len = sgx_get_add_mac_txt_len(hdr);
  uint32_t skey_size = sgx_get_encrypt_txt_len(hdr);
  if (aad_mac_len == UINT32_MAX || skey_size == UINT32_MAX) {
    return UINT32_MAX;
  }
  uint32_t needed = sgx_calc_sealed_data_size(aad_mac_len, skey_size);
  if (needed == UINT32_MAX || sealed_data_size < needed) {
    return UINT32_MAX;
  }
  return skey_size;
}

uint32_t raw_device_sealer<intel_sgx>::unseal_data_with_aad(
    const uint8_t *sealed_data, uint32_t sealed_data_size, uint8_t *data,
    uint32_t data_size, const char *aad) {
  if (sealed_data == nullptr || data == nullptr || aad == nullptr) {
    return SGX_ERROR_INVALID_PARAMETER;
  }
  const size_t aad_len_sz = strlen(aad);
  if (aad_len_sz == 0 || aad_len_sz > 256u) {
    return SGX_ERROR_INVALID_PARAMETER;
  }
  if (sealed_data_size < sizeof(sgx_sealed_data_t)) {
    LOG(ERROR) << "invalid sealed_data_size: " << sealed_data_size
               << ", smaller than sgx_sealed_data_t";
    return stbox::stx_status::ecc_invalid_unseal_size;
  }

  const auto expected_aad_len = static_cast<uint32_t>(aad_len_sz);
  const auto *hdr = reinterpret_cast<const sgx_sealed_data_t *>(sealed_data);
  uint32_t aad_mac_len = sgx_get_add_mac_txt_len(hdr);
  if (aad_mac_len == 0xFFFFFFFFu) {
    LOG(ERROR) << "sgx_get_add_mac_txt_len returns unexpected";
    return ecc_sgx_get_add_mac_txt_len_unexpected;
  }
  if (aad_mac_len != expected_aad_len) {
    LOG(ERROR) << "invalid aad_mac_len: " << aad_mac_len << ", expect "
               << expected_aad_len;
    return stbox::stx_status::ecc_sgx_invalid_aad_mac_text;
  }
  uint32_t unseal_size = sgx_get_encrypt_txt_len(hdr);
  if (unseal_size == 0xFFFFFFFFu || unseal_size != data_size) {
    LOG(ERROR) << "invalid unseal size: " << unseal_size << ", expect "
               << data_size;
    return stbox::stx_status::ecc_invalid_unseal_size;
  }
  uint32_t expected_sealed_size =
      sgx_calc_sealed_data_size(aad_mac_len, unseal_size);
  if (expected_sealed_size == UINT32_MAX ||
      sealed_data_size < expected_sealed_size) {
    LOG(ERROR) << "invalid sealed_data_size: " << sealed_data_size
               << ", expect at least " << expected_sealed_size;
    return stbox::stx_status::ecc_invalid_unseal_size;
  }
  bytes mac_text(aad_mac_len);

  auto se_ret =
      sgx_unseal_data(hdr, mac_text.data(), &aad_mac_len, data, &unseal_size);
  if (se_ret != 0U) {
    if (data_size > 0) {
      memset_s(data, data_size, 0, data_size);
    }
    LOG(ERROR) << "sgx_unseal_data returns: " << se_ret;
    return se_ret;
  }

  if (aad_mac_len != expected_aad_len ||
      memcmp(mac_text.data(), aad, expected_aad_len) != 0) {
    if (data_size > 0) {
      memset_s(data, data_size, 0, data_size);
    }
    LOG(ERROR) << "mac mismatch for sealed key AAD";
    return stbox::stx_status::ecc_sgx_invalid_aad_mac_text;
  }
  if (unseal_size != data_size) {
    if (data_size > 0) {
      memset_s(data, data_size, 0, data_size);
    }
    LOG(ERROR) << "invalid unseal size: " << unseal_size << ", expect "
               << data_size;
    return stbox::stx_status::ecc_invalid_unseal_size;
  }
  return se_ret;
}

uint32_t raw_device_sealer<intel_sgx>::unseal_data(const uint8_t *sealed_data,
                                                   uint32_t sealed_data_size,
                                                   uint8_t *data,
                                                   uint32_t data_size) {
  return unseal_data_with_aad(sealed_data, sealed_data_size, data, data_size,
                              kDefaultSealAad);
}
} // namespace crypto
} // namespace stbox
