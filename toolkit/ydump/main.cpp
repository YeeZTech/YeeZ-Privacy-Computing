#include "ypc/core/byte.h"
#include "ypc/core/filesystem.h"
#include "ypc/core/sgx/parser_sgx_module.h"
#include "ypc/core/version.h"
#include "ypc/keymgr/common/util.h"
#include "ypc/keymgr/default/keymgr_sgx_module.h"
#include "ypc/stbox/ebyte.h"
#include <boost/filesystem.hpp>
#include <boost/program_options.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <fstream>
#include <iostream>
#include <unordered_map>

boost::program_options::variables_map parse_command_line(int argc,
                                                         char *argv[]) {
  namespace bp = boost::program_options;
  bp::options_description all("YeeZ Privacy Enclave Hash Dumper");

  // clang-format off
  all.add_options()
    ("help", "help message")
    ("version", "show version")
    ("enclave-type", bp::value<std::string>(), "enclave type, can be [keymgr | parser], default is [parser]")
    ("enclave", bp::value<std::string>(), "enclave file path")
    ("output", bp::value<std::string>(), "output result to file with JSON format");

  // clang-format on
  bp::variables_map vm;
  boost::program_options::store(bp::parse_command_line(argc, argv, all), vm);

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

void get_enclave_type(uint32_t parser_type, std::unordered_map<std::string, std::string> &result) {
  result["result-type"] = std::to_string(parser_type & 0xf);
  parser_type >>= 4;
  result["data-source-type"] = std::to_string(parser_type & 0xf);
  parser_type >>= 4;
  result["has-model"] = std::to_string(parser_type & 0x1);
}

int main(int argc, char *argv[]) {
  boost::program_options::variables_map vm;
  try {
    vm = parse_command_line(argc, argv);
  } catch (const std::exception &e) {
    std::cout << e.what() << std::endl;
    std::cout << "invalid cmd line parameters!" << std::endl;
    return -1;
  }

  std::string etype = "parser";
  if (vm.count("enclave-type") != 0u) {
    etype = vm["enclave-type"].as<std::string>();
  }

  std::string enclave_path;
  if (vm.count("enclave") != 0u) {
    enclave_path = vm["enclave"].as<std::string>();
  } else {
    std::cerr << "missing --enclave";
    exit(-1);
  }

  std::unordered_map<std::string, std::string> result;
#ifdef DEBUG
  LOG(INFO) << "this is for debug";
#endif

  ypc::bytes enclave_hash;
  if (etype == "parser") {
    ypc::parser_sgx_module mod(enclave_path.c_str());
    const uint32_t ret = mod.get_enclave_hash(enclave_hash);
    if (ret != 0u || enclave_hash.empty()) {
      std::cerr << "get_enclave_hash failed: " << ret << std::endl;
      return -1;
    }

    uint32_t parser_type = mod.get_parser_type();
    get_enclave_type(parser_type, result);
  } else {
    std::cerr << "unsupported --enclave-type: '" << etype
              << "' (currently only 'parser' is supported)" << std::endl;
    return -1;
  }

  std::stringstream ss;
  ss << enclave_hash.as<ypc::hex_bytes>();
  result["enclave-hash"] = ss.str();
  result["version"] = ypc::get_ypc_version();

  if (vm.count("output") != 0u) {
    std::string output_path =
        ypc::complete_path(vm["output"].as<std::string>());

    boost::property_tree::ptree pt;
    for (auto & it : result) {
      pt.put(it.first, it.second);
    }
    boost::property_tree::json_parser::write_json(output_path, pt);
  } else {
    for (auto & it : result) {
      std::cout << it.first << ": " << it.second << std::endl;
    }
  }

  return 0;
}
