#include "parser_registry.h"

#include <algorithm>
#include <boost/filesystem.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <memory>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace fid {
namespace {

namespace fs = boost::filesystem;
namespace pt = boost::property_tree;

class scoped_descriptor final {
public:
  explicit scoped_descriptor(int descriptor) : descriptor_(descriptor) {}
  scoped_descriptor(const scoped_descriptor &) = delete;
  scoped_descriptor &operator=(const scoped_descriptor &) = delete;
  scoped_descriptor(scoped_descriptor &&) = delete;
  scoped_descriptor &operator=(scoped_descriptor &&) = delete;
  ~scoped_descriptor() {
    if (descriptor_ >= 0) {
      (void)::close(descriptor_);
    }
  }
  int get() const noexcept { return descriptor_; }

private:
  int descriptor_;
};

struct bio_deleter {
  void operator()(BIO *bio) const {
    if (bio != nullptr) {
      BIO_free(bio);
    }
  }
};

struct pkey_deleter {
  void operator()(EVP_PKEY *key) const {
    if (key != nullptr) {
      EVP_PKEY_free(key);
    }
  }
};

struct md_ctx_deleter {
  void operator()(EVP_MD_CTX *ctx) const {
    if (ctx != nullptr) {
      EVP_MD_CTX_free(ctx);
    }
  }
};

struct sgx_sigstruct_info {
  std::string mrenclave;
  std::string mrsigner;
  uint64_t attributes_flags = 0;
  uint16_t isv_prod_id = 0;
  uint16_t isv_svn = 0;
};

std::string read_bounded_fd(int descriptor, const std::string &path,
                            size_t max_bytes, const char *label) {
  std::string result;
  char buffer[16 * 1024];
  off_t offset = 0;
  while (true) {
    const ssize_t count = ::pread(descriptor, buffer, sizeof(buffer), offset);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count < 0) {
      throw std::runtime_error(std::string("cannot read ") + label + " '" +
                               path + "': " + std::strerror(errno));
    }
    if (count == 0) {
      break;
    }
    if (result.size() + static_cast<size_t>(count) > max_bytes) {
      throw std::runtime_error(path + ": " + label + " exceeds size limit");
    }
    result.append(buffer, static_cast<size_t>(count));
    offset += count;
  }
  return result;
}

void pread_exact(int descriptor, void *buf, size_t size, off_t offset,
                 const std::string &path) {
  auto *out = static_cast<uint8_t *>(buf);
  size_t done = 0;
  while (done < size) {
    const ssize_t count = ::pread(descriptor, out + done, size - done,
                                  offset + static_cast<off_t>(done));
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      throw std::runtime_error("cannot read SGX metadata from '" + path + "'");
    }
    done += static_cast<size_t>(count);
  }
}

uint16_t read_u16_le(const uint8_t *p) {
  return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                               (static_cast<uint16_t>(p[1]) << 8U));
}

uint32_t read_u32_le(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8U) |
         (static_cast<uint32_t>(p[2]) << 16U) |
         (static_cast<uint32_t>(p[3]) << 24U);
}

uint64_t read_u64_le(const uint8_t *p) {
  return static_cast<uint64_t>(read_u32_le(p)) |
         (static_cast<uint64_t>(read_u32_le(p + 4)) << 32U);
}

std::string hex_encode(const uint8_t *data, size_t len) {
  std::ostringstream result;
  result << std::hex << std::setfill('0');
  for (size_t i = 0; i < len; ++i) {
    result << std::setw(2) << static_cast<unsigned int>(data[i]);
  }
  return result.str();
}

