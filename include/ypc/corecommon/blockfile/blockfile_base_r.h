#pragma once
#include "ypc/common/limits.h"
#include "ypc/corecommon/blockfile/blockfile_interface.h"
#include "ypc/corecommon/blockfile/traits.h"
#include "ypc/corecommon/exceptions.h"
#include <cassert>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef HPDA_DEBUG
#include <glog/logging.h>
#endif
#ifdef YPC_SGX
#include "ypc/stbox/tsgx/log.h"
#else
#include <glog/logging.h>

#endif

namespace ypc {
namespace internal {
template <typename Header_t, typename File_t, uint64_t MagicNumber_t,
          uint64_t VersionNumber_t, uint64_t BlockNumLimit_t,
          uint64_t ItemNumPerBlockLimit_t>
class blockfile_impl_r : public blockfile_interface {
public:
  const static uint64_t MagicNumber = MagicNumber_t;
  const static uint64_t VersionNumber = VersionNumber_t;
  const static uint64_t BlockNumLimit = BlockNumLimit_t;
  const static uint64_t ItemNumPerBlockLimit = ItemNumPerBlockLimit_t;
  const static uint64_t BlockSizeLimit =
      ItemNumPerBlockLimit * ypc::utc::max_item_size;
  enum { succ = 0, eof = 1, invalid_buf = 2, small_buf = 3 };
  using ftt = file_traits<File_t>;

  blockfile_impl_r()
      : m_file(), m_file_path(), m_header(), m_is_header_valid(false),
        m_is_block_info_valid(false), m_is_write(false), m_cur_item_index(0),
        m_block_infos() {}

  blockfile_impl_r(const blockfile_impl_r &) = delete;
  blockfile_impl_r(blockfile_impl_r &&) = delete;
  blockfile_impl_r &operator=(const blockfile_impl_r &) = delete;
  blockfile_impl_r &operator=(blockfile_impl_r &&) = delete;
  virtual ~blockfile_impl_r() {
    if (m_file.is_open()) {
      try {
        close();
      } catch (...) {
      }
    }
  }

  virtual void open_for_read(const char *file_path) {
    if (file_path == nullptr) {
      throw std::invalid_argument("blockfile::open_for_read null path");
    }
    if (m_file.is_open()) {
      throw std::runtime_error("already open");
    }
    m_file_path = std::string(file_path);
    m_file.open(file_path, ftt::in | ftt::binary);
    if (!m_file.is_open()) {
      throw file_open_failure(m_file_path, "blockfile::open_for_read");
    }
    m_is_write = false;
    m_is_header_valid = false;
    m_is_block_info_valid = false;
    m_header = Header_t{};
    m_block_infos.clear();
    m_cur_item_index = 0;
    try {
      reset_read_item();
    } catch (...) {
      m_file.close();
      m_is_header_valid = false;
      m_is_block_info_valid = false;
      m_block_infos.clear();
      throw;
    }
  }

  virtual void open_for_write(const char *file_path) {
    if (file_path == nullptr) {
      throw std::invalid_argument("blockfile::open_for_write null path");
    }
    if (m_file.is_open()) {
      throw std::runtime_error("already open");
    }
    m_file_path = std::string(file_path);
    m_file.open(file_path, ftt::out | ftt::binary);
    if (!m_file.is_open()) {
      throw file_open_failure(m_file_path, "blockfile::open_for_write");
    }
    m_is_write = true;
    m_header = Header_t{};
    m_header.magic_number = MagicNumber;
    m_header.version_number = VersionNumber;
    m_is_header_valid = true;
    m_is_block_info_valid = true;
    m_block_infos.clear();
    m_cur_item_index = 0;
  }

  template <typename ByteType>
  int append_item(const ByteType *data, size_t len) {
    static_assert(sizeof(ByteType) == 1);
    return append_item((const char *)data, len);
  }

