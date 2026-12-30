#include "../project_path.h"
#include "parser_registry.h"
#include <boost/filesystem.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = boost::filesystem;

struct EvpPkeyDeleter {
  void operator()(EVP_PKEY *k) const { EVP_PKEY_free(k); }
};
struct EvpPkeyCtxDeleter {
  void operator()(EVP_PKEY_CTX *c) const { EVP_PKEY_CTX_free(c); }
};
struct EvpMdCtxDeleter {
  void operator()(EVP_MD_CTX *c) const { EVP_MD_CTX_free(c); }
};

std::string write_file_mode(const std::string &path, const std::string &data,
                            mode_t mode) {
  std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    throw std::runtime_error("cannot write " + path);
  }
  ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
  ofs.close();
  if (::chmod(path.c_str(), mode) != 0) {
    throw std::runtime_error("cannot chmod " + path);
  }
  return path;
}

std::unique_ptr<EVP_PKEY, EvpPkeyDeleter> gen_ec_p256_key() {
  std::unique_ptr<EVP_PKEY_CTX, EvpPkeyCtxDeleter> pctx(
      EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr));
  if (!pctx || EVP_PKEY_keygen_init(pctx.get()) != 1 ||
      EVP_PKEY_CTX_set_ec_paramgen_curve_nid(pctx.get(), NID_X9_62_prime256v1) !=
          1) {
    throw std::runtime_error("EC P-256 keygen init failed");
  }
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_keygen(pctx.get(), &raw) != 1) {
    throw std::runtime_error("EC P-256 keygen failed");
  }
  return std::unique_ptr<EVP_PKEY, EvpPkeyDeleter>(raw);
}

#ifdef EVP_PKEY_ED25519
std::unique_ptr<EVP_PKEY, EvpPkeyDeleter> gen_ed25519_key() {
  std::unique_ptr<EVP_PKEY_CTX, EvpPkeyCtxDeleter> pctx(
      EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr));
  if (!pctx || EVP_PKEY_keygen_init(pctx.get()) != 1) {
    throw std::runtime_error("Ed25519 keygen init failed");
  }
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_keygen(pctx.get(), &raw) != 1) {
    throw std::runtime_error("Ed25519 keygen failed");
  }
  return std::unique_ptr<EVP_PKEY, EvpPkeyDeleter>(raw);
}
#endif

void write_pubkey_pem(EVP_PKEY *pkey, const std::string &path) {
  std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()),
                                                &BIO_free);
  ASSERT_NE(bio, nullptr);
  ASSERT_EQ(PEM_write_bio_PUBKEY(bio.get(), pkey), 1);
  char *ptr = nullptr;
  long len = BIO_get_mem_data(bio.get(), &ptr);
  ASSERT_GT(len, 0);
  write_file_mode(path, std::string(ptr, static_cast<size_t>(len)), 0644);
}

void sign_file(EVP_PKEY *pkey, const std::string &content,
               const std::string &sig_path, bool raw_ed) {
  std::unique_ptr<EVP_MD_CTX, EvpMdCtxDeleter> ctx(EVP_MD_CTX_new());
  ASSERT_NE(ctx, nullptr);
  const EVP_MD *md = raw_ed ? nullptr : EVP_sha256();
  ASSERT_EQ(EVP_DigestSignInit(ctx.get(), nullptr, md, nullptr, pkey), 1);
  size_t sig_len = 0;
  ASSERT_EQ(
      EVP_DigestSign(ctx.get(), nullptr, &sig_len,
                     reinterpret_cast<const unsigned char *>(content.data()),
                     content.size()),
      1);
  std::string sig(sig_len, '\0');
  ASSERT_EQ(
      EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char *>(&sig[0]),
                     &sig_len,
                     reinterpret_cast<const unsigned char *>(content.data()),
                     content.size()),
      1);
  sig.resize(sig_len);
  write_file_mode(sig_path, sig, 0644);
}