sgx_sigstruct_info parse_sigstruct_from_fd(int descriptor,
                                           const std::string &path) {
  struct stat st = {};
  if (::fstat(descriptor, &st) != 0 || st.st_size < 64) {
    throw std::runtime_error("invalid signed enclave size: " + path);
  }
  const auto file_size = static_cast<uint64_t>(st.st_size);

  uint8_t ehdr[64] = {};
  pread_exact(descriptor, ehdr, sizeof(ehdr), 0, path);
  if (ehdr[0] != 0x7f || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F' ||
      ehdr[4] != 2 || ehdr[5] != 1) {
    throw std::runtime_error("signed enclave is not a 64-bit little-endian ELF: " +
                             path);
  }
  const uint64_t e_shoff = read_u64_le(ehdr + 40);
  const uint16_t e_shentsize = read_u16_le(ehdr + 58);
  const uint16_t e_shnum = read_u16_le(ehdr + 60);
  const uint16_t e_shstrndx = read_u16_le(ehdr + 62);
  if (e_shentsize < 64 || e_shnum == 0 || e_shstrndx >= e_shnum ||
      e_shoff > file_size ||
      static_cast<uint64_t>(e_shnum) * e_shentsize > file_size - e_shoff) {
    throw std::runtime_error("malformed ELF section table in signed enclave: " +
                             path);
  }

  uint8_t shstr_hdr[64] = {};
  pread_exact(descriptor, shstr_hdr, sizeof(shstr_hdr),
              static_cast<off_t>(e_shoff +
                                 static_cast<uint64_t>(e_shstrndx) * e_shentsize),
              path);
  const uint64_t shstr_off = read_u64_le(shstr_hdr + 24);
  const uint64_t shstr_size = read_u64_le(shstr_hdr + 32);
  if (shstr_size == 0 || shstr_size > 1024u * 1024u || shstr_off > file_size ||
      shstr_size > file_size - shstr_off) {
    throw std::runtime_error("invalid ELF string table in signed enclave: " +
                             path);
  }
  std::vector<char> shstr(static_cast<size_t>(shstr_size), '\0');
  pread_exact(descriptor, shstr.data(), shstr.size(),
              static_cast<off_t>(shstr_off), path);

  uint64_t note_off = 0;
  uint64_t note_size = 0;
  bool found_note = false;
  for (uint16_t i = 0; i < e_shnum; ++i) {
    uint8_t shdr[64] = {};
    pread_exact(descriptor, shdr, sizeof(shdr),
                static_cast<off_t>(e_shoff +
                                   static_cast<uint64_t>(i) * e_shentsize),
                path);
    const uint32_t name_off = read_u32_le(shdr);
    if (name_off >= shstr.size()) {
      continue;
    }
    const char *sec_name = shstr.data() + name_off;
    const size_t max_name_len = shstr.size() - name_off;
    if (::strnlen(sec_name, max_name_len) == std::strlen(".note.sgxmeta") &&
        std::memcmp(sec_name, ".note.sgxmeta", std::strlen(".note.sgxmeta")) ==
            0) {
      note_off = read_u64_le(shdr + 24);
      note_size = read_u64_le(shdr + 32);
      found_note = true;
      break;
    }
  }
  if (!found_note || note_size < 1808 || note_size > 1024u * 1024u ||
      note_off > file_size || note_size > file_size - note_off) {
    throw std::runtime_error("missing or invalid .note.sgxmeta in signed enclave: " +
                             path);
  }

  std::vector<uint8_t> note(static_cast<size_t>(note_size), 0);
  pread_exact(descriptor, note.data(), note.size(),
              static_cast<off_t>(note_off), path);

  static const uint8_t kSigHeader[12] = {0x06, 0x00, 0x00, 0x00, 0xe1, 0x00,
                                         0x00, 0x00, 0x00, 0x00, 0x01, 0x00};
  size_t css_offset = note.size();
  for (size_t pos = 0; pos + 1808 <= note.size(); ++pos) {
    if (std::memcmp(note.data() + pos, kSigHeader, sizeof(kSigHeader)) == 0) {
      css_offset = pos;
      break;
    }
  }
  if (css_offset + 1808 > note.size()) {
    throw std::runtime_error("SGX SIGSTRUCT header missing in signed enclave: " +
                             path);
  }

  const uint8_t *css = note.data() + css_offset;
  // css_key_t modulus (384 bytes) at offset 128; SHA-256(modulus) == MRSIGNER
  uint8_t mrsigner_digest[SHA256_DIGEST_LENGTH] = {};
  if (SHA256(css + 128, 384, mrsigner_digest) == nullptr) {
    throw std::runtime_error("failed to compute MRSIGNER SHA-256");
  }
  const uint8_t *body = css + 900;
  sgx_sigstruct_info info;
  info.mrsigner = hex_encode(mrsigner_digest, sizeof(mrsigner_digest));
  info.attributes_flags = read_u64_le(body + 28);
  info.mrenclave = hex_encode(body + 60, 32);
  info.isv_prod_id = read_u16_le(body + 124);
  info.isv_svn = read_u16_le(body + 126);
  return info;
}

