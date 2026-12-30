#pragma once
#include "ypc/core_t/analyzer/internal/is_multi_datasource.h"
#include "ypc/core_t/analyzer/var/data_hash_var.h"
#include "ypc/core_t/analyzer/var/data_source_var.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/stx_status.h"
#include <algorithm>
#include <cstring>
#include <vector>

namespace ypc {
namespace internal {

template <typename Crypto, typename DataSession,
          bool has_multi_datasource = is_multi_datasource<DataSession>::value>
class data_hash_interface : virtual public data_hash_var,
                            virtual public data_source_var<DataSession> {
protected:
  void set_data_hash() {
    std::vector<stbox::bytes> rs;
    rs.reserve(data_source_var<DataSession>::m_datasource.size());
    size_t total_size = 0;
    for (const auto &ds : data_source_var<DataSession>::m_datasource) {
      if (ds == nullptr) {
        throw std::runtime_error("null data source in set_data_hash");
      }
      rs.push_back(ds->data_hash());
      total_size += rs.back().size();
    }

    std::sort(
        rs.begin(), rs.end(),
        [](const stbox::bytes &a, const stbox::bytes &b) { return a > b; });

    stbox::bytes joint_bytes(total_size);
    size_t offset = 0;
    for (const auto &r : rs) {
      if (!r.empty()) {
        std::memcpy(joint_bytes.data() + offset, r.data(), r.size());
        offset += r.size();
      }
    }

    if (Crypto::hash_256(joint_bytes, data_hash_var::m_data_hash) != 0) {
      throw std::runtime_error("hash_256 failed in set_data_hash");
    }
#ifdef DEBUG
    LOG(INFO) << "final data hash: " << data_hash_var::m_data_hash;
#endif
  }
  void reset_data_hash() { data_hash_var::m_data_hash = stbox::bytes(); }
};

template <typename Crypto>
class data_hash_interface<Crypto, noinput_data_stream, false> {
protected:
  void set_data_hash() {}
  void reset_data_hash() {}
};

template <typename Crypto, typename DataSession>
class data_hash_interface<Crypto, DataSession, false>
    : virtual public data_hash_var,
      virtual public data_source_var<DataSession> {
  typedef data_source_var<DataSession> data_source_var_t;

protected:
  void set_data_hash() {
    if (data_source_var_t::m_datasource == nullptr) {
      throw std::runtime_error("null data source in set_data_hash");
    }
    data_hash_var::m_data_hash = data_source_var_t::m_datasource->data_hash();
  }
  void reset_data_hash() { data_hash_var::m_data_hash = stbox::bytes(); }
};

} // namespace internal
} // namespace ypc
