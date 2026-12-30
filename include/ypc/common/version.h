#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ypc {

class version {
public:
  inline version()
      : m_major_version(0), m_minor_version(0), m_patch_version(0) {}
  explicit version(uint64_t data)
      : m_major_version(static_cast<uint32_t>(data & 0xFFFFFFFFULL)),
        m_minor_version(static_cast<uint16_t>((data >> 32U) & 0xFFFFULL)),
        m_patch_version(static_cast<uint16_t>((data >> 48U) & 0xFFFFULL)) {}
  version(uint32_t major_version, uint16_t minor_version,
          uint16_t patch_version)
      : m_major_version(major_version), m_minor_version(minor_version),
        m_patch_version(patch_version) {}

  version(const version &) = default;
  version &operator=(const version &) = default;
  version(version &&) = default;
  version &operator=(version &&) = default;
  virtual ~version() = default;

  inline uint32_t major_version() const { return m_major_version; }
  inline uint16_t minor_version() const { return m_minor_version; }
  inline uint16_t patch_version() const { return m_patch_version; }
  inline uint32_t &major_version() { return m_major_version; }
  inline uint16_t &minor_version() { return m_minor_version; }
  inline uint16_t &patch_version() { return m_patch_version; }

  inline uint64_t data() const {
    return static_cast<uint64_t>(m_major_version) |
           (static_cast<uint64_t>(m_minor_version) << 32U) |
           (static_cast<uint64_t>(m_patch_version) << 48U);
  }

  friend inline bool operator<(const version &v1, const version &v2) {
    if (v1.m_major_version != v2.m_major_version) {
      return v1.m_major_version < v2.m_major_version;
    }
    if (v1.m_minor_version != v2.m_minor_version) {
      return v1.m_minor_version < v2.m_minor_version;
    }
    return v1.m_patch_version < v2.m_patch_version;
  }

  friend inline bool operator>(const version &v1, const version &v2) {
    return v2 < v1;
  }

  friend inline bool operator>=(const version &v1, const version &v2) {
    return !(v1 < v2);
  }

  friend inline bool operator<=(const version &v1, const version &v2) {
    return !(v1 > v2);
  }

  friend inline bool operator==(const version &v1, const version &v2) {
    return v1.m_major_version == v2.m_major_version &&
           v1.m_minor_version == v2.m_minor_version &&
           v1.m_patch_version == v2.m_patch_version;
  }

  friend inline bool operator!=(const version &v1, const version &v2) {
    return !(v1 == v2);
  }

protected:
  uint32_t m_major_version;
  uint16_t m_minor_version;
  uint16_t m_patch_version;
}; // end class version

std::string to_string(const version &v);

} // namespace ypc

#ifndef YPC_SGX
std::ostream &operator<<(std::ostream &stream, const ypc::version &v);
std::istream &operator>>(std::istream &stream, ypc::version &v);
#endif