std::string required_string(const pt::ptree &tree, const char *name,
                            const std::string &fragment) {
  const auto value = tree.get_optional<std::string>(name);
  if (!value || value->empty()) {
    throw std::runtime_error(fragment + ": missing non-empty field '" + name +
                             "'");
  }
  return *value;
}

std::string first_string(const pt::ptree &tree,
                         const std::vector<std::string> &names) {
  for (const auto &name : names) {
    const auto value = tree.get_optional<std::string>(name);
    if (value && !value->empty()) {
      return *value;
    }
  }
  return std::string();
}

void require_unique_object_keys(const pt::ptree &tree,
                                const std::string &fragment) {
  std::map<std::string, size_t> counts;
  for (const auto &field : tree) {
    if (field.first.empty()) {
      throw std::runtime_error(fragment +
                               ": registry root must be a JSON object");
    }
    if (++counts[field.first] != 1) {
      throw std::runtime_error(fragment + ": duplicate field '" + field.first +
                               "'");
    }
  }
}

std::string resolve_library(const std::string &fragment,
                            const std::string &relative) {
  const fs::path path(relative);
  if (path.is_absolute()) {
    throw std::runtime_error(fragment +
                             ": module library path must be relative");
  }
  return fs::absolute(fs::path(fragment).parent_path() / path).string();
}

std::string bytes_hex(const ypc::bytes &value) {
  std::ostringstream stream;
  stream << value;
  return normalize_hex(stream.str());
}

bool is_hex_string(const std::string &value, size_t expected_size) {
  return value.size() == expected_size &&
         std::all_of(value.begin(), value.end(), [](char character) {
           return std::isxdigit(static_cast<unsigned char>(character)) != 0;
         });
}

bool has_untrusted_write_permissions(
    const struct stat &status, bool allow_effective_group_write = false) {
  if ((status.st_mode & S_IWOTH) != 0) {
    return true;
  }
  return (status.st_mode & S_IWGRP) != 0 &&
         (!allow_effective_group_write || status.st_gid != ::getegid());
}

void require_trusted_directory(const std::string &path) {
  struct stat status = {};
  if (::lstat(path.c_str(), &status) != 0 || S_ISLNK(status.st_mode) ||
      !S_ISDIR(status.st_mode) || has_untrusted_write_permissions(status) ||
      (status.st_uid != 0 && status.st_uid != ::geteuid())) {
    throw std::runtime_error(
        "parser registry directory has an untrusted owner or permissions: " +
        path);
  }
}

} // namespace

std::string normalize_hex(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](char character) {
    return static_cast<char>(
        std::tolower(static_cast<unsigned char>(character)));
  });
  if (value.compare(0, 7, "sha256:") == 0) {
    value.erase(0, 7);
  }
  if (value.compare(0, 2, "0x") == 0) {
    value.erase(0, 2);
  }

  std::string result;
  result.reserve(value.size());
  for (char character : value) {
    if (std::isspace(static_cast<unsigned char>(character)) == 0 &&
        character != ':') {
      result.push_back(character);
    }
  }
  return result;
}

bool valid_module_id(const std::string &value) {
  if (value.empty() || value.size() > 128 ||
      value.find(".so") != std::string::npos ||
      value.find('/') != std::string::npos ||
      value.find(static_cast<char>(92)) != std::string::npos) {
    return false;
  }
  for (char character : value) {
    const auto byte = static_cast<unsigned char>(character);
    if (!((std::isalnum(byte) != 0) || character == '.' || character == '_' ||
          character == '-')) {
      return false;
    }
  }
  return true;
}

