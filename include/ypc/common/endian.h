#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace ypc {
namespace utc {

template <typename Bytes> void change_pubkey_endian(Bytes &pkey) {
  size_t step = pkey.size() / 2;
  if (step == 0) {
    return;
  }
  for (size_t i = 0; i + step <= pkey.size(); i += step) {
    for (size_t j = 0; j < step / 2; j++) {
      std::swap(pkey[i + j], pkey[i + step - 1 - j]);
    }
  }
}

template <typename T> void change_pubkey_endian(T *pkey, size_t pkey_size) {
  static_assert(sizeof(T) == 1, "change_endian is only for 1 byte type");
  if (pkey == nullptr || pkey_size < 2) {
    return;
  }
  size_t step = pkey_size / 2;
  for (size_t i = 0; i + step <= pkey_size; i += step) {
    for (size_t j = 0; j < step / 2; j++) {
      std::swap(pkey[i + j], pkey[i + step - 1 - j]);
    }
  }
}

template <typename T> void endian_swap(T *pData, int start_index, int length) {
  static_assert(sizeof(T) == 1, "endian_swap is only for 1 byte type");
  if (pData == nullptr || start_index < 0 || length <= 1) {
    return;
  }
  int cnt = length / 2;
  int start = start_index;
  int end = start_index + length - 1;
  for (int i = 0; i < cnt; i++) {
    T tmp = pData[start + i];
    pData[start + i] = pData[end - i];
    pData[end - i] = tmp;
  }
}
template <typename Bytes> void endian_swap(Bytes &data) {
  if (data.size() <= 1) {
    return;
  }
  endian_swap(data.data(), 0, static_cast<int>(data.size()));
}
} // namespace utc
} // namespace ypc
