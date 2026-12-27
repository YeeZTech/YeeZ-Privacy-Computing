#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace ypc {
namespace utc {

constexpr const char *kDomainForwardV2 = "YPC:FWD:v2";
constexpr const char *kDomainAllowanceV2 = "YPC:ALLOW:v2";
constexpr const char *kDomainRelayV2 = "YPC:RELAY:v2";
constexpr const char *kDomainCostV2 = "YPC:COST:v2";
constexpr const char *kDomainResultOnchainV2 = "YPC:RES_ONCHAIN:v2";
constexpr const char *kDomainResultOffchainV2 = "YPC:RES_OFFCHAIN:v2";

template <typename BytesType>
BytesType domain_message(const char *domain_tag,
                         std::initializer_list<BytesType> fields) {
  if (domain_tag == nullptr) {
    throw std::invalid_argument("domain_tag must not be null");
  }
  const size_t tag_len = std::strlen(domain_tag);
  size_t total_len = tag_len;
  for (const auto &field : fields) {
    if (field.size() > std::numeric_limits<uint32_t>::max()) {
      throw std::length_error("domain_message field exceeds uint32_t length");
    }
    if (total_len > std::numeric_limits<size_t>::max() - 4U - field.size()) {
      throw std::length_error("domain_message total size overflow");
    }
    total_len += 4U + field.size();
  }

  BytesType out(total_len);
  size_t offset = 0;
  if (tag_len > 0U) {
    std::memcpy(out.data(), domain_tag, tag_len);
    offset += tag_len;
  }
  for (const auto &field : fields) {
    const auto flen = static_cast<uint32_t>(field.size());
    out.data()[offset + 0U] = static_cast<uint8_t>((flen >> 24U) & 0xFFU);
    out.data()[offset + 1U] = static_cast<uint8_t>((flen >> 16U) & 0xFFU);
    out.data()[offset + 2U] = static_cast<uint8_t>((flen >> 8U) & 0xFFU);
    out.data()[offset + 3U] = static_cast<uint8_t>(flen & 0xFFU);
    offset += 4U;
    if (flen > 0U) {
      std::memcpy(out.data() + offset, field.data(), flen);
      offset += flen;
    }
  }
  return out;
}

} // namespace utc
} // namespace ypc
