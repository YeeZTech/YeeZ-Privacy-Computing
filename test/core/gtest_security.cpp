#include "ypc/common/signature_domain.h"
#include "ypc/core/byte.h"
#include "ypc/core/singleton.h"
#include "ypc/corecommon/allowance.h"
#include "ypc/corecommon/crypto/gmssl.h"
#include "ypc/corecommon/crypto/stdeth.h"
#include "ypc/terminus/crypto_pack.h"
#include "ypc/terminus/enclave_interaction.h"
#include <atomic>
#include <boost/filesystem.hpp>
#include <cstring>
#include <fstream>
#include <gtest/gtest.h>
#include <set>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#ifdef YPC_ENABLE_SGX
#include "ypc/core/sgx/util/cxxfile_bridge.h"
#include "ypc/core/sgx/util/kv_bridge.h"
#include "ypc/core/sgx/util/util.h"
#include "ypc/core_t/util/file_openmode.h"

extern "C" {
uint32_t fopen_ocall(const char *filename, std::size_t len, uint32_t mode);
void fclose_ocall(uint32_t stream);
void fread_ocall(void *ptr, std::size_t size, uint32_t stream);
void fwrite_ocall(const void *ptr, std::size_t size, uint32_t stream);
void fflush_ocall(uint32_t stream);

uint8_t has_key_ocall(const uint8_t *key);
uint32_t remove_key_ocall(const uint8_t *key);
uint32_t write_to_storage_ocall(const uint8_t *key, const uint8_t *val,
                                std::size_t len);
uint32_t read_from_storage_ocall(const uint8_t *key, uint8_t *val,
                                 std::size_t data_size);
}
#endif

TEST(test_security, domain_message_v2_anti_ambiguity) {
  auto m1 = ypc::utc::domain_message<ypc::bytes>(
      ypc::utc::kDomainAllowanceV2, {ypc::bytes("ab"), ypc::bytes("c")});
  auto m2 = ypc::utc::domain_message<ypc::bytes>(
      ypc::utc::kDomainAllowanceV2, {ypc::bytes("a"), ypc::bytes("bc")});
  EXPECT_NE(m1, m2);

  std::set<std::string> domains;
  const char *tags[] = {
      ypc::utc::kDomainAllowanceV2,      ypc::utc::kDomainRelayV2,
      ypc::utc::kDomainForwardV2,        ypc::utc::kDomainCostV2,
      ypc::utc::kDomainResultOnchainV2,  ypc::utc::kDomainResultOffchainV2,
  };
  for (const char *tag : tags) {
    auto dm = ypc::utc::domain_message<ypc::bytes>(
        tag, {ypc::bytes("f1"), ypc::bytes("f2")});
    std::string s(reinterpret_cast<const char *>(dm.data()), dm.size());
    EXPECT_TRUE(domains.insert(s).second) << "Duplicate domain message for " << tag;
  }
}

TEST(test_security, allowance_v2_stdeth_and_gmssl) {
  auto test_with_crypto = [](auto *crypto_tag,
                             std::unique_ptr<ypc::terminus::crypto_pack> cp) {
    using Crypto = typename std::remove_pointer<decltype(crypto_tag)>::type;
    ypc::terminus::enclave_interaction ei(cp.get());

    ypc::bytes skey = cp->gen_ecc_private_key();
    ypc::bytes param_hash = cp->hash_256(ypc::bytes("param-1"));
    ypc::bytes enclave_hash(32);
    std::memset(enclave_hash.data(), 0x33, enclave_hash.size());
    ypc::bytes dian_pkey = cp->gen_ecc_public_key_from_private_key(
        cp->gen_ecc_private_key());
    ypc::bytes data_hash = cp->hash_256(ypc::bytes("dataset-1"));

    ypc::bytes allow_sig =
        ei.generate_allowance(skey, param_hash, enclave_hash, dian_pkey, data_hash);

#ifdef YPC_SIGNATURE_PROTOCOL_V2
    ypc::bytes to_check = ypc::utc::domain_message<ypc::bytes>(
        ypc::utc::kDomainAllowanceV2,
        {param_hash, enclave_hash, dian_pkey, data_hash});
    ypc::bytes wrong_domain = ypc::utc::domain_message<ypc::bytes>(
        ypc::utc::kDomainRelayV2,
        {param_hash, enclave_hash, dian_pkey, data_hash});
    EXPECT_EQ(ypc::allowance<Crypto>::check(skey, to_check, allow_sig), 0U);
    EXPECT_NE(ypc::allowance<Crypto>::check(skey, wrong_domain, allow_sig), 0U);

    ypc::bytes tampered_hash = data_hash;
    tampered_hash[0] ^= 0x01;
    ypc::bytes to_check_bad = ypc::utc::domain_message<ypc::bytes>(
        ypc::utc::kDomainAllowanceV2,
        {param_hash, enclave_hash, dian_pkey, tampered_hash});
    EXPECT_NE(ypc::allowance<Crypto>::check(skey, to_check_bad, allow_sig), 0U);
#else
    ypc::bytes to_check = param_hash + enclave_hash + dian_pkey + data_hash;
    EXPECT_EQ(ypc::allowance<Crypto>::check(skey, to_check, allow_sig), 0U);
#endif
  };

  test_with_crypto(static_cast<ypc::crypto::eth_sgx_crypto *>(nullptr),
                   ypc::terminus::intel_sgx_and_eth_compatible());
  test_with_crypto(static_cast<ypc::crypto::gmssl_sgx_crypto *>(nullptr),
                   ypc::terminus::sm_compatible());
}

