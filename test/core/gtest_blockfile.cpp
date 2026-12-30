#include "gtest_common.h"
#include "ypc/core/blockfile.h"
#include <functional>
#include <gtest/gtest.h>
#include <random>

    // typedef ypc::blockfile<0x4788d13e7fefe21f, 1024 * 1024,
    // 256 * ypc::max_item_size>
    // bft;
    typedef ypc::blockfile<0x29384792, 16, 1024, 1024> bft;

    TEST(test_blockfile, simple) { ypc::blockfile<0x29384792, 16, 1024, 1024> t; }

    void test_1_data(const ypc::bytes &k) {
      bft f;
      f.open_for_write("tf1");

      f.append_item(k.data(), k.size());
      f.close();
      f.open_for_read("tf1");
      std::unique_ptr<char[]> buf(new char[bft::BlockSizeLimit]);
      size_t buf_size;
      auto ret = f.next_item(buf.get(), bft::BlockSizeLimit, buf_size);
      if (ret == bft::small_buf) {
        buf.reset(new char[buf_size]);
        ret = f.next_item(buf.get(), buf_size, buf_size);
      }
      bool t = ret == bft::succ;
      EXPECT_EQ(t, true);
      EXPECT_EQ(buf_size, k.size());
      ypc::bytes k_prime(buf.get(), buf_size);
      EXPECT_TRUE(k == k_prime);

      t = f.next_item(buf.get(), bft::BlockSizeLimit, buf_size) == bft::succ;
      EXPECT_EQ(t, false);
      f.close();
}


TEST(test_blockfile, 1_data) {
  // not exceed length

  test_1_data(ypc::bytes("123456"));
  test_1_data(random_string(2048));
  // exceed length
}

TEST(test_blockfile, many_small_data) {

  bft f1;
  test_m_data(f1, "tf2", 150, 128);
  bft f2;
  test_m_data(f2, "tf3", 16, 1023);
}

TEST(test_blockfile, many_large_data) {
  bft f1;
  test_m_data(f1, "tf4", 150, 1023);
}

TEST(test_blockfile, small_buf_and_readonly_close) {
  bft f;
  ypc::bytes item1("first-blockfile-item");
  ypc::bytes item2("second-blockfile-item-longer");
  f.open_for_write("tf_small");
  EXPECT_EQ(f.append_item(item1.data(), item1.size()), bft::succ);
  EXPECT_EQ(f.append_item(item2.data(), item2.size()), bft::succ);
  f.close();

  f.open_for_read("tf_small");
  size_t out_size = 0;
  // Query size with nullptr buffer -> invalid_buf, must rewind cleanly
  EXPECT_EQ(f.next_item(nullptr, 0, out_size), bft::invalid_buf);
  EXPECT_EQ(out_size, item1.size());
  // Small buffer -> small_buf, must rewind cleanly
  char tiny[4] = {0};
  EXPECT_EQ(f.next_item(tiny, sizeof(tiny), out_size), bft::small_buf);
  EXPECT_EQ(out_size, item1.size());
  // Now read item1 and item2 cleanly, followed by eof
  std::vector<char> buf(64);
  EXPECT_EQ(f.next_item(buf.data(), buf.size(), out_size), bft::succ);
  EXPECT_EQ(ypc::bytes(buf.data(), out_size), item1);
  EXPECT_EQ(f.next_item(buf.data(), buf.size(), out_size), bft::succ);
  EXPECT_EQ(ypc::bytes(buf.data(), out_size), item2);
  EXPECT_EQ(f.next_item(buf.data(), buf.size(), out_size), bft::eof);
  f.close();

  // Reopen after read-only close to verify file was not corrupted
  f.open_for_read("tf_small");
  EXPECT_EQ(f.item_number(), 2u);
  EXPECT_EQ(f.next_item(buf.data(), buf.size(), out_size), bft::succ);
  EXPECT_EQ(ypc::bytes(buf.data(), out_size), item1);
  f.close();
}

TEST(test_blockfile, exceed_block_num) {}
