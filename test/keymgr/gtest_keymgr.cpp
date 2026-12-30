#include "../project_path.h"
#include "ypc/common/access_policy.h"
#include "ypc/common/crypto_prefix.h"
#include "ypc/core/byte.h"
#include "ypc/corecommon/crypto/gmssl.h"
#include "ypc/corecommon/crypto/stdeth.h"
#include "ypc/corecommon/nt_cols.h"
#include "ypc/corecommon/package.h"
#include "ypc/keymgr/common/util.h"
#include "ypc/keymgr/default/keymgr_sgx_module.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/terminus/crypto_pack.h"
#include "ypc/terminus/enclave_interaction.h"
#include <boost/filesystem.hpp>
#include <cstdlib>
#include <cstring>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

#ifdef DEBUG
constexpr const char *kStdethKeyDir = ".yeez.stdeth_key.debug";
#else
constexpr const char *kStdethKeyDir = ".yeez.stdeth_key";
#endif

class KeyMgrSecurityTest : public ::testing::Test {
protected:
  void SetUp() override {
    const char *old_home = std::getenv("HOME");
    if (old_home != nullptr) {
      m_had_home = true;
      m_old_home = old_home;
    }
    char tmpl[] = "/tmp/ypc_gtest_keymgr_XXXXXX";
    char *dir = ::mkdtemp(tmpl);
    ASSERT_NE(dir, nullptr);
    m_tmp_home = dir;
    ASSERT_EQ(::setenv("HOME", m_tmp_home.c_str(), 1), 0);

    m_stdeth_enclave =
        std::string(PROJECT_SOURCE_DIR) + "/lib/keymgr.signed.so";
    m_gmssl_enclave =
        std::string(PROJECT_SOURCE_DIR) + "/lib/keymgr_gmssl.signed.so";
  }

  void TearDown() override {
    if (m_had_home) {
      ::setenv("HOME", m_old_home.c_str(), 1);
    } else {
      ::unsetenv("HOME");
    }
    if (!m_tmp_home.empty()) {
      boost::system::error_code ec;
      boost::filesystem::remove_all(m_tmp_home, ec);
    }
  }

  bool m_had_home = false;
  std::string m_old_home;
  std::string m_tmp_home;
  std::string m_stdeth_enclave;
  std::string m_gmssl_enclave;
};

} // namespace

TEST_F(KeyMgrSecurityTest, GenerateAndValidateKeyPair_Stdeth) {
  ypc::keymgr_sgx_module km(m_stdeth_enclave.c_str());
  ypc::bref pkey;
  ypc::bref skey;
  ASSERT_EQ(km.generate_ecc_key_pair(pkey, skey), SGX_SUCCESS);
  EXPECT_EQ(pkey.size(), ypc::crypto::eth_sgx_crypto::get_public_key_size());
  EXPECT_EQ(skey.size(), km.get_ecc_sealed_private_key_size());

  EXPECT_EQ(km.check_key_pair_valid(skey.data(), skey.size(), pkey.data(),
                                    pkey.size()),
            SGX_SUCCESS);

  // Tamper public key
  ypc::bytes bad_pkey(pkey.data(), pkey.size());
  bad_pkey[0] ^= 0x01;
  EXPECT_EQ(km.check_key_pair_valid(skey.data(), skey.size(), bad_pkey.data(),
                                    bad_pkey.size()),
            static_cast<uint32_t>(stbox::stx_status::kmgr_pkey_skey_mismatch));

  // Tamper sealed key
  ypc::bytes bad_skey(skey.data(), skey.size());
  bad_skey[bad_skey.size() - 1] ^= 0x80;
  EXPECT_NE(km.check_key_pair_valid(bad_skey.data(), bad_skey.size(),
                                    pkey.data(), pkey.size()),
            SGX_SUCCESS);

  // Null / truncated input rejected
  EXPECT_EQ(km.check_key_pair_valid(nullptr, skey.size(), pkey.data(),
                                    pkey.size()),
            static_cast<uint32_t>(stbox::stx_status::invalid_parameter));
  EXPECT_EQ(km.check_key_pair_valid(skey.data(), skey.size() - 1, pkey.data(),
                                    pkey.size()),
            static_cast<uint32_t>(stbox::stx_status::invalid_parameter));
}

TEST_F(KeyMgrSecurityTest, RawEccOraclesDisabledByDefault) {
  ypc::keymgr_sgx_module km(m_stdeth_enclave.c_str());
  ypc::bref pkey;
  ypc::bref skey;
  ASSERT_EQ(km.generate_ecc_key_pair(pkey, skey), SGX_SUCCESS);

  ypc::bytes msg("oracle-test-payload");
  ypc::bref sig;
  EXPECT_EQ(km.sign_message(skey.data(), skey.size(), msg.data(), msg.size(),
                            sig),
            static_cast<uint32_t>(
                stbox::stx_status::invalid_request_type_error));

  ypc::bref cipher;
  ASSERT_EQ(km.encrypt_message(pkey.data(), pkey.size(), msg.data(), msg.size(),
                               cipher),
            SGX_SUCCESS);
  ypc::bref plain;
  EXPECT_EQ(km.decrypt_message(skey.data(), skey.size(), cipher.data(),
                               cipher.size(), plain),
            static_cast<uint32_t>(
                stbox::stx_status::invalid_request_type_error));
}

