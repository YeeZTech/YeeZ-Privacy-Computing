#include "ypc/corecommon/crypto/gmssl.h"
#include "ypc/corecommon/crypto/gmssl/sm2_ecc.h"
#include "ypc/corecommon/crypto/gmssl/sm3_hash.h"
#include "ypc/corecommon/crypto/gmssl/sm4_aes.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/core/byte.h"
#include <gmssl/aes.h>
#include <gmssl/sm2.h>
#include <gmssl/sm3.h>
#include <gmssl/sm4.h>
#include <gtest/gtest.h>

void show_hex(uint8_t *data, size_t size) {
  for (int i = 0; i < size; i++) {
    printf("%02x", *(data + i));
  }
  std::cout << std::endl;
}

TEST(test_sm3_hash, hash_256) {
  ypc::bytes msg = ypc::hex_bytes(
          "4413bf3c7fcdc585adac2098ea5db205e32d0f41e02e0962a5ca1f34df6b99c2a114bb37c857cd863fecb9b4ccd58356acfa03cf89e896fd135b35f07225e6ad")
          .as<ypc::bytes>();
  uint8_t hash[32];
  uint32_t ret = ypc::crypto::sm3_hash::hash_256(msg.data(), msg.size(), hash);
  EXPECT_EQ(ret, 0);
  ypc::bytes expect_hash =
      ypc::hex_bytes(
          "955cd5e003c4e576ab081edc7d0844a7d620e9ba0a09b086a4dfa42300e04641")
          .as<ypc::bytes>();
  EXPECT_TRUE(memcmp(hash, expect_hash.data(), 32) == 0);
}

TEST(test_sm3_hash, get_msg_hash_size) {
  EXPECT_EQ(ypc::crypto::sm3_hash::get_msg_hash_size(), 32);
}


TEST(test_sm3_hash, msg_hash) {

  std::string raw_msg = "10d06755ac11c2976e46502bc59fca6fc462d5fc50d5b6efbb558215769a523fe5ffbaff305fcd681fb0566b1a23a0dd67684b6bedf2a3a5b10b62d4302714b6";
  uint8_t hash[32];

  uint32_t ret = ypc::crypto::sm3_hash::msg_hash((const uint8_t *)&raw_msg[0],
                                                 raw_msg.size(), hash, 32);

  show_hex(hash, 32);
  EXPECT_EQ(ret, 0);
  ypc::bytes expect_hash =
      ypc::hex_bytes(
          "c651e1a40dad9f2392223e7a5ea0b120992bbfe9d74d926c87064d34e37bdb7d")
          .as<ypc::bytes>();
  //"becbbfaae6548b8bf0cfcad5a27183cd1be6093b1cceccc303d9c61d0a645268"
  EXPECT_TRUE(memcmp(hash, expect_hash.data(), 32) == 0);
}

TEST(test_sm2_ecc, get_private_key_size) {
  EXPECT_EQ(ypc::crypto::sm2_ecc::get_private_key_size(), 32);
}

TEST(test_sm2_ecc, get_public_key_size) {
  EXPECT_EQ(ypc::crypto::sm2_ecc::get_public_key_size(), 64);
}

TEST(test_sm2_ecc, gen_private_key) {
  uint8_t skey[32];
  uint32_t ret = ypc::crypto::sm2_ecc::gen_private_key(32, skey);
  EXPECT_EQ(ret, 0);
}

void get_expected_pkey(const ypc::bytes &skey, ypc::bytes &pkey) {
  SM2_KEY tmp;
  sm2_key_set_private_key(&tmp, skey.data());
  memcpy(pkey.data(), &tmp, 64);
  /*
  for (int i = 0; i < 64; i++) {
    printf("%02x", *(pkey.data() + i));
  }
  std::cout << std::endl;
  */
}