class ParserRegistryTest : public ::testing::Test {
protected:
  void SetUp() override {
    char tmpl[] = "/tmp/ypc_gtest_registry_XXXXXX";
    char *dir = ::mkdtemp(tmpl);
    ASSERT_NE(dir, nullptr);
    m_root = dir;
    ASSERT_EQ(::chmod(m_root.c_str(), 0755), 0);
    m_reg_dir = m_root + "/registry.d";
    ASSERT_EQ(::mkdir(m_reg_dir.c_str(), 0755), 0);
    ASSERT_EQ(::chmod(m_reg_dir.c_str(), 0755), 0);

    m_mod_file = m_root + "/dummy_plugin.so";
    write_file_mode(m_mod_file, "dummy-plugin-binary", 0644);
    m_mod_sha256 = fid::parser_registry::sha256_file(m_mod_file);
  }

  void TearDown() override {
    if (!m_root.empty()) {
      boost::system::error_code ec;
      fs::remove_all(m_root, ec);
    }
  }

  std::string make_module_json(const std::string &mod_id,
                               const std::string &edl_fp) const {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": 1,\n"
        << "  \"type\": \"parser_module\",\n"
        << "  \"module_id\": \"" << mod_id << "\",\n"
        << "  \"abi_major\": 1,\n"
        << "  \"abi_minor\": 0,\n"
        << "  \"edl_fingerprint\": \"" << edl_fp << "\",\n"
        << "  \"relative_library_path\": \"../dummy_plugin.so\",\n"
        << "  \"library_sha256\": \"" << m_mod_sha256 << "\"\n"
        << "}\n";
    return oss.str();
  }

  std::string m_root;
  std::string m_reg_dir;
  std::string m_mod_file;
  std::string m_mod_sha256;
};

} // namespace

TEST_F(ParserRegistryTest, RejectDuplicateJsonKeys) {
  const std::string fp(64, 'a');
  const std::string bad =
      "{\n"
      "  \"schema_version\": 1,\n"
      "  \"type\": \"parser_module\",\n"
      "  \"module_id\": \"test.mod.v1\",\n"
      "  \"module_id\": \"test.mod.v2\",\n"
      "  \"abi_major\": 1,\n"
      "  \"edl_fingerprint\": \"" +
      fp +
      "\",\n"
      "  \"relative_library_path\": \"../dummy_plugin.so\",\n"
      "  \"library_sha256\": \"" +
      m_mod_sha256 +
      "\"\n"
      "}\n";
  write_file_mode(m_reg_dir + "/dup.json", bad, 0644);

  fid::parser_registry reg;
  EXPECT_THROW(reg.load({m_reg_dir}), std::runtime_error);
}

TEST_F(ParserRegistryTest, RejectInvalidProdIdAndIsvSvn) {
  const std::string fp(64, 'b');
  write_file_mode(m_reg_dir + "/01_mod.json",
                  make_module_json("test.mod.v1", fp), 0644);

  // Overflow isv_prod_id (> 65535)
  const std::string bad_prod =
      "{\n"
      "  \"schema_version\": 1,\n"
      "  \"type\": \"parser_enclave\",\n"
      "  \"module_id\": \"test.mod.v1\",\n"
      "  \"edl_fingerprint\": \"" +
      fp +
      "\",\n"
      "  \"signed_file_sha256\": \"" +
      std::string(64, 'c') +
      "\",\n"
      "  \"mrenclave\": \"" +
      std::string(64, 'd') +
      "\",\n"
      "  \"isv_prod_id\": 99999\n"
      "}\n";
  write_file_mode(m_reg_dir + "/02_enc.json", bad_prod, 0644);
  fid::parser_registry reg1;
  EXPECT_THROW(reg1.load({m_reg_dir}), std::runtime_error);

  // Non-numeric isv_svn
  const std::string bad_svn =
      "{\n"
      "  \"schema_version\": 1,\n"
      "  \"type\": \"parser_enclave\",\n"
      "  \"module_id\": \"test.mod.v1\",\n"
      "  \"edl_fingerprint\": \"" +
      fp +
      "\",\n"
      "  \"signed_file_sha256\": \"" +
      std::string(64, 'c') +
      "\",\n"
      "  \"mrenclave\": \"" +
      std::string(64, 'd') +
      "\",\n"
      "  \"isv_svn\": \"12abc\"\n"
      "}\n";
  write_file_mode(m_reg_dir + "/02_enc.json", bad_svn, 0644);
  fid::parser_registry reg2;
  EXPECT_THROW(reg2.load({m_reg_dir}), std::runtime_error);
}

