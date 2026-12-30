#include "ypc/keymgr/common/util.h"
#include "ypc/core/byte.h"
#include <boost/filesystem.hpp>
#include <boost/format.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <cstring>
#include <sys/stat.h>

std::string create_dir_if_not_exist(const std::string &base,
                                    const std::string &dir) {
  boost::filesystem::path h(ypc::home_directory());
  h = h / boost::filesystem::path(base) / boost::filesystem::path(dir);
  if (!boost::filesystem::exists(h)) {
    bool t = boost::filesystem::create_directory(h);
    if (!t) {
      std::stringstream ss;
      ss << "Cannot create key directory " << h.generic_string();
      throw std::runtime_error(ss.str());
    }
  } else if (!boost::filesystem::is_directory(h)) {
    throw std::runtime_error(boost::str(
        boost::format("%1% is already exist, yet it's not a directory.") %
        h.generic_string()));
  }
  return h.generic_string();
}

uint32_t
write_key_pair_to_file(const std::string &filename,
                       const ypc::nt<ypc::bytes>::keymgr_key_package_t &key) {
  try {
    boost::property_tree::ptree pt;
    using ntt = ypc::nt<ypc::bytes>;
    pt.put("public_key", key.get<ntt::pkey>().as<ypc::hex_bytes>());
    pt.put("private_key", key.get<ntt::sealed_skey>().as<ypc::hex_bytes>());
    pt.put("user_id", key.get<ntt::user_id>());
    pt.put("timestamp", key.get<ntt::timestamp>());
    boost::property_tree::json_parser::write_json(filename, pt);
  } catch (const std::exception &e) {
    throw std::runtime_error(boost::str(
        boost::format("Write key pair to file failed! Error: %1%") % e.what()));
  }
  return 0;
}

uint32_t
read_key_pair_from_file(const std::string &filename,
                        ypc::nt<ypc::bytes>::keymgr_key_package_t &key) {
  try {
    boost::property_tree::ptree pt;
    boost::property_tree::json_parser::read_json(filename, pt);
    using ntt = ypc::nt<ypc::bytes>;
    auto b_pkey = pt.get<ypc::hex_bytes>("public_key").as<::ypc::bytes>();
    auto b_skey = pt.get<ypc::hex_bytes>("private_key").as<::ypc::bytes>();
    auto uid = pt.get<std::string>("user_id");
    auto ts = pt.get<uint64_t>("timestamp");
    key.set<ntt::pkey, ntt::sealed_skey, ntt::user_id, ntt::timestamp>(
        b_pkey, b_skey, uid, ts);
  } catch (const std::exception &e) {
    throw std::runtime_error(
        boost::str(boost::format("Read key pair from file failed! Error: %1%") %
                   e.what()));
  }
  return 0;
}

uint32_t ocall_load_key_pair(const char *key_path_name, uint32_t path_size,
                             uint8_t *public_key, uint32_t pkey_size,
                             uint8_t *sealed_private_key,
                             uint32_t sealed_size) {
  if (key_path_name == nullptr || path_size == 0 || public_key == nullptr ||
      pkey_size == 0 || sealed_private_key == nullptr || sealed_size == 0) {
    return 1;
  }
  try {
    const std::string _key_path(key_path_name, path_size);
    if (_key_path.find('/') != std::string::npos ||
        _key_path.find('\\') != std::string::npos ||
        _key_path.find("..") != std::string::npos ||
        _key_path.find('\0') != std::string::npos) {
      return 1;
    }
    const std::string key_dir = create_dir_if_not_exist(".", _key_path);
    if (!ypc::is_dir_exists(key_dir)) {
      return 1;
    }
    const ypc::bytes requested_pkey(public_key, pkey_size);
    auto pkey_hex = requested_pkey.as<ypc::hex_bytes>();
    if (pkey_hex.size() < PKEY_FILE_NAME_LENGTH) {
      return 1;
    }
    const std::string expected_name(
        reinterpret_cast<const char *>(pkey_hex.data()), PKEY_FILE_NAME_LENGTH);

    boost::filesystem::path target =
        boost::filesystem::path(key_dir) / boost::filesystem::path(expected_name);
    struct stat st = {};
    if (::lstat(target.c_str(), &st) != 0 || S_ISLNK(st.st_mode) ||
        !S_ISREG(st.st_mode)) {
      return 1;
    }

    using ntt = ypc::nt<ypc::bytes>;
    ntt::keymgr_key_package_t key;
    uint32_t ret = read_key_pair_from_file(target.generic_string(), key);
    if (ret != 0) {
      return ret;
    }
    if (key.get<ntt::pkey>() != requested_pkey) {
      return 1;
    }
    auto skey = key.get<ntt::sealed_skey>();
    if (skey.empty() || skey.size() != sealed_size) {
      return 1;
    }
    std::memcpy(sealed_private_key, skey.data(), skey.size());
    return 0;
  } catch (...) {
    return 1;
  }
}
