#pragma once
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/tsgx/crypto/seal.h"
namespace stbox {
namespace crypto {
struct intel_sgx {};

template <> struct raw_device_sealer<intel_sgx> {
  static constexpr const char *kDefaultSealAad = "tech.yeez.key.manager";

  static uint32_t get_sealed_data_size(uint32_t data_size);
  static uint32_t get_sealed_data_size_with_aad(uint32_t data_size,
                                                const char *aad);

  static uint32_t seal_data(const uint8_t *data, uint32_t data_size,
                            uint8_t *sealed_data, uint32_t sealed_size);
  static uint32_t seal_data_with_aad(const uint8_t *data, uint32_t data_size,
                                     uint8_t *sealed_data, uint32_t sealed_size,
                                     const char *aad);

  static uint32_t get_unsealed_data_size(const uint8_t *sealed_data,
                                         uint32_t sealed_data_size);

  static uint32_t unseal_data(const uint8_t *sealed_data,
                              uint32_t sealed_data_size, uint8_t *data,
                              uint32_t data_size);
  static uint32_t unseal_data_with_aad(const uint8_t *sealed_data,
                                       uint32_t sealed_data_size, uint8_t *data,
                                       uint32_t data_size, const char *aad);
};
} // namespace crypto
} // namespace stbox
