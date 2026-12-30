#include "ypc/core/sgx/util/util.h"
#include "ypc/core/sgx/util/cxxfile_bridge.h"
#include "ypc/core/sgx/util/kv_bridge.h"
#include <mutex>
#include <string>

namespace ypc {
namespace {
std::mutex g_sgx_file_dir_mutex;
std::string g_sgx_file_directory;
} // namespace

void set_sgx_file_dir(const char *directory) {
  std::lock_guard<std::mutex> lock(g_sgx_file_dir_mutex);
  if (directory == nullptr) {
    g_sgx_file_directory.clear();
  } else {
    g_sgx_file_directory = std::string(directory);
  }
}

std::string get_sgx_file_dir_copy() {
  std::lock_guard<std::mutex> lock(g_sgx_file_dir_mutex);
  return g_sgx_file_directory;
}

const char *get_sgx_file_dir(const char * /*directory*/) {
  thread_local std::string tls_dir;
  tls_dir = get_sgx_file_dir_copy();
  return tls_dir.c_str();
}

void init_sgx_env() {
  init_sgx_cxxfile();
  init_sgx_kv();
}
void shutdown_sgx_env() {
  shutdown_sgx_cxxfile();
  shutdown_sgx_kv();
}
} // namespace ypc