  virtual int append_item(const char *data, size_t len) {
    if (!m_file.is_open() || !m_is_write) {
      throw std::runtime_error("blockfile not open for write");
    }
    if (data == nullptr && len > 0) {
      return invalid_buf;
    }
    const uint64_t max_pos =
        static_cast<uint64_t>(std::numeric_limits<long int>::max());
    if (len > max_pos - sizeof(len)) {
      throw std::runtime_error("blockfile item too large");
    }
    const uint64_t entry_size = static_cast<uint64_t>(len) + sizeof(len);
    const uint64_t cur_end =
        m_block_infos.empty()
            ? 0
            : static_cast<uint64_t>(m_block_infos.back().end_file_pos);
    if (entry_size > max_pos - cur_end) {
      throw std::runtime_error("blockfile file offset overflow");
    }

    const bool need_new_block =
        m_block_infos.empty() ||
        (m_block_infos.back().end_item_index -
             m_block_infos.back().start_item_index >=
         ItemNumPerBlockLimit);
    if (need_new_block && m_header.block_number >= BlockNumLimit) {
      throw std::runtime_error("blockfile block number exceeds limit");
    }

    m_file.clear();
    m_file.seekp(static_cast<long int>(cur_end), ftt::beg);
    m_file.write(reinterpret_cast<const char *>(&len), sizeof(len));
    if (len > 0) {
      m_file.write(data, len);
    }
    if (m_file.fail()) {
      throw std::runtime_error("blockfile write failed");
    }

    m_header.item_number++;
    m_header.magic_number = MagicNumber;
    m_header.version_number = VersionNumber;

    if (m_block_infos.empty()) {
      block_info bi{};
      bi.start_item_index = 0;
      bi.end_item_index = 1;
      bi.start_file_pos = 0;
      bi.end_file_pos = static_cast<long int>(entry_size);
      m_block_infos.push_back(bi);
      m_header.block_number++;
    } else if (need_new_block) {
      block_info bi{};
      bi.start_item_index = m_block_infos.back().end_item_index;
      bi.end_item_index = bi.start_item_index + 1;
      bi.start_file_pos = m_block_infos.back().end_file_pos;
      bi.end_file_pos = static_cast<long int>(cur_end + entry_size);
      m_block_infos.push_back(bi);
      m_header.block_number++;
    } else {
      auto &back = m_block_infos.back();
      back.end_item_index += 1;
      back.end_file_pos = static_cast<long int>(cur_end + entry_size);
    }
    return succ;
  }

  virtual void reset_read_item() {
    if (!m_file.is_open() || m_is_write) {
      throw std::runtime_error("blockfile not open for read");
    }
    m_file.clear();
    read_header();
    read_all_block_info();
    m_file.seekg(0, ftt::beg);
    m_cur_item_index = 0;
  }

  virtual int next_item(char *buf, size_t in_size, size_t &out_size) {
    out_size = 0;
    if (!m_file.is_open() || m_is_write) {
      return eof;
    }
    if (!m_is_header_valid) {
      read_header();
    }
    if (!m_is_block_info_valid) {
      read_all_block_info();
    }
    if (m_cur_item_index >= m_header.item_number || m_file.eof()) {
      return eof;
    }
    const uint64_t data_end_pos =
        m_block_infos.empty()
            ? 0
            : static_cast<uint64_t>(m_block_infos.back().end_file_pos);
    auto pos_before = m_file.tellg();
    if (pos_before < 0 ||
        static_cast<uint64_t>(pos_before) > data_end_pos ||
        data_end_pos - static_cast<uint64_t>(pos_before) < sizeof(size_t)) {
      return eof;
    }

    size_t len = 0;
    m_file.read(reinterpret_cast<char *>(&len), sizeof(len));
    if (m_file.eof() || m_file.fail()) {
      return eof;
    }
    const uint64_t pos_after_len =
        static_cast<uint64_t>(pos_before) + sizeof(len);
    if (len > data_end_pos - pos_after_len) {
      throw invalid_blockfile();
    }

    out_size = len;
    if (buf == nullptr) {
      m_file.seekg(-static_cast<int64_t>(sizeof(len)), ftt::cur);
      return invalid_buf;
    }
    if (in_size < len) {
      m_file.seekg(-static_cast<int64_t>(sizeof(len)), ftt::cur);
      return small_buf;
    }

    if (len > 0) {
      m_file.read(buf, len);
      if (m_file.eof() || m_file.fail()) {
        out_size = 0;
        return eof;
      }
    }
    m_cur_item_index++;
    return succ;
  }

  virtual uint64_t item_number() {
    if (!m_is_header_valid) {
      read_header();
    }
    return m_header.item_number;
  }