TEST(test_sm2_ecc, generate_pkey_from_skey) {
  ypc::hex_bytes skey_hex(
      "4f16ab84f1d146f036332f30cc00d76c6b598c01887d88d935e728d221f4506e");
  ypc::bytes skey = skey_hex.as<ypc::bytes>();
  uint8_t pkey[64];
  uint32_t ret = ypc::crypto::sm2_ecc::generate_pkey_from_skey(
      skey.data(), skey.size(), pkey, 64);
  EXPECT_EQ(ret, 0);
  ypc::bytes expect_pkey(64);
  get_expected_pkey(skey, expect_pkey);
  EXPECT_TRUE(memcmp(pkey, expect_pkey.data(), 64) == 0);
}

TEST(test_sm2_ecc, get_signature_size) {
  EXPECT_EQ(ypc::crypto::sm2_ecc::get_signature_size(), 64);
}

TEST(test_sm2_ecc, sign) {
  ypc::hex_bytes skey_hex(
      "d05fae562edcf8a854e37383b393c9c09067a96df8643644c32901a50b25e382");
  ypc::bytes skey = skey_hex.as<ypc::bytes>();
  std::string data = "f3cb5fcdb1266ed474011d547e87bc1adb0372117aa33dcca6ab3f04b91d283eecf710e1e9a2748b131f15ababd6e2a37675288bd1dae78cb51f3cdfbda55417";
  uint8_t hash[32];
  uint32_t ret = ypc::crypto::sm3_hash::msg_hash((const uint8_t *)&data[0],
                                                 data.size(), hash, 32);
  uint8_t sig[64];
  ret = ypc::crypto::sm2_ecc::sign_message(skey.data(), skey.size(), hash, 32,
                                           sig, 64);
  ypc::bytes expect_pkey(64);
  get_expected_pkey(skey, expect_pkey);
  ret = ypc::crypto::sm2_ecc::verify_signature(hash, 32, sig, 64,
                                               expect_pkey.data(), 64);

  for (int i = 0; i < 64; i++) {
    printf("%02x", *(sig + i));
  }
  std::cout << std::endl;
  EXPECT_EQ(ret, 0);

  printf("1\n");

   ypc::bytes false_sig =
      ypc::hex_bytes(
          "bcebe54da5082467e5946b9c7bce8ca64bb3025574a0e0ed4eaeec5a7099d81b9ae496e0d4d8ef1b03d2ce5abc5a64806fad321c44a3f987e899491c6782d786")
          .as<ypc::bytes>();
  //bcebe54da5082467e5946b9c7bce8ca64bb3025574a0e0ed4eaeec5a7099d81b9ae496e0d4d8ef1b03d2ce5abc5a64806fad321c44a3f987e899491c6782d787

  uint32_t fail_res = ypc::crypto::sm2_ecc::verify_signature(hash, 32, false_sig.data(), 64,
                                               expect_pkey.data(), 64);

  EXPECT_EQ(fail_res, stbox::stx_status::sm2_get_false_sign);
}


TEST(test_sm2_ecc, ecdh_shared_key) {
  ypc::hex_bytes skey_hex_a(
      "4f16ab84f1d146f036332f30cc00d76c6b598c01887d88d935e728d221f4506e");
  ypc::bytes skey_a = skey_hex_a.as<ypc::bytes>();
  ypc::bytes expect_pkey_a(64);
  get_expected_pkey(skey_a, expect_pkey_a);
  uint8_t shared_key_a[16], shared_key_b[16];

  ypc::hex_bytes skey_hex_b(
      "70c39e6e85f850193a623178b8bd4c798a36e62e71bb5ca106768246c2cb8baf");
  ypc::bytes skey_b = skey_hex_b.as<ypc::bytes>();
  ypc::bytes expect_pkey_b(64);
  get_expected_pkey(skey_b, expect_pkey_b);

  uint32_t ret = ypc::crypto::sm2_ecc::ecdh_shared_key(skey_a.data(), 32,
                                                expect_pkey_b.data(), 64,
                                                shared_key_a, 16);

  ret = ypc::crypto::sm2_ecc::ecdh_shared_key(skey_b.data(), 32,
                                                expect_pkey_a.data(), 64,
                                                shared_key_b, 16);
  EXPECT_TRUE(memcmp(shared_key_a, shared_key_b, 16) == 0);
  EXPECT_EQ(ret, 0);
}