void parser_registry::set_trusted_pubkey_file(const std::string &pubkey_path) {
  if (pubkey_path.empty()) {
    m_trusted_pubkey_path.clear();
    return;
  }
  require_trusted_file(pubkey_path, "parser registry public key");
  m_trusted_pubkey_path = pubkey_path;
}

void parser_registry::require_trusted_fd(int descriptor,
                                         const char *description,
                                         bool allow_effective_group_write) {
  struct stat status = {};
  if (::fstat(descriptor, &status) != 0) {
    throw std::runtime_error(std::string("cannot fstat ") + description +
                             ": " + std::strerror(errno));
  }
  if (!S_ISREG(status.st_mode) ||
      has_untrusted_write_permissions(status, allow_effective_group_write) ||
      (status.st_uid != 0 && status.st_uid != ::geteuid())) {
    throw std::runtime_error(std::string(description) +
                             " has an untrusted owner or permissions");
  }
}

void parser_registry::require_trusted_file(
    const std::string &path, const char *description,
    bool allow_effective_group_write) {
  struct stat status = {};
  if (::lstat(path.c_str(), &status) != 0) {
    throw std::runtime_error(std::string("cannot stat ") + description + " '" +
                             path + "': " + std::strerror(errno));
  }
  if (S_ISLNK(status.st_mode) || !S_ISREG(status.st_mode)) {
    throw std::runtime_error(std::string(description) +
                             " must be a regular non-symlink file: " + path);
  }
  if (has_untrusted_write_permissions(status, allow_effective_group_write) ||
      (status.st_uid != 0 && status.st_uid != ::geteuid())) {
    throw std::runtime_error(std::string(description) +
                             " has an untrusted owner or permissions: " + path);
  }
}

std::string parser_registry::sha256_fd(int descriptor) {
  SHA256_CTX context;
  if (SHA256_Init(&context) != 1) {
    throw std::runtime_error("cannot initialize SHA-256");
  }

  char buffer[64 * 1024];
  off_t offset = 0;
  while (true) {
    const ssize_t count = ::pread(descriptor, buffer, sizeof(buffer), offset);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count < 0) {
      throw std::runtime_error(std::string("cannot read file for SHA-256: ") +
                               std::strerror(errno));
    }
    if (count == 0) {
      break;
    }
    if (SHA256_Update(&context, buffer, static_cast<size_t>(count)) != 1) {
      throw std::runtime_error("cannot update SHA-256");
    }
    offset += count;
  }

  unsigned char digest[SHA256_DIGEST_LENGTH];
  if (SHA256_Final(digest, &context) != 1) {
    throw std::runtime_error("cannot finalize SHA-256");
  }
  return hex_encode(digest, sizeof(digest));
}

std::string parser_registry::sha256_file(const std::string &path) {
  const int descriptor =
      ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (descriptor < 0) {
    throw std::runtime_error("cannot open file for SHA-256 '" + path +
                             "': " + std::strerror(errno));
  }
  scoped_descriptor file(descriptor);
  return sha256_fd(file.get());
}

