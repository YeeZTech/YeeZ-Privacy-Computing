#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

namespace ypc {
class memref {
public:
  inline memref() : m_data(nullptr), m_len(0), m_cap(0) {}
  inline ~memref() { dealloc(); }
  memref(const memref &) = delete;
  memref &operator=(const memref &) = delete;
  inline memref(memref &&other) noexcept
      : m_data(other.m_data), m_len(other.m_len), m_cap(other.m_cap) {
    other.m_data = nullptr;
    other.m_len = 0;
    other.m_cap = 0;
  }
  inline memref &operator=(memref &&other) noexcept {
    if (this != &other) {
      dealloc();
      m_data = other.m_data;
      m_len = other.m_len;
      m_cap = other.m_cap;
      other.m_data = nullptr;
      other.m_len = 0;
      other.m_cap = 0;
    }
    return *this;
  }

  inline size_t &size() { return m_len; }
  inline const size_t &size() const { return m_len; }
  inline uint8_t *data() { return m_data; }
  inline const uint8_t *data() const { return m_data; }
  inline size_t capacity() const { return m_cap; }

  inline void alloc(size_t s) {
    dealloc();
    if (s > 0) {
      m_data = new uint8_t[s];
      m_cap = s;
    }
    m_len = 0;
  }
  inline void dealloc() {
    if (m_data != nullptr) {
      delete[] m_data;
      m_data = nullptr;
    }
    m_len = 0;
    m_cap = 0;
  }

private:
  uint8_t *m_data;
  size_t m_len;
  size_t m_cap;
};
} // namespace ypc