TEST(test_sm4_aes, get_cipher_size) {
  std::string data = "hello";
  uint32_t data_size = data.size();
  EXPECT_EQ(ypc::crypto::sm4_aes::get_cipher_size(data_size), data_size + 12);
}

TEST(test_sm4_aes, encrypt_and_decrypt_with_prefix) {
  ypc::bytes key("k3Men*p/2.3j4abB");
  std::string data = "this|is|a|test|message";
  uint32_t data_size = data.size();
  uint32_t prefix = 0x1;
  uint32_t cipher_size = ypc::crypto::sm4_aes::get_cipher_size(data_size);
  uint8_t cipher[cipher_size] = {0};
  uint8_t out_mac[16] = {0};

  uint32_t ret = ypc::crypto::sm4_aes::encrypt_with_prefix(
      key.data(), key.size(), (const uint8_t *)&data[0], data_size, prefix,
      cipher, cipher_size, out_mac);
  EXPECT_EQ(ret, 0);

  std::string decrypted_data(data.size(), '0');
  ret = ypc::crypto::sm4_aes::decrypt_with_prefix(
      key.data(), key.size(), cipher, cipher_size, prefix,
      (uint8_t *)&decrypted_data[0], data_size, out_mac);
  EXPECT_EQ(ret, 0);
  EXPECT_EQ(data, decrypted_data);
}

TEST(test_sm4_aes, gcm_encrypt_decrypt) {
  ypc::bytes skey(32);
  ypc::crypto::sm2_ecc::gen_private_key(skey.size(), skey.data());
  ypc::bytes key(skey.data(), 16);

  std::string data = "this|is|a|test|message";
  std::string msg(data.size(), '0');
  // uint32_t cipher_size = ypc::crypto::sm4_aes::get_cipher_size(data.size());
  // std::cout << "data size: " << data.size() << ", cipher size: " <<
  // cipher_size
  //<< std::endl;
  // uint8_t cipher[cipher_size] = {0};
  uint8_t cipher[data.size()] = {0};
  uint8_t tag[16] = {0};
  // encrypt
  SM4_KEY sm4_key;
  sm4_set_encrypt_key(&sm4_key, key.data());
  // size_t sm4_key_size = sizeof(SM4_KEY);
  // uint8_t encrypt_key[sm4_key_size];
  // memcpy(encrypt_key, &sm4_key, sm4_key_size);
  // show_hex(encrypt_key, sm4_key_size);
  char aad[64] = {0};
  // uint8_t *p_iv_text = cipher + data.size();
  uint8_t p_iv_text[12] = {0};
  int ret =
      sm4_gcm_encrypt(&sm4_key, p_iv_text, 12, (const uint8_t *)aad, 64,
                      (const uint8_t *)&data[0], data.size(), cipher, 16, tag);
  EXPECT_EQ(ret, 1);

  // decrypt
  sm4_set_encrypt_key(&sm4_key, key.data());
  ret = sm4_gcm_decrypt(&sm4_key, p_iv_text, 12, (const uint8_t *)aad, 64,
                        cipher, data.size(), tag, 16, (uint8_t *)&msg[0]);
  EXPECT_EQ(ret, 1);
  EXPECT_EQ(msg, data);

  // Tampered tag must be rejected
  tag[0] ^= 0x01;
  ret = sm4_gcm_decrypt(&sm4_key, p_iv_text, 12, (const uint8_t *)aad, 64,
                        cipher, data.size(), tag, 16, (uint8_t *)&msg[0]);
  EXPECT_EQ(ret, -1);
}