void parser_registry::verify_fragment_signature(
    const std::string &fragment_path, const std::string &contents) const {
  if (m_trusted_pubkey_path.empty()) {
    return;
  }

  const int key_fd = ::open(m_trusted_pubkey_path.c_str(),
                            O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (key_fd < 0) {
    throw std::runtime_error("cannot open trusted registry public key '" +
                             m_trusted_pubkey_path + "': " +
                             std::strerror(errno));
  }
  scoped_descriptor key_file(key_fd);
  require_trusted_fd(key_file.get(), "parser registry public key");
  const std::string pem = read_bounded_fd(
      key_file.get(), m_trusted_pubkey_path, 64u * 1024u, "registry public key");

  std::unique_ptr<BIO, bio_deleter> bio(
      BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())));
  if (!bio) {
    throw std::runtime_error("cannot allocate BIO for registry public key");
  }
  std::unique_ptr<EVP_PKEY, pkey_deleter> pkey(
      PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr));
  if (!pkey) {
    throw std::runtime_error("cannot parse PEM public key '" +
                             m_trusted_pubkey_path + "'");
  }

  const std::string sig_path = fragment_path + ".sig";
  const int sig_fd =
      ::open(sig_path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (sig_fd < 0) {
    throw std::runtime_error("missing required registry signature file '" +
                             sig_path + "'");
  }
  scoped_descriptor sig_file(sig_fd);
  require_trusted_fd(sig_file.get(), "registry signature");
  const std::string signature =
      read_bounded_fd(sig_file.get(), sig_path, 16u * 1024u, "registry signature");
  if (signature.empty()) {
    throw std::runtime_error("empty registry signature file '" + sig_path + "'");
  }

  std::unique_ptr<EVP_MD_CTX, md_ctx_deleter> md_ctx(EVP_MD_CTX_new());
  if (!md_ctx) {
    throw std::runtime_error("cannot allocate EVP_MD_CTX");
  }
  const int key_type = EVP_PKEY_base_id(pkey.get());
  const EVP_MD *md = EVP_sha256();
#ifdef EVP_PKEY_ED25519
  if (key_type == EVP_PKEY_ED25519) {
    md = nullptr;
  }
#endif
#ifdef EVP_PKEY_ED448
  if (key_type == EVP_PKEY_ED448) {
    md = nullptr;
  }
#endif
  if (EVP_DigestVerifyInit(md_ctx.get(), nullptr, md, nullptr, pkey.get()) != 1) {
    throw std::runtime_error("cannot initialize registry signature verifier");
  }
  const int verified = EVP_DigestVerify(
      md_ctx.get(), reinterpret_cast<const unsigned char *>(signature.data()),
      signature.size(),
      reinterpret_cast<const unsigned char *>(contents.data()), contents.size());
  if (verified != 1) {
    throw std::runtime_error("registry fragment signature verification failed: " +
                             fragment_path);
  }
}

void parser_registry::load(const std::vector<std::string> &directories) {
  if (directories.empty()) {
    throw std::runtime_error("no parser registry directory configured");
  }

  for (const auto &directory : directories) {
    const fs::path path(directory);
    if (!fs::exists(path) || !fs::is_directory(path)) {
      throw std::runtime_error("parser registry directory does not exist: " +
                               directory);
    }
    require_trusted_directory(directory);

    std::vector<std::string> fragments;
    for (fs::directory_iterator iterator(path), end; iterator != end;
         ++iterator) {
      if (fs::is_regular_file(iterator->status()) &&
          iterator->path().extension() == ".json") {
        fragments.push_back(iterator->path().string());
      }
    }
    std::sort(fragments.begin(), fragments.end());
    for (const auto &fragment : fragments) {
      load_fragment(fragment);
    }
  }

  for (const auto &entry : m_enclaves_by_sha256) {
    const auto module = m_modules.find(entry.second.module_id);
    if (module == m_modules.end()) {
      throw std::runtime_error(
          entry.second.fragment_path +
          ": enclave references an unknown parser module '" +
          entry.second.module_id + "'");
    }
    if (module->second.edl_fingerprint != entry.second.edl_fingerprint) {
      throw std::runtime_error(
          entry.second.fragment_path +
          ": enclave EDL fingerprint conflicts with its parser module");
    }
  }
}