TEST_F(ParserRegistryTest, RejectUntrustedPermissionsAndSymlinkPubkey) {
  ASSERT_EQ(::chmod(m_reg_dir.c_str(), 0777), 0);
  fid::parser_registry reg;
  EXPECT_THROW(reg.load({m_reg_dir}), std::runtime_error);
  ASSERT_EQ(::chmod(m_reg_dir.c_str(), 0755), 0);

  auto key = gen_ec_p256_key();
  const std::string pub = m_root + "/pub.pem";
  write_pubkey_pem(key.get(), pub);
  const std::string sym = m_root + "/pub_link.pem";
  ASSERT_EQ(::symlink(pub.c_str(), sym.c_str()), 0);
  EXPECT_THROW(reg.set_trusted_pubkey_file(sym), std::runtime_error);
}

TEST_F(ParserRegistryTest, SignatureVerification_EcdsaP256_And_Ed25519) {
  const std::string fp(64, 'e');
  const std::string json1 = make_module_json("test.ec.v1", fp);
  const std::string json2 = make_module_json("test.ec.v2", fp);
  const std::string f1 = write_file_mode(m_reg_dir + "/01.json", json1, 0644);
  const std::string f2 = write_file_mode(m_reg_dir + "/02.json", json2, 0644);

  // ECDSA P-256
  auto ec_key = gen_ec_p256_key();
  const std::string ec_pub = m_root + "/ec_pub.pem";
  write_pubkey_pem(ec_key.get(), ec_pub);
  sign_file(ec_key.get(), json1, f1 + ".sig", false);
  sign_file(ec_key.get(), json2, f2 + ".sig", false);

  {
    fid::parser_registry reg;
    reg.set_trusted_pubkey_file(ec_pub);
    EXPECT_NO_THROW(reg.load({m_reg_dir}));
  }

  // Tamper one signature byte -> rejected
  {
    std::ifstream ifs(f2 + ".sig", std::ios::binary);
    std::string sig((std::istreambuf_iterator<char>(ifs)),
                    std::istreambuf_iterator<char>());
    ASSERT_FALSE(sig.empty());
    sig[sig.size() - 1] ^= 0x01;
    write_file_mode(f2 + ".sig", sig, 0644);

    fid::parser_registry reg;
    reg.set_trusted_pubkey_file(ec_pub);
    EXPECT_THROW(reg.load({m_reg_dir}), std::runtime_error);
  }

  // Missing signature -> rejected
  fs::remove(f2 + ".sig");
  {
    fid::parser_registry reg;
    reg.set_trusted_pubkey_file(ec_pub);
    EXPECT_THROW(reg.load({m_reg_dir}), std::runtime_error);
  }

#ifdef EVP_PKEY_ED25519
  auto ed_key = gen_ed25519_key();
  const std::string ed_pub = m_root + "/ed_pub.pem";
  write_pubkey_pem(ed_key.get(), ed_pub);
  sign_file(ed_key.get(), json1, f1 + ".sig", true);
  sign_file(ed_key.get(), json2, f2 + ".sig", true);

  {
    fid::parser_registry reg;
    reg.set_trusted_pubkey_file(ed_pub);
    EXPECT_NO_THROW(reg.load({m_reg_dir}));
  }

  // Tamper Ed25519 signature -> rejected
  {
    std::ifstream ifs(f1 + ".sig", std::ios::binary);
    std::string sig((std::istreambuf_iterator<char>(ifs)),
                    std::istreambuf_iterator<char>());
    ASSERT_FALSE(sig.empty());
    sig[0] ^= 0x80;
    write_file_mode(f1 + ".sig", sig, 0644);

    fid::parser_registry reg;
    reg.set_trusted_pubkey_file(ed_pub);
    EXPECT_THROW(reg.load({m_reg_dir}), std::runtime_error);
  }
#endif
}

