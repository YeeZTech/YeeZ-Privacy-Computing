#include "ypc/core/sgx/util/kv_bridge.h"
#include "ypc/core/byte.h"
#include <cstring>
#include <mutex>
#include <unordered_map>

extern "C" {

uint8_t has_key_ocall(const uint8_t *key);

uint32_t remove_key_ocall(const uint8_t *key);

uint32_t write_to_storage_ocall(const uint8_t *key, const uint8_t *val,
                                std::size_t len);

uint32_t read_from_storage_ocall(const uint8_t *key, uint8_t *val,
                                 std::size_t data_size);
};

namespace ypc {
namespace {
constexpr std::size_t kMaxKvEntries = 4096;
constexpr std::size_t kMaxKvValueBytes = 16U * 1024U * 1024U;
constexpr std::size_t kMaxKvTotalBytes = 64U * 1024U * 1024U;
std::mutex g_kv_mutex;
std::size_t g_kv_total_bytes = 0;
} // namespace
std::unordered_map<ypc::bytes, ypc::bytes> g_kv_storage;
void init_sgx_kv() {
  std::lock_guard<std::mutex> lock(g_kv_mutex);
  g_kv_storage.clear();
  g_kv_total_bytes = 0;
}
void shutdown_sgx_kv() {
  std::lock_guard<std::mutex> lock(g_kv_mutex);
  g_kv_storage.clear();
  g_kv_total_bytes = 0;
}
} // namespace ypc

// TODO we should put these into a k-v database, like level db
uint8_t has_key_ocall(const uint8_t *key) {
  try {
    if (key == nullptr) {
      return 0;
    }
    std::lock_guard<std::mutex> lock(ypc::g_kv_mutex);
    const bool found =
        ypc::g_kv_storage.find(ypc::bytes(key, 32)) != ypc::g_kv_storage.end();
    return static_cast<uint8_t>(found);
  } catch (...) {
    return 0;
  }
}

uint32_t remove_key_ocall(const uint8_t *key) {
  try {
    if (key == nullptr) {
      return 1;
    }
    std::lock_guard<std::mutex> lock(ypc::g_kv_mutex);
    auto it = ypc::g_kv_storage.find(ypc::bytes(key, 32));
    if (it != ypc::g_kv_storage.end()) {
      ypc::g_kv_total_bytes -= it->second.size();
      ypc::g_kv_storage.erase(it);
    }
    return 0;
  } catch (...) {
    return 1;
  }
}

uint32_t write_to_storage_ocall(const uint8_t *key, const uint8_t *val,
                                std::size_t len) {
  try {
    if (key == nullptr || (len > 0 && val == nullptr) ||
        len > ypc::kMaxKvValueBytes) {
      return 1;
    }
    auto k = ypc::bytes(key, 32);
    auto v = (len > 0) ? ypc::bytes(val, len) : ypc::bytes();
    std::lock_guard<std::mutex> lock(ypc::g_kv_mutex);
    auto it = ypc::g_kv_storage.find(k);
    const std::size_t prev_len =
        (it != ypc::g_kv_storage.end()) ? it->second.size() : 0;
    if (it == ypc::g_kv_storage.end() &&
        ypc::g_kv_storage.size() >= ypc::kMaxKvEntries) {
      return 1;
    }
    const std::size_t next_total = ypc::g_kv_total_bytes - prev_len;
    if (len > ypc::kMaxKvTotalBytes ||
        next_total > ypc::kMaxKvTotalBytes - len) {
      return 1;
    }
    if (it == ypc::g_kv_storage.end()) {
      ypc::g_kv_storage.emplace(std::move(k), std::move(v));
    } else {
      it->second = std::move(v);
    }
    ypc::g_kv_total_bytes = next_total + len;
    return 0;
  } catch (...) {
    return 1;
  }
}

uint32_t read_from_storage_ocall(const uint8_t *key, uint8_t *val,
                                 std::size_t data_size) {
  if (val != nullptr && data_size > 0) {
    memset(val, 0, data_size);
  }
  try {
    if (key == nullptr || (data_size > 0 && val == nullptr)) {
      return 1;
    }
    auto k = ypc::bytes(key, 32);
    std::lock_guard<std::mutex> lock(ypc::g_kv_mutex);
    auto it = ypc::g_kv_storage.find(k);
    if (it == ypc::g_kv_storage.end()) {
      return 1;
    }
    if (data_size != it->second.size()) {
      return 2;
    }
    if (data_size > 0 && it->second.data() != nullptr) {
      memcpy(val, it->second.data(), data_size);
    }
    return 0;
  } catch (...) {
    if (val != nullptr && data_size > 0) {
      memset(val, 0, data_size);
    }
    return 1;
  }
}