TEST(test_sm4_aes, rfc8998_sm4_gcm_kat) {
  // RFC 8998 Appendix A.1 official SM4-GCM test vector
  ypc::bytes key =
      ypc::hex_bytes("0123456789abcdeffedcba9876543210").as<ypc::bytes>();
  ypc::bytes iv =
      ypc::hex_bytes("00001234567800000000abcd").as<ypc::bytes>();
  ypc::bytes aad =
      ypc::hex_bytes("feedfacedeadbeeffeedfacedeadbeefabaddad2")
          .as<ypc::bytes>();
  ypc::bytes pt =
      ypc::hex_bytes(
          "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb"
          "ccccccccccccccccdddddddddddddddd"
          "eeeeeeeeeeeeeeeeffffffffffffffff"
          "eeeeeeeeeeeeeeeeaaaaaaaaaaaaaaaa")
          .as<ypc::bytes>();
  ypc::bytes expect_ct =
      ypc::hex_bytes(
          "17f399f08c67d5ee19d0dc9969c4bb7d"
          "5fd46fd3756489069157b282bb200735"
          "d82710ca5c22f0ccfa7cbf93d496ac15"
          "a56834cbcf98c397b4024a2691233b8d")
          .as<ypc::bytes>();
  ypc::bytes expect_tag =
      ypc::hex_bytes("83de3541e4c2b58177e065a9bf7b62ec").as<ypc::bytes>();

  SM4_KEY sm4_key;
  sm4_set_encrypt_key(&sm4_key, key.data());
  ypc::bytes ct(pt.size());
  uint8_t tag[16] = {0};
  EXPECT_EQ(sm4_gcm_encrypt(&sm4_key, iv.data(), iv.size(), aad.data(),
                            aad.size(), pt.data(), pt.size(), ct.data(),
                            sizeof(tag), tag),
            1);
  EXPECT_EQ(ct, expect_ct);
  EXPECT_EQ(memcmp(tag, expect_tag.data(), sizeof(tag)), 0);

  ypc::bytes dec(pt.size());
  EXPECT_EQ(sm4_gcm_decrypt(&sm4_key, iv.data(), iv.size(), aad.data(),
                            aad.size(), ct.data(), ct.size(), tag, sizeof(tag),
                            dec.data()),
            1);
  EXPECT_EQ(dec, pt);
}

TEST(test_sm4_aes, nist_sp800_38d_aes128_gcm_kat) {
  // NIST SP 800-38D Test Case 4 (AES-128-GCM)
  ypc::bytes key =
      ypc::hex_bytes("feffe9928665731c6d6a8f9467308308").as<ypc::bytes>();
  ypc::bytes iv =
      ypc::hex_bytes("cafebabefacedbaddecaf888").as<ypc::bytes>();
  ypc::bytes aad =
      ypc::hex_bytes("feedfacedeadbeeffeedfacedeadbeefabaddad2")
          .as<ypc::bytes>();
  ypc::bytes pt =
      ypc::hex_bytes(
          "d9313225f88406e5a55909c5aff5269a"
          "86a7a9531534f7da2e4c303d8a318a72"
          "1c3c0c95956809532fcf0e2449a6b525"
          "b16aedf5aa0de657ba637b39")
          .as<ypc::bytes>();
  ypc::bytes expect_ct =
      ypc::hex_bytes(
          "42831ec2217774244b7221b784d0d49c"
          "e3aa212f2c02a4e035c17e2329aca12e"
          "21d514b25466931c7d8f6a5aac84aa05"
          "1ba30b396a0aac973d58e091")
          .as<ypc::bytes>();
  ypc::bytes expect_tag =
      ypc::hex_bytes("5bc94fbc3221a5db94fae95ae7121a47").as<ypc::bytes>();

  AES_KEY aes_key;
  aes_set_encrypt_key(&aes_key, key.data(), 16);
  ypc::bytes ct(pt.size());
  uint8_t tag[16] = {0};
  EXPECT_EQ(aes_gcm_encrypt(&aes_key, iv.data(), iv.size(), aad.data(),
                            aad.size(), pt.data(), pt.size(), ct.data(),
                            sizeof(tag), tag),
            1);
  EXPECT_EQ(ct, expect_ct);
  EXPECT_EQ(memcmp(tag, expect_tag.data(), sizeof(tag)), 0);

  ypc::bytes dec(pt.size());
  EXPECT_EQ(aes_gcm_decrypt(&aes_key, iv.data(), iv.size(), aad.data(),
                            aad.size(), ct.data(), ct.size(), tag, sizeof(tag),
                            dec.data()),
            1);
  EXPECT_EQ(dec, pt);
}

