#include "ypc/core/sgx/util/cxxfile_bridge.h"
#include "ypc/core/byte.h"
#include "ypc/core/sgx/util/util.h"
#include "ypc/core_t/util/file_openmode.h"
#include "ypc/core_t/util/fpos.h"
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <glog/logging.h>
#include <limits>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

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

struct cxxfile_entry {
  std::mutex mutex;
  std::fstream stream;
};

std::mutex g_cxx_files_mutex;
uint32_t g_cxxfile_stream_id = 1;
std::unordered_map<uint32_t, std::shared_ptr<cxxfile_entry>> g_cxx_files;

std::shared_ptr<cxxfile_entry> lookup_cxxfile(uint32_t stream) {
  std::lock_guard<std::mutex> lock(g_cxx_files_mutex);
  auto it = g_cxx_files.find(stream);
  if (it == g_cxx_files.end()) {
    return nullptr;
  }
  return it->second;
}

bool resolve_sandbox_file_path(const std::string &raw_name,
                               std::string &resolved) {
  if (raw_name.empty() || raw_name.size() > 4096 ||
      raw_name.find('\0') != std::string::npos ||
      raw_name.find('\\') != std::string::npos) {
    return false;
  }
  std::string raw_base = get_sgx_file_dir_copy();
  if (raw_base.empty()) {
    const char *env_dir = std::getenv("YPC_SGX_FILE_DIR");
    raw_base =
        (env_dir != nullptr && env_dir[0] != '\0') ? std::string(env_dir) : ".";
  }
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
    const bool is_last = (slash == std::string::npos);
    const std::string segment = is_last ? rel_name.substr(pos)
                                        : rel_name.substr(pos, slash - pos);
    if (segment.empty() || segment == "." || segment == "..") {
      return false;
    }
    current.push_back('/');
    current += segment;
    struct stat st = {};
    if (::lstat(current.c_str(), &st) == 0) {
      if (S_ISLNK(st.st_mode)) {
        return false;
      }
      if (!is_last && !S_ISDIR(st.st_mode)) {
        return false;
      }
      if (is_last && !S_ISREG(st.st_mode)) {
        return false;
      }
    }
    if (is_last) {
      break;
    }
    pos = slash + 1;
  }
  resolved = current;
  return true;
}

void close_all_cxxfiles(bool reset_id) {
  std::vector<std::shared_ptr<cxxfile_entry>> to_close;
  {
    std::lock_guard<std::mutex> lock(g_cxx_files_mutex);
    if (reset_id) {
      g_cxxfile_stream_id = 1;
    }
    to_close.reserve(g_cxx_files.size());
    for (auto &kv : g_cxx_files) {
      to_close.push_back(std::move(kv.second));
    }
    g_cxx_files.clear();
  }
  for (auto &entry : to_close) {
    if (entry) {
      std::lock_guard<std::mutex> slock(entry->mutex);
      entry->stream.close();
    }
  }
}
} // namespace

void init_sgx_cxxfile() { close_all_cxxfiles(true); }

void shutdown_sgx_cxxfile() { close_all_cxxfiles(false); }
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

    {
      std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
      if (ypc::g_cxx_files.size() >= ypc::kMaxOpenCxxFiles) {
        LOG(ERROR) << "fopen_ocall reached open file limit";
        return 0;
      }
    }

    auto entry = std::make_shared<ypc::cxxfile_entry>();
    entry->stream.open(fname, m);
    if (!entry->stream.is_open()) {
      LOG(ERROR) << "open " << fname << " failed: " << std::strerror(errno);
      return 0;
    }

    {
      std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
      if (ypc::g_cxx_files.size() >= ypc::kMaxOpenCxxFiles) {
        LOG(ERROR) << "fopen_ocall reached open file limit";
      } else {
        for (size_t attempt = 0; attempt <= ypc::kMaxOpenCxxFiles + 1;
             ++attempt) {
          if (ypc::g_cxxfile_stream_id == 0) {
            ypc::g_cxxfile_stream_id = 1;
          }
          const uint32_t candidate = ypc::g_cxxfile_stream_id++;
          if (ypc::g_cxx_files.find(candidate) == ypc::g_cxx_files.end()) {
            ypc::g_cxx_files.emplace(candidate, std::move(entry));
            return candidate;
          }
        }
      }
    }
    entry->stream.close();
    return 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "failed to open file: " << e.what();
    return 0;
  } catch (...) {
    return 0;
  }
}

void fclose_ocall(uint32_t stream) {
  std::shared_ptr<ypc::cxxfile_entry> entry;
  {
    std::lock_guard<std::mutex> lock(ypc::g_cxx_files_mutex);
    auto it = ypc::g_cxx_files.find(stream);
    if (it == ypc::g_cxx_files.end()) {
      return;
    }
    entry = std::move(it->second);
    ypc::g_cxx_files.erase(it);
  }
  if (entry) {
    std::lock_guard<std::mutex> slock(entry->mutex);
    entry->stream.close();
  }
}

void fflush_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  entry->stream.flush();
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
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  entry->stream.read(static_cast<char *>(ptr),
                     static_cast<std::streamsize>(size));
}

void fwrite_ocall(const void *ptr, size_t size, uint32_t stream) {
  const auto max_streamsize =
      static_cast<size_t>(std::numeric_limits<std::streamsize>::max());
  if ((ptr == nullptr && size > 0) || size > max_streamsize) {
    return;
  }
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  entry->stream.write(static_cast<const char *>(ptr),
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
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  entry->stream.seekg(static_cast<std::fstream::off_type>(offset), d);
}

int64_t ftellg_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return -1;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  return static_cast<int64_t>(entry->stream.tellg());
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
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  entry->stream.seekp(static_cast<std::fstream::off_type>(offset), d);
}

int64_t ftellp_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return -1;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  return static_cast<int64_t>(entry->stream.tellp());
}

uint8_t feof_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return 1;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  return static_cast<uint8_t>(entry->stream.eof());
}

uint8_t fgood_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return 0;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  return static_cast<uint8_t>(entry->stream.good());
}

uint8_t ffail_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return 1;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  return static_cast<uint8_t>(entry->stream.fail());
}

uint8_t fbad_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return 1;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  return static_cast<uint8_t>(entry->stream.bad());
}

void clear_ocall(uint32_t stream) {
  auto entry = ypc::lookup_cxxfile(stream);
  if (!entry) {
    return;
  }
  std::lock_guard<std::mutex> slock(entry->mutex);
  entry->stream.clear();
}
