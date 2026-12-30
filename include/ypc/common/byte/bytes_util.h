#pragma once
#include "ff/net/common/archive.h"
#include "ypc/common/byte/bytes.h"
#include "ypc/common/byte/fix_bytes.h"
#include <cstdint>
#include <stdexcept>

namespace ypc {
namespace utc {
template <typename T> struct is_fix_bytes { const static bool value = false; };
template <typename ByteType, size_t N>
struct is_fix_bytes<fix_bytes<ByteType, N>> {
  const static bool value = true;
};

template <typename T> struct is_bytes { const static bool value = false; };

template <typename ByteType, byte_encode Format>
struct is_bytes<bytes<ByteType, Format>> {
  const static bool value = true;
};
} // namespace utc
} // namespace ypc

namespace ff {
namespace net {
template <typename ByteType, ::ypc::utc::byte_encode Format>
class archive_helper<::ypc::utc::bytes<ByteType, Format>> {
public:
  using data_t = ::ypc::utc::bytes<ByteType, Format>;
  static constexpr size_t kMaxArchiveBytesLen =
      static_cast<size_t>(64) * 1024 * 1024;
  static constexpr size_t kMaxArchiveBufLen = static_cast<size_t>(1) << 30;

  static uint32_t serialize(char *buf, const data_t &d, size_t len) {
    const size_t s = d.size();
    if (buf == nullptr || len > kMaxArchiveBufLen || len < sizeof(s) ||
        s > kMaxArchiveBytesLen || s > len - sizeof(s) ||
        s > static_cast<size_t>(UINT32_MAX) - sizeof(s)) {
      throw std::runtime_error("bytes serialize buffer overflow");
    }
    if (s > 0 && d.data() == nullptr) {
      throw std::runtime_error("bytes serialize null data");
    }
    memcpy(buf, (const char *)&s, sizeof(s));
    if (s > 0) {
      memcpy(buf + sizeof(s), (const char *)d.data(), s);
    }
    return static_cast<uint32_t>(s + sizeof(s));
  }
  static uint32_t deserialize(const char *buf, data_t &d, size_t len) {
    if (buf == nullptr || len > kMaxArchiveBufLen || len < sizeof(size_t)) {
      throw std::runtime_error("bytes deserialize truncated header");
    }
    size_t s = 0;
    memcpy((char *)&s, buf, sizeof(s));
    if (s > kMaxArchiveBytesLen || s > len - sizeof(s) ||
        s > static_cast<size_t>(UINT32_MAX) - sizeof(s)) {
      throw std::runtime_error("bytes deserialize length out of bounds");
    }
    d = data_t(s);
    if (s > 0) {
      memcpy((char *)d.data(), buf + sizeof(s), s);
    }
    return static_cast<uint32_t>(s + sizeof(s));
  }
  static uint32_t length(const data_t &d) {
    const size_t s = d.size();
    if (s > kMaxArchiveBytesLen ||
        s > static_cast<size_t>(UINT32_MAX) - sizeof(size_t)) {
      throw std::runtime_error("bytes length overflow");
    }
    return static_cast<uint32_t>(s + sizeof(size_t));
  }
};
} // namespace net
} // namespace ff

namespace std {
template <typename ByteType, ::ypc::utc::byte_encode Format>
struct hash<::ypc::utc::bytes<ByteType, Format>> {
  using argument_type = ::ypc::utc::bytes<ByteType, Format>;
  using result_type = std::size_t;

  result_type operator()(argument_type const &s) const noexcept {
    // Allocation-free FNV-1a hash (safe for empty/null bytes inside noexcept).
    uint64_t h = 14695981039346656037ULL;
    const auto *ptr = s.data();
    const size_t n = s.size();
    if (ptr != nullptr) {
      for (size_t i = 0; i < n; ++i) {
        h ^= static_cast<uint8_t>(ptr[i]);
        h *= 1099511628211ULL;
      }
    }
    return static_cast<result_type>(h);
  }
};
} // namespace std
