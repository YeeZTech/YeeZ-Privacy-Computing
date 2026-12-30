#pragma once
#include <memory>
#include <mutex>
#include <stdexcept>

namespace ypc {

template <typename T> class singleton {
public:
  static T &instance() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_released) {
      throw std::runtime_error("already deallocated!");
    }
    if (!s_pInstance) {
      s_pInstance = std::shared_ptr<T>(new T());
    }
    return *s_pInstance;
  }

  static void release_instance() noexcept {
    std::shared_ptr<T> to_destroy;
    {
      std::lock_guard<std::mutex> lock(s_mutex);
      s_released = true;
      to_destroy.swap(s_pInstance);
    }
    try {
      to_destroy.reset();
    } catch (...) {
    }
  }

  void release() { release_instance(); }

protected:
  singleton() = default;

protected:
  static std::mutex s_mutex;
  static std::shared_ptr<T> s_pInstance;
  static bool s_released;
};
template <typename T> std::mutex singleton<T>::s_mutex;
template <typename T> std::shared_ptr<T> singleton<T>::s_pInstance;
template <typename T> bool singleton<T>::s_released = false;

template <typename T> class singleton_guard {
public:
  singleton_guard() = default;
  singleton_guard(const singleton_guard &) = delete;
  singleton_guard &operator=(const singleton_guard &) = delete;
  singleton_guard(singleton_guard &&) = delete;
  singleton_guard &operator=(singleton_guard &&) = delete;

  ~singleton_guard() noexcept { singleton<T>::release_instance(); }
}; // end class singleton_guard
} // namespace ypc
