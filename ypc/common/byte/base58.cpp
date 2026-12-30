// Copyright (c) 2014-2017 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "ypc/common/byte/base58.h"

#include <assert.h>
#include <cctype>
#include <limits>
#include <stdexcept>
#include <string.h>

/** All alphanumeric characters except for "0", "I", "O", and "l" */
static const char *psz_base58 =
    "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
static const int8_t map_base58[256] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0,  1,  2,  3,  4,  5,  6,  7,
    8,  -1, -1, -1, -1, -1, -1, -1, 9,  10, 11, 12, 13, 14, 15, 16, -1, 17, 18,
    19, 20, 21, -1, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, -1, -1, -1, -1,
    -1, -1, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, -1, 44, 45, 46, 47, 48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1,
};

static inline bool is_space_char(char c) {
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool decode_base58(const char *psz, std::vector<unsigned char> &vch) {
  if (psz == nullptr) {
    return false;
  }
  // Skip leading spaces.
  while (*psz && is_space_char(*psz)) {
    psz++;
  }
  // Skip and count leading '1's.
  size_t zeroes = 0;
  size_t length = 0;
  while (*psz == '1') {
    zeroes++;
    psz++;
  }
  const size_t remaining_len = strlen(psz);
  if (remaining_len > (std::numeric_limits<size_t>::max() - 1000u) / 733u) {
    return false;
  }
  // Allocate enough space in big-endian base256 representation.
  const size_t size = remaining_len * 733u / 1000u + 1u; // log(58) / log(256)
  std::vector<unsigned char> b256(size);
  // Process the characters.
  static_assert(
      sizeof(map_base58) / sizeof(map_base58[0]) == 256,
      "map_base58.size() should be 256"); // guarantee not out of range
  while (*psz && !is_space_char(*psz)) {
    // Decode base58 character
    int carry = map_base58[static_cast<uint8_t>(*psz)];
    if (carry == -1) { // Invalid b58 character
      return false;
    }
    size_t i = 0;
    for (std::vector<unsigned char>::reverse_iterator it = b256.rbegin();
         (carry != 0 || i < length) && (it != b256.rend()); ++it, ++i) {
      carry += 58 * (*it);
      *it = static_cast<unsigned char>(carry % 256);
      carry /= 256;
    }
    assert(carry == 0);
    length = i;
    psz++;
  }
  // Skip trailing spaces.
  while (is_space_char(*psz)) {
    psz++;
  }
  if (*psz != 0) {
    return false;
  }
  // Skip leading zeroes in b256.
  std::vector<unsigned char>::iterator it =
      b256.begin() + static_cast<std::ptrdiff_t>(size - length);
  while (it != b256.end() && *it == 0) {
    it++;
  }
  // Copy result into output vector.
  vch.reserve(zeroes + static_cast<size_t>(b256.end() - it));
  vch.assign(zeroes, 0x00);
  while (it != b256.end()) {
    vch.push_back(*(it++));
  }
  return true;
}

std::string encode_base58(const unsigned char *pbegin,
                          const unsigned char *pend) {
  if (pbegin == pend) {
    return std::string();
  }
  if (pbegin == nullptr || pend == nullptr || pend < pbegin) {
    throw std::invalid_argument("invalid base58 input range");
  }
  // Skip & count leading zeroes.
  size_t zeroes = 0;
  size_t length = 0;
  while (pbegin != pend && *pbegin == 0) {
    pbegin++;
    zeroes++;
  }
  const size_t remaining = static_cast<size_t>(pend - pbegin);
  if (remaining > (std::numeric_limits<size_t>::max() - 100u) / 138u) {
    throw std::length_error("base58 input too large");
  }
  // Allocate enough space in big-endian base58 representation.
  const size_t size = remaining * 138u / 100u + 1u; // log(256) / log(58)
  std::vector<unsigned char> b58(size);
  // Process the bytes.
  while (pbegin != pend) {
    int carry = *pbegin;
    size_t i = 0;
    // Apply "b58 = b58 * 256 + ch".
    for (std::vector<unsigned char>::reverse_iterator it = b58.rbegin();
         (carry != 0 || i < length) && (it != b58.rend()); it++, i++) {
      carry += 256 * (*it);
      *it = static_cast<unsigned char>(carry % 58);
      carry /= 58;
    }

    assert(carry == 0);
    length = i;
    pbegin++;
  }
  // Skip leading zeroes in base58 result.
  std::vector<unsigned char>::iterator it =
      b58.begin() + static_cast<std::ptrdiff_t>(size - length);
  while (it != b58.end() && *it == 0) {
    it++;
  }
  // Translate the result into a string.
  std::string str;
  str.reserve(zeroes + static_cast<size_t>(b58.end() - it));
  str.assign(zeroes, '1');
  while (it != b58.end()) {
    str += psz_base58[*(it++)];
  }
  return str;
}

std::string encode_base58(const std::vector<unsigned char> &vch) {
  return encode_base58(vch.data(), vch.data() + vch.size());
}

bool decode_base58(const std::string &str, std::vector<unsigned char> &vchRet) {
  if (str.find('\0') != std::string::npos) {
    return false;
  }
  return decode_base58(str.c_str(), vchRet);
}
