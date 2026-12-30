#include "ypc/common/crypto_prefix.h"
#include "ypc/common/limits.h"
#include "ypc/core/ntobject_file.h"
#include "ypc/core/privacy_data_reader.h"
#include "ypc/core/sealed_file.h"
#include "ypc/core/version.h"
#include "ypc/corecommon/blockfile/blockfile_v1.h"
#include "ypc/corecommon/blockfile/blockfile_v2.h"
#include "ypc/corecommon/crypto/gmssl.h"
#include "ypc/corecommon/crypto/stdeth.h"
#include "ypc/corecommon/nt_cols.h"

#define BOOST_TIMER_ENABLE_DEPRECATED
#include <boost/format.hpp>
#include <boost/program_options.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <cstring>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>

using stx_status = stbox::stx_status;
using namespace ypc;
using ntt = ypc::nt<ypc::bytes>;

namespace {
void secure_wipe(void *ptr, size_t len) {
  if (ptr == nullptr || len == 0) {
    return;
  }
  auto *p = static_cast<volatile uint8_t *>(ptr);
  for (size_t i = 0; i < len; ++i) {
    p[i] = 0;
  }
}
} // namespace

class crypto_base {
public:
  crypto_base() = default;
  crypto_base(const crypto_base &) = default;
  crypto_base &operator=(const crypto_base &) = default;
  crypto_base(crypto_base &&) = default;
  crypto_base &operator=(crypto_base &&) = default;
  virtual ~crypto_base() = default;
  virtual uint32_t decrypt_message_with_prefix(const ypc::bytes &private_key,
                                               const ypc::bytes &cipher,
                                               ypc::bytes &data,
                                               uint32_t prefix) = 0;
  virtual uint32_t hash_256(const ypc::bytes &msg, ypc::bytes &hash) = 0;
};
using crypto_ptr_t = std::shared_ptr<crypto_base>;
template <typename Crypto> class crypto_tool : public crypto_base {
public:
  using crypto_t = Crypto;
  uint32_t decrypt_message_with_prefix(const ypc::bytes &private_key,
                                       const ypc::bytes &cipher,
                                       ypc::bytes &data,
                                       uint32_t prefix) override {
    return crypto_t::decrypt_message_with_prefix(private_key, cipher, data,
                                                 prefix);
  }
  uint32_t hash_256(const ypc::bytes &msg, ypc::bytes &hash) override {
    return crypto_t::hash_256(msg, hash);
  }
};

uint32_t unseal_file(const crypto_ptr_t &crypto_ptr,
                     const ypc::bytes &private_key,
                     const std::string &sealed_file_path,
                     const std::string &out_file) {
  using blockfile_t = ypc::simple_sealed_file::blockfile_t;

  std::ifstream ifs(sealed_file_path.c_str(), std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    throw std::invalid_argument(
        boost::str(boost::format("open file %1% failed!") % sealed_file_path));
  }
  ifs.seekg(0, ifs.end);
  const std::streampos file_size_pos = ifs.tellg();
  if (file_size_pos <
      static_cast<std::streampos>(sizeof(ypc::internal::blockfile_header_v2))) {
    throw std::invalid_argument("sealed file too small for header");
  }
  const auto file_size = static_cast<uint64_t>(file_size_pos);

  ypc::internal::blockfile_header_v2 header{};
  ifs.seekg(-static_cast<std::streamoff>(sizeof(header)), ifs.end);
  ifs.read(reinterpret_cast<char *>(&header), sizeof(header));
  if (!ifs) {
    throw std::invalid_argument("read header failed!");
  }
  if (header.magic_number != blockfile_t::MagicNumber) {
    throw std::invalid_argument("invalid sealed file magic number");
  }
  if (header.block_number > blockfile_t::BlockNumLimit) {
    throw std::invalid_argument("block_number exceeds BlockNumLimit");
  }
  const uint64_t meta_bytes =
      sizeof(header) + header.block_number * sizeof(ypc::internal::blockfile_header_v1);
  if (meta_bytes > file_size) {
    throw std::invalid_argument("corrupted sealed file metadata size");
  }
  ifs.close();

  std::cout << "block number: " << header.block_number << std::endl;
  std::cout << "item number: " << header.item_number << std::endl;
  ypc::bytes header_hash(reinterpret_cast<const uint8_t *>(header.data_hash),
                         sizeof(header.data_hash));
  bool has_header_hash = false;
  for (size_t i = 0; i < header_hash.size(); ++i) {
    if (header_hash[i] != 0) {
      has_header_hash = true;
      break;
    }
  }
  if (has_header_hash) {
    std::cout << "header data hash: " << header_hash << std::endl;
  }

  std::ofstream ofs(out_file.c_str(), std::ios::out | std::ios::binary);
  if (!ofs.is_open()) {
    throw std::invalid_argument(
        boost::str(boost::format("open output file %1% failed!") % out_file));
  }

  ypc::bytes actual_hash;
  if (crypto_ptr->hash_256(ypc::bytes("Fidelius"), actual_hash) != 0u) {
    throw std::runtime_error("hash_256 initialization failed");
  }

  ypc::simple_sealed_file sf(sealed_file_path, true);
  ypc::bytes buf(blockfile_t::BlockSizeLimit);
  uint64_t batch_idx = 0;
  uint64_t total_items = 0;
  while (true) {
    size_t len = 0;
    const int ret = sf.next_item(reinterpret_cast<char *>(buf.data()),
                                 buf.size(), len);
    if (ret == blockfile_t::eof) {
      break;
    }
    if (ret != blockfile_t::succ) {
      throw std::runtime_error(
          boost::str(boost::format("read sealed batch %1% failed (code=%2%)") %
                     batch_idx % ret));
    }
    ypc::bytes cipher(buf.data(), len);
    ypc::bytes batch;
    const auto status = crypto_ptr->decrypt_message_with_prefix(
        private_key, cipher, batch, ypc::utc::crypto_prefix_arbitrary);
    if (0u != status) {
      throw std::invalid_argument(boost::str(
          boost::format("decrypt batch %1% failed!") % batch_idx));
    }
    auto pkg = ypc::make_package<ntt::batch_data_pkg_t>::from_bytes(batch);
    secure_wipe(batch.data(), batch.size());
    const auto &batch_data = pkg.get<ntt::batch_data>();
    for (const auto &item : batch_data) {
      if (crypto_ptr->hash_256(actual_hash + item, actual_hash) != 0u) {
        throw std::runtime_error("hash_256 update failed");
      }
      if (!item.empty()) {
        ofs.write(reinterpret_cast<const char *>(item.data()),
                  static_cast<std::streamsize>(item.size()));
      }
      ofs.put('\n');
      if (!ofs) {
        throw std::runtime_error("write output file failed");
      }
      ++total_items;
    }
    ++batch_idx;
  }
  ofs.close();

  std::cout << "unsealed batches: " << batch_idx
            << ", items: " << total_items << std::endl;
  std::cout << "computed data hash: " << actual_hash << std::endl;
  if (has_header_hash && actual_hash != header_hash) {
    throw std::runtime_error("unsealed data hash mismatch with header");
  }
  return 0;
}