TEST_F(KeyMgrSecurityTest, CrossAlgorithmSealAadIsolation) {
  ypc::keymgr_sgx_module km_eth(m_stdeth_enclave.c_str());
  ypc::keymgr_sgx_module km_gm(m_gmssl_enclave.c_str());

  ypc::bref eth_pkey;
  ypc::bref eth_skey;
  ASSERT_EQ(km_eth.generate_ecc_key_pair(eth_pkey, eth_skey), SGX_SUCCESS);
  ASSERT_EQ(km_eth.check_key_pair_valid(eth_skey.data(), eth_skey.size(),
                                        eth_pkey.data(), eth_pkey.size()),
            SGX_SUCCESS);

  ypc::bref gm_pkey;
  ypc::bref gm_skey;
  ASSERT_EQ(km_gm.generate_ecc_key_pair(gm_pkey, gm_skey), SGX_SUCCESS);
  ASSERT_EQ(km_gm.check_key_pair_valid(gm_skey.data(), gm_skey.size(),
                                       gm_pkey.data(), gm_pkey.size()),
            SGX_SUCCESS);

  // Cross-enclave unseal MUST fail because stdeth uses AAD
  // "tech.yeez.key.manager" while gmssl uses "tech.yeez.key.manager.gmssl".
  EXPECT_NE(km_gm.check_key_pair_valid(eth_skey.data(), eth_skey.size(),
                                       eth_pkey.data(), eth_pkey.size()),
            SGX_SUCCESS);
  EXPECT_NE(km_eth.check_key_pair_valid(gm_skey.data(), gm_skey.size(),
                                        gm_pkey.data(), gm_pkey.size()),
            SGX_SUCCESS);
}

TEST_F(KeyMgrSecurityTest, ForwardPrivateKey_V2Validation) {
  ypc::keymgr_sgx_module km(m_stdeth_enclave.c_str());
  ypc::bref dian_pkey_ref;
  ypc::bref dian_skey_ref;
  ASSERT_EQ(km.generate_ecc_key_pair(dian_pkey_ref, dian_skey_ref),
            SGX_SUCCESS);

  ypc::bytes dian_pkey(dian_pkey_ref.data(), dian_pkey_ref.size());
  ypc::bytes dian_sealed_skey(dian_skey_ref.data(), dian_skey_ref.size());

  // Persist sealed dian key into isolated HOME so ocall_load_key_pair finds it
  std::string key_dir = create_dir_if_not_exist(".", kStdethKeyDir);
  auto pkey_hex = dian_pkey.as<ypc::hex_bytes>();
  std::string filename =
      key_dir + "/" +
      std::string(reinterpret_cast<const char *>(pkey_hex.data()),
                  PKEY_FILE_NAME_LENGTH);
  using ntt = ypc::nt<ypc::bytes>;
  ntt::keymgr_key_package_t pkg;
  pkg.set<ntt::pkey, ntt::sealed_skey, ntt::user_id, ntt::timestamp>(
      dian_pkey, dian_sealed_skey, "gtest-user", 1);
  ASSERT_EQ(write_key_pair_to_file(filename, pkg), 0U);

  auto cp = ypc::terminus::intel_sgx_and_eth_compatible();
  ypc::terminus::enclave_interaction ei(cp.get());
  ypc::bytes shu_skey = cp->gen_ecc_private_key();
  ypc::bytes ehash(32);
  std::memset(ehash.data(), 0x42, ehash.size());

  auto fwd = ei.forward_private_key(shu_skey, dian_pkey, ehash);

  // 1. Valid v2 forward succeeds
  EXPECT_EQ(km.forward_private_key(fwd.encrypted_skey.data(),
                                   fwd.encrypted_skey.size(), dian_pkey.data(),
                                   dian_pkey.size(), ehash.data(), ehash.size(),
                                   fwd.signature.data(), fwd.signature.size()),
            SGX_SUCCESS);

  // 2. Tampered signature rejected
  ypc::bytes bad_sig = fwd.signature;
  bad_sig[0] ^= 0x01;
  EXPECT_NE(km.forward_private_key(fwd.encrypted_skey.data(),
                                   fwd.encrypted_skey.size(), dian_pkey.data(),
                                   dian_pkey.size(), ehash.data(), ehash.size(),
                                   bad_sig.data(), bad_sig.size()),
            SGX_SUCCESS);

  // 3. Mismatched enclave_hash rejected
  ypc::bytes other_ehash = ehash;
  other_ehash[0] ^= 0xFF;
  EXPECT_NE(km.forward_private_key(
                fwd.encrypted_skey.data(), fwd.encrypted_skey.size(),
                dian_pkey.data(), dian_pkey.size(), other_ehash.data(),
                other_ehash.size(), fwd.signature.data(), fwd.signature.size()),
            SGX_SUCCESS);

  // 4. Short enclave_hash length rejected
  EXPECT_EQ(km.forward_private_key(fwd.encrypted_skey.data(),
                                   fwd.encrypted_skey.size(), dian_pkey.data(),
                                   dian_pkey.size(), ehash.data(), 16,
                                   fwd.signature.data(), fwd.signature.size()),
            static_cast<uint32_t>(stbox::stx_status::invalid_parameter));

  // 5. Oversized ciphertext rejected
  ypc::bytes oversized = fwd.encrypted_skey + ypc::bytes(16);
  EXPECT_EQ(km.forward_private_key(oversized.data(), oversized.size(),
                                   dian_pkey.data(), dian_pkey.size(),
                                   ehash.data(), ehash.size(),
                                   fwd.signature.data(), fwd.signature.size()),
            static_cast<uint32_t>(stbox::stx_status::ecc_invalid_skey_size));
}