void parser_registry::load_fragment(const std::string &path) {
  const int descriptor =
      ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (descriptor < 0) {
    throw std::runtime_error("cannot open registry fragment '" + path +
                             "': " + std::strerror(errno));
  }
  scoped_descriptor fragment(descriptor);
  require_trusted_fd(fragment.get(), "registry fragment");
  const std::string contents =
      read_bounded_fd(fragment.get(), path, 1024u * 1024u, "registry fragment");
  verify_fragment_signature(path, contents);

  pt::ptree tree;
  try {
    std::istringstream stream(contents);
    pt::read_json(stream, tree);
  } catch (const std::exception &error) {
    throw std::runtime_error(path +
                             ": malformed registry fragment: " + error.what());
  }
  require_unique_object_keys(tree, path);
  if (tree.get<uint32_t>("schema_version", 0) != 1) {
    throw std::runtime_error(path + ": unsupported registry schema_version");
  }

  const std::string type = required_string(tree, "type", path);
  if (type == "parser_module") {
    parser_module_record record;
    record.fragment_path = path;
    record.module_id = required_string(tree, "module_id", path);
    record.abi_major = tree.get<uint32_t>("abi_major");
    record.abi_minor = tree.get<uint32_t>("abi_minor", 0);
    record.edl_fingerprint =
        normalize_hex(required_string(tree, "edl_fingerprint", path));
    const std::string library =
        first_string(tree, {"relative_library_path", "library"});
    record.library_sha256 =
        normalize_hex(required_string(tree, "library_sha256", path));

    if (!valid_module_id(record.module_id)) {
      throw std::runtime_error(path + ": invalid module_id");
    }
    if (!is_hex_string(record.edl_fingerprint, SHA256_DIGEST_LENGTH * 2)) {
      throw std::runtime_error(path + ": invalid EDL fingerprint");
    }
    if (library.empty()) {
      throw std::runtime_error(path + ": missing relative_library_path");
    }
    if (!is_hex_string(record.library_sha256, SHA256_DIGEST_LENGTH * 2)) {
      throw std::runtime_error(path + ": invalid library SHA-256");
    }
    record.library_path = resolve_library(path, library);

    if (!m_modules.emplace(record.module_id, record).second) {
      throw std::runtime_error(path + ": duplicate module_id '" +
                               record.module_id + "'");
    }
    return;
  }

  if (type == "parser_enclave") {
    parser_enclave_record record;
    record.fragment_path = path;
    record.module_id = required_string(tree, "module_id", path);
    record.edl_fingerprint =
        normalize_hex(required_string(tree, "edl_fingerprint", path));
    record.enclave_sha256 =
        normalize_hex(required_string(tree, "signed_file_sha256", path));
    record.mrenclave = normalize_hex(required_string(tree, "mrenclave", path));

    const auto opt_mrsigner = tree.get_optional<std::string>("mrsigner");
    if (opt_mrsigner && !opt_mrsigner->empty()) {
      record.mrsigner = normalize_hex(*opt_mrsigner);
      if (!is_hex_string(record.mrsigner, 64)) {
        throw std::runtime_error(path + ": invalid mrsigner");
      }
      record.has_mrsigner = true;
    }
    if (tree.find("isv_prod_id") != tree.not_found()) {
      const auto raw_prod = tree.get<std::string>("isv_prod_id");
      char *endptr = nullptr;
      errno = 0;
      const unsigned long val = std::strtoul(raw_prod.c_str(), &endptr, 10);
      if (raw_prod.empty() || errno != 0 || endptr == nullptr ||
          *endptr != '\0' || val > 0xFFFFul) {
        throw std::runtime_error(path + ": invalid isv_prod_id '" + raw_prod +
                                 "'");
      }
      record.isv_prod_id = static_cast<uint16_t>(val);
      record.has_prod_id = true;
    }
    if (tree.find("isv_svn") != tree.not_found()) {
      const auto raw_svn = tree.get<std::string>("isv_svn");
      char *endptr = nullptr;
      errno = 0;
      const unsigned long val = std::strtoul(raw_svn.c_str(), &endptr, 10);
      if (raw_svn.empty() || errno != 0 || endptr == nullptr ||
          *endptr != '\0' || val > 0xFFFFul) {
        throw std::runtime_error(path + ": invalid isv_svn '" + raw_svn + "'");
      }
      record.isv_svn = static_cast<uint16_t>(val);
      record.has_isv_svn = true;
    }

    if (!valid_module_id(record.module_id)) {
      throw std::runtime_error(path + ": invalid module_id");
    }
    if (!is_hex_string(record.edl_fingerprint, SHA256_DIGEST_LENGTH * 2)) {
      throw std::runtime_error(path + ": invalid EDL fingerprint");
    }
    if (!is_hex_string(record.enclave_sha256, SHA256_DIGEST_LENGTH * 2) ||
        !is_hex_string(record.mrenclave, 64)) {
      throw std::runtime_error(path + ": invalid enclave SHA-256 or MRENCLAVE");
    }
    if (!m_enclaves_by_sha256.emplace(record.enclave_sha256, record).second) {
      throw std::runtime_error(path + ": duplicate signed enclave SHA-256");
    }
    return;
  }

  throw std::runtime_error(path + ": unknown fragment type '" + type + "'");
}