#ifdef YPC_ENABLE_SGX
TEST_F(ParserRegistryTest, RealSigstructVerification_IrisEnclave) {
  const std::string build_frag =
      std::string(YPC_BUILD_DIR) +
      "/fidelius/parser-registry.d/iris_parser.enclave.json";
  const std::string signed_enclave =
      std::string(PROJECT_SOURCE_DIR) + "/lib/iris_parser.signed.so";
  ASSERT_TRUE(fs::exists(build_frag)) << "missing " << build_frag;
  ASSERT_TRUE(fs::exists(signed_enclave)) << "missing " << signed_enclave;

  boost::property_tree::ptree tree;
  boost::property_tree::read_json(build_frag, tree);
  const std::string mod_id = tree.get<std::string>("module_id");
  const std::string edl_fp = tree.get<std::string>("edl_fingerprint");
  const std::string sha256 = tree.get<std::string>("signed_file_sha256");
  const std::string mrenclave = tree.get<std::string>("mrenclave");
  const std::string mrsigner = tree.get<std::string>("mrsigner");
  const uint16_t prod_id = tree.get<uint16_t>("isv_prod_id");
  const uint16_t isv_svn = tree.get<uint16_t>("isv_svn");

  write_file_mode(m_reg_dir + "/01_mod.json", make_module_json(mod_id, edl_fp),
                  0644);

  auto write_enclave_frag = [&](const std::string &rs, uint16_t pid,
                                uint16_t svn) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": 1,\n"
        << "  \"type\": \"parser_enclave\",\n"
        << "  \"module_id\": \"" << mod_id << "\",\n"
        << "  \"edl_fingerprint\": \"" << edl_fp << "\",\n"
        << "  \"signed_file_sha256\": \"" << sha256 << "\",\n"
        << "  \"mrenclave\": \"" << mrenclave << "\",\n"
        << "  \"mrsigner\": \"" << rs << "\",\n"
        << "  \"isv_prod_id\": " << pid << ",\n"
        << "  \"isv_svn\": " << svn << "\n"
        << "}\n";
    write_file_mode(m_reg_dir + "/02_enc.json", oss.str(), 0644);
  };

  ypc::bytes expected_mr = ypc::hex_bytes(mrenclave).as<ypc::bytes>();

  // 1. Exact SIGSTRUCT match succeeds
  write_enclave_frag(mrsigner, prod_id, isv_svn);
  {
    fid::parser_registry reg;
    reg.load({m_reg_dir});
    auto sel = reg.select(mod_id, signed_enclave, expected_mr);
    EXPECT_EQ(sel.enclave.mrenclave, mrenclave);
    EXPECT_EQ(sel.enclave.mrsigner, mrsigner);
  }

  // 2. Wrong expected MRENCLAVE rejected
  {
    fid::parser_registry reg;
    reg.load({m_reg_dir});
    ypc::bytes wrong_mr = expected_mr;
    wrong_mr[0] ^= 0x01;
    EXPECT_THROW(reg.select(mod_id, signed_enclave, wrong_mr),
                 std::runtime_error);
  }

  // 3. Anti-rollback ISVSVN check rejects lower enclave SVN
  write_enclave_frag(mrsigner, prod_id, static_cast<uint16_t>(isv_svn + 1));
  {
    fid::parser_registry reg;
    reg.load({m_reg_dir});
    EXPECT_THROW(reg.select(mod_id, signed_enclave, expected_mr),
                 std::runtime_error);
  }

  // 4. Mismatched ProdID rejected
  write_enclave_frag(mrsigner, static_cast<uint16_t>(prod_id + 1), isv_svn);
  {
    fid::parser_registry reg;
    reg.load({m_reg_dir});
    EXPECT_THROW(reg.select(mod_id, signed_enclave, expected_mr),
                 std::runtime_error);
  }

  // 5. Mismatched MRSIGNER rejected
  std::string bad_mrsigner = mrsigner;
  bad_mrsigner[0] = (bad_mrsigner[0] == 'a') ? 'b' : 'a';
  write_enclave_frag(bad_mrsigner, prod_id, isv_svn);
  {
    fid::parser_registry reg;
    reg.load({m_reg_dir});
    EXPECT_THROW(reg.select(mod_id, signed_enclave, expected_mr),
                 std::runtime_error);
  }

  // 6. Tampered module library SHA-256 rejected
  write_enclave_frag(mrsigner, prod_id, isv_svn);
  write_file_mode(m_mod_file, "tampered-plugin-binary", 0644);
  {
    fid::parser_registry reg;
    reg.load({m_reg_dir});
    EXPECT_THROW(reg.select(mod_id, signed_enclave, expected_mr),
                 std::runtime_error);
  }
}
#endif