namespace {
class test_concurrent_singleton
    : public ypc::singleton<test_concurrent_singleton> {
public:
  int value = 12345;
};
} // namespace

TEST(test_security, singleton_thread_safety_and_guard) {
  std::vector<std::thread> threads;
  std::vector<test_concurrent_singleton *> ptrs(8, nullptr);
  for (size_t i = 0; i < ptrs.size(); ++i) {
    threads.emplace_back([&ptrs, i]() {
      ptrs[i] = &test_concurrent_singleton::instance();
    });
  }
  for (auto &t : threads) {
    t.join();
  }
  ASSERT_NE(ptrs[0], nullptr);
  for (size_t i = 1; i < ptrs.size(); ++i) {
    EXPECT_EQ(ptrs[i], ptrs[0]);
  }
  {
    ypc::singleton_guard<test_concurrent_singleton> guard;
    test_concurrent_singleton::instance().release();
    // Destructor of guard must not throw even after explicit release().
  }
  EXPECT_THROW(test_concurrent_singleton::instance(), std::runtime_error);
}

#ifdef YPC_ENABLE_SGX
TEST(test_security, cxxfile_bridge_sandbox_and_concurrency) {
  char tmpl[] = "/tmp/ypc_cxxfile_sandbox_XXXXXX";
  char *dir = ::mkdtemp(tmpl);
  ASSERT_NE(dir, nullptr);
  const std::string sandbox(dir);

  ypc::set_sgx_file_dir(sandbox.c_str());
  EXPECT_EQ(ypc::get_sgx_file_dir_copy(), sandbox);
  ypc::init_sgx_cxxfile();

  // Path traversal & absolute escape rejected
  const std::string trav = "../escape.txt";
  EXPECT_EQ(fopen_ocall(trav.c_str(), trav.size(),
                        ypc::ios_base::out | ypc::ios_base::binary),
            0U);
  const std::string abs_out = "/etc/passwd";
  EXPECT_EQ(fopen_ocall(abs_out.c_str(), abs_out.size(),
                        ypc::ios_base::in | ypc::ios_base::binary),
            0U);

  // Symlink inside sandbox rejected
  const std::string link_path = sandbox + "/sym.txt";
  ASSERT_EQ(::symlink("/etc/hosts", link_path.c_str()), 0);
  EXPECT_EQ(fopen_ocall("sym.txt", 7, ypc::ios_base::in), 0U);

  // FIFO inside sandbox rejected
  const std::string fifo_path = sandbox + "/pipe.fifo";
  ASSERT_EQ(::mkfifo(fifo_path.c_str(), 0600), 0);
  EXPECT_EQ(fopen_ocall("pipe.fifo", 9, ypc::ios_base::in), 0U);

  // Valid write + short read zeros trailing buffer
  uint32_t wfd =
      fopen_ocall("hello.bin", 9,
                  ypc::ios_base::out | ypc::ios_base::trunc | ypc::ios_base::binary);
  ASSERT_NE(wfd, 0U);
  const char payload[] = "abcdef";
  fwrite_ocall(payload, 6, wfd);
  fflush_ocall(wfd);
  fclose_ocall(wfd);

  uint32_t rfd =
      fopen_ocall("hello.bin", 9, ypc::ios_base::in | ypc::ios_base::binary);
  ASSERT_NE(rfd, 0U);
  unsigned char buf[16];
  std::memset(buf, 0xAA, sizeof(buf));
  fread_ocall(buf, sizeof(buf), rfd);
  fclose_ocall(rfd);
  EXPECT_EQ(std::memcmp(buf, "abcdef", 6), 0);
  for (size_t i = 6; i < sizeof(buf); ++i) {
    EXPECT_EQ(buf[i], 0x00) << "byte " << i << " not zeroed on short read";
  }

  // Concurrent per-stream I/O across 4 threads
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([t, &failures]() {
      const std::string name = "worker_" + std::to_string(t) + ".bin";
      const std::string data = "thread-payload-" + std::to_string(t);
      uint32_t wf = fopen_ocall(
          name.c_str(), name.size(),
          ypc::ios_base::out | ypc::ios_base::trunc | ypc::ios_base::binary);
      if (wf == 0U) {
        failures.fetch_add(1);
        return;
      }
      fwrite_ocall(data.data(), data.size(), wf);
      fclose_ocall(wf);

      uint32_t rf = fopen_ocall(name.c_str(), name.size(),
                                ypc::ios_base::in | ypc::ios_base::binary);
      if (rf == 0U) {
        failures.fetch_add(1);
        return;
      }
      std::string out(data.size(), '\0');
      fread_ocall(&out[0], out.size(), rf);
      fclose_ocall(rf);
      if (out != data) {
        failures.fetch_add(1);
      }
    });
  }
  for (auto &w : workers) {
    w.join();
  }
  EXPECT_EQ(failures.load(), 0);

  ypc::shutdown_sgx_cxxfile();
  ypc::set_sgx_file_dir(nullptr);
  boost::system::error_code ec;
  boost::filesystem::remove_all(sandbox, ec);
}