TEST(test_sm2_ecc, sm2_compute_z_and_za_signature) {
  ypc::bytes skey1 =
      ypc::hex_bytes(
          "4f16ab84f1d146f036332f30cc00d76c6b598c01887d88d935e728d221f4506e")
          .as<ypc::bytes>();
  ypc::bytes skey2 =
      ypc::hex_bytes(
          "70c39e6e85f850193a623178b8bd4c798a36e62e71bb5ca106768246c2cb8baf")
          .as<ypc::bytes>();
  ypc::bytes pkey1(64), pkey2(64);
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::generate_pkey_from_skey(skey1, pkey1),
            0u);
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::generate_pkey_from_skey(skey2, pkey2),
            0u);

  SM2_POINT pt1 = {}, pt2 = {};
  memcpy(&pt1, pkey1.data(), 64);
  memcpy(&pt2, pkey2.data(), 64);
  uint8_t z1[32] = {0}, z2[32] = {0};
  EXPECT_EQ(sm2_compute_z(z1, &pt1, SM2_DEFAULT_ID, SM2_DEFAULT_ID_LENGTH), 1);
  EXPECT_EQ(sm2_compute_z(z2, &pt2, SM2_DEFAULT_ID, SM2_DEFAULT_ID_LENGTH), 1);
  // Different public keys must yield different ZA values with default ID
  EXPECT_NE(memcmp(z1, z2, 32), 0);

  // Verify ZA matches SM3(0x0080 || "1234567812345678" || a || b || Gx || Gy || Px || Py)
  ypc::bytes z_input =
      ypc::hex_bytes(
          "008031323334353637383132333435363738"
          "fffffffeffffffffffffffffffffffffffffffff00000000fffffffffffffffc"
          "28e9fa9e9d9f5e344d5a9e4bcf6509a7f39789f515ab8f92ddbcbd414d940e93"
          "32c4ae2c1f1981195f9904466a39c9948fe30bbff2660be1715a4589334c74c7"
          "bc3736a2f4f6779c59bdcee36b692153d0a9877cc62a474002df32e52139f0a0")
          .as<ypc::bytes>() +
      pkey1;
  ypc::bytes expected_z;
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::hash_256(z_input, expected_z), 0u);
  EXPECT_EQ(memcmp(z1, expected_z.data(), 32), 0);

  // gmssl_sgx_crypto::sign_message / verify_signature must bind ZA per GB/T 32918.2
  ypc::bytes msg("Fidelius SM2 ZA signature test");
  ypc::bytes sig;
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::sign_message(skey1, msg, sig), 0u);
  EXPECT_EQ(sig.size(), 64u);
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::verify_signature(msg, sig, pkey1), 0u);
  // Wrong public key must fail
  EXPECT_NE(ypc::crypto::gmssl_sgx_crypto::verify_signature(msg, sig, pkey2), 0u);
  // Raw SM3(M) without ZA must NOT verify a ZA-bound signature
  ypc::bytes raw_hash;
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::hash_256(msg, raw_hash), 0u);
  EXPECT_NE(ypc::crypto::sm2_ecc::verify_signature(
                raw_hash.data(), raw_hash.size(), sig.data(), sig.size(),
                pkey1.data(), pkey1.size()),
            0u);
  // SM3(ZA || M) MUST verify via low-level sm2_ecc::verify_signature
  ypc::bytes za_msg_hash;
  EXPECT_EQ(ypc::crypto::gmssl_sgx_crypto::hash_256(expected_z + msg, za_msg_hash),
            0u);
  EXPECT_EQ(ypc::crypto::sm2_ecc::verify_signature(
                za_msg_hash.data(), za_msg_hash.size(), sig.data(), sig.size(),
                pkey1.data(), pkey1.size()),
            0u);
}

TEST(test_sm4_aes, get_data_size) {
  ypc::bytes cipher =
      ypc::hex_bytes(
          "943fac246391f0653d32a92c9820e36c3e66d6672a83e2a93d18451caae0b2c1dba8")
          .as<ypc::bytes>();
  uint32_t cipher_size = cipher.size();
  EXPECT_EQ(ypc::crypto::sm4_aes::get_data_size(cipher_size), cipher_size - 12);
  EXPECT_EQ(ypc::crypto::sm4_aes::get_data_size(4), 0u);
}