TEST_F(KeyMgrSecurityTest, SetAccessControlPolicy_Validation) {
  ypc::keymgr_sgx_module km(m_stdeth_enclave.c_str());
  using ntt = ypc::nt<ypc::bytes>;

  // Empty policy rejected
  EXPECT_EQ(km.set_access_control_policy(ypc::bytes()),
            static_cast<uint32_t>(stbox::stx_status::invalid_parameter));

  // Invalid list type rejected
  {
    ntt::access_list_package_t pkg;
    pkg.set<ntt::access_list_type>(99);
    pkg.set<ntt::access_list>(std::vector<ntt::access_item_t>{});
    auto raw = ypc::make_bytes<ypc::bytes>::for_package(pkg);
    EXPECT_EQ(km.set_access_control_policy(raw),
              static_cast<uint32_t>(stbox::stx_status::invalid_parameter));
  }

  // Invalid item data type rejected
  {
    ntt::access_item_t item;
    item.set<ntt::access_data_type>(99);
    item.set<ntt::data>(ypc::bytes(32));
    ntt::access_list_package_t pkg;
    pkg.set<ntt::access_list_type>(ypc::utc::access_policy_whitelist);
    pkg.set<ntt::access_list>(std::vector<ntt::access_item_t>{item});
    auto raw = ypc::make_bytes<ypc::bytes>::for_package(pkg);
    EXPECT_EQ(km.set_access_control_policy(raw),
              static_cast<uint32_t>(stbox::stx_status::invalid_parameter));
  }

  // Invalid digest length (16 instead of 32) rejected
  {
    ntt::access_item_t item;
    item.set<ntt::access_data_type>(ypc::utc::access_policy_enclave);
    item.set<ntt::data>(ypc::bytes(16));
    ntt::access_list_package_t pkg;
    pkg.set<ntt::access_list_type>(ypc::utc::access_policy_whitelist);
    pkg.set<ntt::access_list>(std::vector<ntt::access_item_t>{item});
    auto raw = ypc::make_bytes<ypc::bytes>::for_package(pkg);
    EXPECT_EQ(km.set_access_control_policy(raw),
              static_cast<uint32_t>(stbox::stx_status::invalid_parameter));
  }

  // Valid whitelist accepted
  {
    ntt::access_item_t item;
    item.set<ntt::access_data_type>(ypc::utc::access_policy_enclave);
    ypc::bytes digest(32);
    std::memset(digest.data(), 0x11, digest.size());
    item.set<ntt::data>(digest);
    ntt::access_list_package_t pkg;
    pkg.set<ntt::access_list_type>(ypc::utc::access_policy_whitelist);
    pkg.set<ntt::access_list>(std::vector<ntt::access_item_t>{item});
    auto raw = ypc::make_bytes<ypc::bytes>::for_package(pkg);
    EXPECT_EQ(km.set_access_control_policy(raw), SGX_SUCCESS);
  }

  // Valid empty blacklist accepted (baseline MRSIGNER still enforced)
  {
    ntt::access_list_package_t pkg;
    pkg.set<ntt::access_list_type>(ypc::utc::access_policy_blacklist);
    pkg.set<ntt::access_list>(std::vector<ntt::access_item_t>{});
    auto raw = ypc::make_bytes<ypc::bytes>::for_package(pkg);
    EXPECT_EQ(km.set_access_control_policy(raw), SGX_SUCCESS);
  }
}
