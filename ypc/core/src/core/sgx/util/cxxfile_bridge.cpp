#include "ypc/core/sgx/util/cxxfile_bridge.h"
#include "ypc/core/byte.h"
#include "ypc/core_t/util/file_openmode.h"
#include "ypc/core_t/util/fpos.h"
#include <cstdint>
#include <fstream>

#include <climits>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <glog/logging.h>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

extern "C" {

uint32_t fopen_ocall(const char *filename, std::size_t len, uint32_t mode);

void fclose_ocall(uint32_t stream);

void fflush_ocall(uint32_t stream);

void fread_ocall(void *ptr, std::size_t size, uint32_t stream);

void fwrite_ocall(const void *ptr, std::size_t size, uint32_t stream);

void fseekg_ocall(uint32_t stream, int64_t offset, uint8_t dir);

int64_t ftellg_ocall(uint32_t stream);

void fseekp_ocall(uint32_t stream, int64_t offset, uint8_t dir);

int64_t ftellp_ocall(uint32_t stream);

uint8_t feof_ocall(uint32_t stream);
uint8_t fgood_ocall(uint32_t stream);
uint8_t ffail_ocall(uint32_t stream);
uint8_t fbad_ocall(uint32_t stream);
void clear_ocall(uint32_t stream);
}

namespace ypc {
namespace {
constexpr size_t kMaxOpenCxxFiles = 64;
std::mutex g_cxx_files_mutex;

bool resolve_sandbox_file_path(const std::string &raw_name,
                               std::string &resolved) {
  if (raw_name.empty() || raw_name.size() > 4096 ||
      raw_name.find('\0') != std::string::npos ||
      raw_name.find('\\') != std::string::npos) {
    return false;
  }
  const char *env_dir = std::getenv("YPC_SGX_FILE_DIR");
  std::string raw_base =
      (env_dir != nullptr && env_dir[0] != '\0') ? std::string(env_dir) : ".";
  char real_base_buf[PATH_MAX];
  if (::realpath(raw_base.c_str(), real_base_buf) == nullptr) {
    return false;
  }
  std::string base_dir(real_base_buf);
  struct stat base_st = {};
  if (::stat(base_dir.c_str(), &base_st) != 0 || !S_ISDIR(base_st.st_mode)) {
    return false;
  }

  std::string rel_name = raw_name;
  if (raw_name[0] == '/') {
    // Allow absolute paths only when they strictly stay within the canonical
    // sandbox root (YPC_SGX_FILE_DIR or current working directory), preserving
    // compatibility with workspace/<taskId>/output paths while blocking escape.
    if (base_dir == "/") {
      return false;
    }
    const std::string prefix = base_dir + "/";
    if (raw_name.size() <= prefix.size() ||
        raw_name.compare(0, prefix.size(), prefix) != 0) {
      return false;
    }
    rel_name = raw_name.substr(prefix.size());
  }

  std::string current = base_dir;
  size_t pos = 0;
  while (pos < rel_name.size()) {
    const size_t slash = rel_name.find('/', pos);
    const std::string segment =
        (slash == std::string::npos) ? rel_name.substr(pos)
                                     : rel_name.substr(pos, slash - pos);
    if (segment.empty() || segment == "." || segment == "..") {
      return false;
    }
    current.push_back('/');
    current += segment;
    struct stat st = {};
    if (::lstat(current.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
      return false;
    }
    if (slash == std::string::npos) {
      break;
    }
    pos = slash + 1;
  }
  resolved = current;
  return true;
}
} // namespace

uint32_t g_cxxfile_stream_id = 1;
std::unordered_map<uint32_t, std::unique_ptr<std::fstream>> g_cxx_files;

void init_sgx_cxxfile() {
  std::lock_guard<std::mutex> lock(g_cxx_files_mutex);
  g_cxxfile_stream_id = 1;
  for (auto &kv : g_cxx_files) {
    kv.second->close();
  }
  g_cxx_files.clear();
}

void shutdown_sgx_cxxfile() {
  std::lock_guard<std::mutex> lock(g_cxx_files_mutex);
  for (auto &kv : g_cxx_files) {
    kv.second->close();
  }
  g_cxx_files.clear();
}
} // namespace ypc

uint32_t fopen_ocall(const char *filename, size_t len, uint32_t mode) {
  if (filename == nullptr || len == 0) {
    return 0;
  }
  try {
    const std::string raw_name(filename, len);
    std::string fname;
    if (!ypc::resolve_sandbox_file_path(raw_name, fname)) {
      LOG(ERROR) << "rejected unsafe fopen_ocall path: " << raw_name;
      return 0;
    }

    auto m = static_cast<std::ios_base::openmode>(0);
    if ((mode & ypc::ios_base::app) != 0) {
      m |= std::ios_base::app;
    }
    if ((mode & ypc::ios_base::ate) != 0) {
      m |= std::ios_base::ate;
    }
    if ((mode & ypc::ios_base::binary) != 0) {
      m |= std::ios_base::binary;
    }
    if ((mode & ypc::ios_base::in) != 0) {
      m |= std::ios_base::in;
    }
    if ((mode & ypc::ios_base::out) != 0) {
      m |= std::ios_base::out;
    }
    if ((mode & ypc::ios_base::trunc) != 0) {
      m |= std::ios_base::trunc;
    }

    std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
    if (ypc::g_cxx_files.size() >= ypc::kMaxOpenCxxFiles) {
      LOG(ERROR) << "fopen_ocall reached open file limit";
      return 0;
    }

    std::unique_ptr<std::fstream> stream(new std::fstream());
    stream->open(fname, m);
    if (!stream->is_open()) {
      LOG(ERROR) << "open " << fname << " failed: " << strerror(errno);
      return 0;
    }

    uint32_t cur_id = ypc::g_cxxfile_stream_id++;
    if (cur_id == 0) {
      cur_id = ypc::g_cxxfile_stream_id++;
    }
    ypc::g_cxx_files.insert(std::make_pair(cur_id, std::move(stream)));
    return cur_id;
  } catch (const std::exception &e) {
    LOG(ERROR) << "failed to open file: " << e.what();
    return 0;
  } catch (...) {
    return 0;
  }
}

void fclose_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->close();
  ypc::g_cxx_files.erase(it);
}

