#include "ypc/common/byte/base64.h"
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>
#include <vector>

TEST(test_base64, encode_decode) {
  std::vector<std::string> in(
      {"", "f", "fo", "foo", "foob", "fooba", "foobar"});
  std::vector<std::string> out(
      {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"});
  for (size_t i = 0; i < in.size(); i++) {
    auto ret = base64_encode(in[i]);
    EXPECT_EQ(ret, out[i]);
  }
  for (size_t i = 0; i < out.size(); i++) {
    std::string output = base64_decode(out[i]);
    EXPECT_EQ(in[i], output);
  }
}

TEST(test_base64, decode_failed) {
  // Valid padded 8-char base64 round-trips cleanly
  const std::string valid = base64_decode(std::string("nQB/pZw=", 8));
  EXPECT_EQ(base64_encode(valid), "nQB/pZw=");

  // Embedded NUL, non-base64 characters, and mid-string padding must throw
  EXPECT_THROW(base64_decode(std::string("nQB/pZw=\0invalid", 16)),
               std::runtime_error);
  EXPECT_THROW(base64_decode(std::string("nQB/pZw=invalid", 15)),
               std::runtime_error);
  EXPECT_THROW(base64_decode(std::string("!!!invalid!!!")), std::runtime_error);
}

TEST(test_base64, invalid_len_mod4_eq_1) {
  EXPECT_THROW(base64_decode(std::string("a")), std::runtime_error);
  EXPECT_THROW(base64_decode(std::string("aaaaa")), std::runtime_error);
}