parser_registry_selection
parser_registry::select(const std::string &module_id,
                        const std::string &enclave_path,
                        const ypc::bytes &expected_mrenclave) const {
  if (!valid_module_id(module_id)) {
    throw std::runtime_error("invalid parser module ID: " + module_id);
  }
  const auto module = m_modules.find(module_id);
  if (module == m_modules.end()) {
    throw std::runtime_error("unknown parser module ID: " + module_id);
  }

  require_trusted_file(module->second.library_path, "parser module", true);
  if (sha256_file(module->second.library_path) !=
      module->second.library_sha256) {
    throw std::runtime_error("parser module SHA-256 mismatch: " +
                             module->second.library_path);
  }

  require_trusted_file(enclave_path, "signed enclave", true);
  const std::string canonical_enclave = fs::canonical(enclave_path).string();
  const int enclave_fd =
      ::open(canonical_enclave.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (enclave_fd < 0) {
    throw std::runtime_error("cannot open signed enclave '" +
                             canonical_enclave + "': " + std::strerror(errno));
  }
  scoped_descriptor enclave_file(enclave_fd);
  require_trusted_fd(enclave_file.get(), "signed enclave", true);
  const std::string enclave_sha256 = sha256_fd(enclave_file.get());

  const auto enclave = m_enclaves_by_sha256.find(enclave_sha256);
  if (enclave == m_enclaves_by_sha256.end()) {
    throw std::runtime_error("signed enclave is not registered: " +
                             canonical_enclave + " (sha256=" +
                             enclave_sha256 + ")");
  }
  if (enclave->second.module_id != module_id) {
    throw std::runtime_error("signed enclave is registered for module '" +
                             enclave->second.module_id + "', not '" +
                             module_id + "'");
  }
  if (enclave->second.edl_fingerprint != module->second.edl_fingerprint) {
    throw std::runtime_error(
        "EDL fingerprint mismatch between module and signed enclave");
  }

  const std::string expected = bytes_hex(expected_mrenclave);
  if (!is_hex_string(expected, 64) || expected != enclave->second.mrenclave) {
    throw std::runtime_error(
        "task parser_enclave_hash does not match registered MRENCLAVE");
  }

  // Verify embedded SGX SIGSTRUCT directly from the same trusted fd
  const sgx_sigstruct_info sig_info =
      parse_sigstruct_from_fd(enclave_file.get(), canonical_enclave);
  if (sig_info.mrenclave != enclave->second.mrenclave) {
    throw std::runtime_error(
        "signed enclave SIGSTRUCT MRENCLAVE does not match registry");
  }
#ifdef NDEBUG
  if ((sig_info.attributes_flags & 0x2ULL) != 0ULL) {
    throw std::runtime_error(
        "refusing to load debug-mode SGX enclave in non-Debug build: " +
        canonical_enclave);
  }
#endif
  if (enclave->second.has_mrsigner &&
      sig_info.mrsigner != enclave->second.mrsigner) {
    throw std::runtime_error(
        "signed enclave SIGSTRUCT MRSIGNER does not match registry");
  }
  if (enclave->second.has_prod_id &&
      sig_info.isv_prod_id != enclave->second.isv_prod_id) {
    throw std::runtime_error(
        "signed enclave SIGSTRUCT ProdID does not match registry");
  }
  if (enclave->second.has_isv_svn &&
      sig_info.isv_svn < enclave->second.isv_svn) {
    throw std::runtime_error(
        "signed enclave SIGSTRUCT ISVSVN is lower than registered minimum");
  }

  parser_registry_selection selection;
  selection.module = module->second;
  selection.enclave = enclave->second;
  selection.enclave_path = canonical_enclave;
  return selection;
}

} // namespace fid