void fflush_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->flush();
}

void fread_ocall(void *ptr, size_t size, uint32_t stream) {
  const auto max_streamsize =
      static_cast<size_t>(std::numeric_limits<std::streamsize>::max());
  if ((ptr == nullptr && size > 0) || size > max_streamsize) {
    return;
  }
  if (ptr != nullptr && size > 0) {
    std::memset(ptr, 0, size);
  }
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->read(static_cast<char *>(ptr), static_cast<std::streamsize>(size));
}

void fwrite_ocall(const void *ptr, size_t size, uint32_t stream) {
  const auto max_streamsize =
      static_cast<size_t>(std::numeric_limits<std::streamsize>::max());
  if ((ptr == nullptr && size > 0) || size > max_streamsize) {
    return;
  }
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->write(static_cast<const char *>(ptr),
                    static_cast<std::streamsize>(size));
}

void fseekg_ocall(uint32_t stream, int64_t offset, uint8_t dir) {
  std::ios_base::seekdir d = std::ios_base::beg;
  if (dir == ypc::ios_base::beg) {
    d = std::ios_base::beg;
  } else if (dir == ypc::ios_base::end) {
    d = std::ios_base::end;
  } else if (dir == ypc::ios_base::cur) {
    d = std::ios_base::cur;
  } else {
    LOG(ERROR) << "invalid ypc::ios_base_dir " << static_cast<uint32_t>(dir);
    return;
  }
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->seekg(static_cast<std::fstream::off_type>(offset), d);
}

int64_t ftellg_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return -1;
  }
  return static_cast<int64_t>(it->second->tellg());
}

void fseekp_ocall(uint32_t stream, int64_t offset, uint8_t dir) {
  std::ios_base::seekdir d = std::ios_base::beg;
  if (dir == ypc::ios_base::beg) {
    d = std::ios_base::beg;
  } else if (dir == ypc::ios_base::end) {
    d = std::ios_base::end;
  } else if (dir == ypc::ios_base::cur) {
    d = std::ios_base::cur;
  } else {
    LOG(ERROR) << "invalid ypc::ios_base_dir " << static_cast<uint32_t>(dir);
    return;
  }
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->seekp(static_cast<std::fstream::off_type>(offset), d);
}

int64_t ftellp_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return -1;
  }
  return static_cast<int64_t>(it->second->tellp());
}

uint8_t feof_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return 1;
  }
  return static_cast<uint8_t>(it->second->eof());
}

uint8_t fgood_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return 0;
  }
  return static_cast<uint8_t>(it->second->good());
}

uint8_t ffail_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return 1;
  }
  return static_cast<uint8_t>(it->second->fail());
}

uint8_t fbad_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return 1;
  }
  return static_cast<uint8_t>(it->second->bad());
}

void clear_ocall(uint32_t stream) {
  std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
  auto it = ypc::g_cxx_files.find(stream);
  if (it == ypc::g_cxx_files.end()) {
    return;
  }
  it->second->clear();
}