const char *arg_crypto = "crypto";
const char *arg_use_privatekey_file = "use-privatekey-file";
const char *arg_use_privatekey_hex = "use-privatekey-hex";
const char *arg_sealed_data_url = "sealed-data-url";
const char *arg_plugin_path = "plugin-path";
const char *arg_data_url = "data-url";

boost::program_options::variables_map parse_command_line(int argc,
                                                         char *argv[]) {
  namespace bp = boost::program_options;
  bp::options_description all("YeeZ Privacy Data Hub options");
  bp::options_description general("General Options");
  bp::options_description seal_data_opts("Seal Data Options");

  // clang-format off
  seal_data_opts.add_options()
    (arg_crypto, bp::value<std::string>()->default_value("stdeth"), "choose the crypto, stdeth/gmssl")
    (arg_use_privatekey_file, bp::value<std::string>(), "private key file")
    (arg_use_privatekey_hex, bp::value<std::string>(), "private key")
    (arg_sealed_data_url, bp::value<std::string>(), "Sealed data URL")
    (arg_plugin_path, bp::value<std::string>(), "shared library for reading data")
    (arg_data_url, bp::value<std::string>(), "Data URL");

  general.add_options()
    ("help", "help message")
    ("version", "show version");
  // clang-format on

  all.add(general).add(seal_data_opts);

  boost::program_options::variables_map vm;
  boost::program_options::store(
      boost::program_options::parse_command_line(argc, argv, all), vm);

  if (vm.count("help") != 0u) {
    std::cout << all << std::endl;
    exit(0);
  }
  if (vm.count("version") != 0u) {
    std::cout << ypc::get_ypc_version() << std::endl;
    exit(0);
  }
  return vm;
}

int main(int argc, char *argv[]) {
  boost::program_options::variables_map vm;
  try {
    vm = parse_command_line(argc, argv);
  } catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    std::cerr << "invalid cmd line parameters!" << std::endl;
    return -1;
  }
  if (vm.count(arg_crypto) == 0u) {
    std::cerr << "crypto not specified" << std::endl;
    return -1;
  }
  if ((vm.count(arg_use_privatekey_file) == 0u) &&
      (vm.count(arg_use_privatekey_hex) == 0u)) {
    std::cerr << "missing private key, use 'use-privatekey-file' or "
                 "'use-privatekey-hex'"
              << std::endl;
    return -1;
  }
  if (vm.count(arg_sealed_data_url) == 0u) {
    std::cerr << "sealed data url not specified" << std::endl;
    return -1;
  }
  if (vm.count(arg_data_url) == 0u) {
    std::cerr << "data not specified!" << std::endl;
    return -1;
  }

  ypc::bytes private_key;
  try {
    if (vm.count(arg_use_privatekey_hex) != 0u) {
      private_key = ypc::hex_bytes(vm[arg_use_privatekey_hex].as<std::string>())
                        .as<ypc::bytes>();
    } else if (vm.count(arg_use_privatekey_file) != 0u) {
      boost::property_tree::ptree pt;
      boost::property_tree::json_parser::read_json(
          vm[arg_use_privatekey_file].as<std::string>(), pt);
      private_key = pt.get<ypc::bytes>("private-key");
    }

    std::string crypto = vm[arg_crypto].as<std::string>();
    std::string sealed_data_file = vm[arg_sealed_data_url].as<std::string>();
    std::string data_file = vm[arg_data_url].as<std::string>();

    crypto_ptr_t crypto_ptr;
    if (crypto == "stdeth") {
      crypto_ptr = std::make_shared<crypto_tool<ypc::crypto::eth_sgx_crypto>>();
    } else if (crypto == "gmssl") {
      crypto_ptr =
          std::make_shared<crypto_tool<ypc::crypto::gmssl_sgx_crypto>>();
    } else {
      throw std::runtime_error("Unsupported crypto type!");
    }

    auto status =
        unseal_file(crypto_ptr, private_key, sealed_data_file, data_file);
    secure_wipe(private_key.data(), private_key.size());
    if (status != 0u) {
      return -1;
    }
  } catch (const std::exception &e) {
    secure_wipe(private_key.data(), private_key.size());
    std::cerr << "unseal_file failed: " << e.what() << std::endl;
    return -1;
  }

  std::cout << "done unsealing" << std::endl;
  return 0;
}