TEST(test_security, kv_bridge_limits_and_concurrency) {
  ypc::init_sgx_kv();

  uint8_t key[32];
  std::memset(key, 0x5A, sizeof(key));
  const uint8_t val[8] = {1, 2, 3, 4, 5, 6, 7, 8};

  EXPECT_EQ(has_key_ocall(key), 0U);
  EXPECT_EQ(write_to_storage_ocall(key, val, sizeof(val)), 0U);
  EXPECT_EQ(has_key_ocall(key), 1U);

  // Wrong size read zeros buffer and returns 2
  uint8_t wrong_buf[16];
  std::memset(wrong_buf, 0xCC, sizeof(wrong_buf));
  EXPECT_EQ(read_from_storage_ocall(key, wrong_buf, sizeof(wrong_buf)), 2U);
  for (uint8_t b : wrong_buf) {
    EXPECT_EQ(b, 0x00);
  }

  // Exact size read succeeds
  uint8_t out[8] = {0};
  EXPECT_EQ(read_from_storage_ocall(key, out, sizeof(out)), 0U);
  EXPECT_EQ(std::memcmp(out, val, sizeof(val)), 0);

  // Oversized write (> 16 MiB) rejected
  EXPECT_EQ(write_to_storage_ocall(key, val, 17U * 1024U * 1024U), 1U);
  // Null key rejected
  EXPECT_EQ(write_to_storage_ocall(nullptr, val, sizeof(val)), 1U);
  EXPECT_EQ(remove_key_ocall(key), 0U);
  EXPECT_EQ(has_key_ocall(key), 0U);

  // Multi-threaded KV stress test
  std::atomic<int> kv_errors{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([t, &kv_errors]() {
      for (int i = 0; i < 50; ++i) {
        uint8_t k[32] = {0};
        k[0] = static_cast<uint8_t>(t);
        k[1] = static_cast<uint8_t>(i);
        uint8_t v[16];
        std::memset(v, static_cast<int>(t * 17 + i), sizeof(v));
        if (write_to_storage_ocall(k, v, sizeof(v)) != 0U) {
          kv_errors.fetch_add(1);
          continue;
        }
        uint8_t got[16] = {0};
        if (read_from_storage_ocall(k, got, sizeof(got)) != 0U ||
            std::memcmp(got, v, sizeof(v)) != 0) {
          kv_errors.fetch_add(1);
        }
        remove_key_ocall(k);
      }
    });
  }
  for (auto &th : threads) {
    th.join();
  }
  EXPECT_EQ(kv_errors.load(), 0);

  ypc::shutdown_sgx_kv();
}
#endif