  virtual void close() {
    if (!m_file.is_open()) {
      m_is_header_valid = false;
      m_is_block_info_valid = false;
      m_is_write = false;
      m_cur_item_index = 0;
      m_header = Header_t{};
      m_block_infos.clear();
      return;
    }
    if (m_is_write) {
      if (!m_block_infos.empty()) {
        // write block info
        auto &back = m_block_infos.back();
        m_file.seekp(back.end_file_pos, ftt::beg);
        for (auto &bi : m_block_infos) {
          m_file.write(reinterpret_cast<const char *>(&bi), sizeof(bi));
        }
      } else {
        m_header.magic_number = MagicNumber;
        m_header.version_number = VersionNumber;
        m_file.seekp(0, ftt::beg);
      }
      // write header
      m_file.write(reinterpret_cast<const char *>(&m_header), sizeof(m_header));
    }

    m_is_header_valid = false;
    m_is_block_info_valid = false;
    m_is_write = false;
    m_cur_item_index = 0;
    m_header = Header_t{};
    m_block_infos.clear();
    m_file.close();
  }

  const File_t &file() const { return m_file; }
  File_t &file() { return m_file; }

protected:
  void read_header() {
    if (m_is_header_valid) {
      return;
    }
    auto prev = m_file.tellg();
    // empty file
    m_file.seekg(0, ftt::end);
    auto len = m_file.tellg();
    if (len < 0) {
      throw invalid_blockfile();
    }
    if (len == 0) {
      m_header = Header_t{};
      m_is_header_valid = true;
      if (prev >= 0) {
        m_file.seekg(prev, ftt::beg);
      }
      return;
    }
    if (static_cast<uint64_t>(len) < sizeof(Header_t)) {
      throw invalid_blockfile();
    }

    m_file.seekg(-static_cast<int64_t>(sizeof(Header_t)), ftt::end);
    m_file.read(reinterpret_cast<char *>(&m_header), sizeof(Header_t));
    if (m_file.fail() || m_file.eof() || m_header.magic_number != MagicNumber ||
        m_header.block_number > BlockNumLimit ||
        m_header.block_number >
            std::numeric_limits<uint64_t>::max() / sizeof(block_info)) {
      throw invalid_blockfile();
    }
    const uint64_t block_infos_bytes =
        m_header.block_number * sizeof(block_info);
    if (block_infos_bytes > static_cast<uint64_t>(len) - sizeof(Header_t)) {
      throw invalid_blockfile();
    }
    m_is_header_valid = true;
    if (prev >= 0) {
      m_file.seekg(prev, ftt::beg);
    }
  }

  void read_all_block_info() {
    read_header();
    if (m_is_block_info_valid) {
      return;
    }
    m_block_infos.clear();
    if (m_header.block_number == 0) {
      m_is_block_info_valid = true;
      return;
    }
    auto prev = m_file.tellg();
    m_file.seekg(0, ftt::end);
    auto file_len = m_file.tellg();
    if (file_len < 0) {
      throw invalid_blockfile();
    }
    const uint64_t trailer_size =
        sizeof(Header_t) + m_header.block_number * sizeof(block_info);
    if (static_cast<uint64_t>(file_len) < trailer_size) {
      throw invalid_blockfile();
    }
    const uint64_t data_region_end =
        static_cast<uint64_t>(file_len) - trailer_size;
    m_file.seekg(static_cast<int64_t>(data_region_end), ftt::beg);
    m_block_infos.reserve(m_header.block_number);
    for (uint64_t i = 0; i < m_header.block_number; ++i) {
      block_info bi{};
      m_file.read(reinterpret_cast<char *>(&bi), sizeof(bi));
      if (m_file.fail() || m_file.eof() || bi.start_file_pos < 0 ||
          bi.end_file_pos < bi.start_file_pos ||
          static_cast<uint64_t>(bi.end_file_pos) > data_region_end) {
        m_block_infos.clear();
        throw invalid_blockfile();
      }
      m_block_infos.push_back(bi);
    }
    m_is_block_info_valid = true;
    if (prev >= 0) {
      m_file.seekg(prev, ftt::beg);
    }
  }

protected:
  File_t m_file;
  std::string m_file_path;
  Header_t m_header;
  bool m_is_header_valid;
  bool m_is_block_info_valid;
  bool m_is_write;
  uint64_t m_cur_item_index;
  std::vector<block_info> m_block_infos;
};
} // namespace internal
} // namespace ypc
