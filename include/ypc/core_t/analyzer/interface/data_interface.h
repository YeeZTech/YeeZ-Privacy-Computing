#pragma once
#include "ypc/core_t/analyzer/interface/keymgr_interface.h"
#include "ypc/core_t/analyzer/internal/data_streams/multi_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/noinput_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/raw_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/sealed_data_stream.h"
#include "ypc/core_t/analyzer/internal/keymgr_session.h"
#include "ypc/core_t/analyzer/raw_data_provider.h"
#include "ypc/core_t/analyzer/sealed_data_provider.h"
#include "ypc/core_t/analyzer/var/data_source_var.h"
#include "ypc/corecommon/nt_cols.h"
#include "ypc/corecommon/package.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_status.h"
#include <cstring>
#include <set>

namespace ypc {
namespace internal {

template <typename Crypto, typename DataSession> class data_interface {};

template <typename Crypto>
class data_interface<Crypto, raw_data_stream>
    : virtual public data_source_var<raw_data_stream> {
public:
  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {
    if (len > 0 && data_source_info == nullptr) {
      return stbox::stx_status::invalid_parameter;
    }
    // in this case, @data_source_info is data hash
    m_datasource.reset(
        new raw_data_provider<Crypto>(stbox::bytes(data_source_info, len)));
    return stbox::stx_status::success;
  }
  uint32_t check_actual_data_hash() {
    auto *p = m_datasource.get();
    if (p == nullptr) {
      return stbox::stx_status::data_source_not_set;
    }
    if (p->data_hash() != p->expect_data_hash()) {
      LOG(ERROR) << "actual data hash does not match expected data hash";
      return stbox::stx_status::data_hash_not_same_as_expect;
    }
    return stbox::stx_status::success;
  }
  void reset_data_source() {
    m_datasource.reset();
    m_ds_use_pkey = stbox::bytes();
  }
};

template <typename Crypto>
class data_interface<Crypto, noinput_data_stream>
    : virtual public data_source_var<noinput_data_stream> {
public:
  uint32_t check_actual_data_hash() { return stbox::stx_status::success; }
  void reset_data_source() {}
};

template <typename Crypto>
class data_interface<Crypto, sealed_data_stream>
    : virtual public data_source_var<sealed_data_stream>,
      virtual public keymgr_interface<Crypto>,
      virtual public keymgr_session {
  typedef keymgr_interface<Crypto> keymgr_interface_t;

public:
  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {
    if (data_source_info == nullptr && len > 0) {
      return stbox::stx_status::invalid_parameter;
    }
    using ntt = nt<stbox::bytes>;
    auto pkg = make_package<typename cast_obj_to_package<
        ntt::sealed_data_info_t>::type>::from_bytes(data_source_info, len);
    if (pkg.get<ntt::pkey>().empty()) {
      return stbox::stx_status::invalid_parameter;
    }
    auto ret = keymgr_session::init_keymgr_session();
    if (ret) {
      LOG(ERROR) << "init_keymgr_session failed: " << stbox::status_string(ret);
      return ret;
    }
    stbox::bytes private_key, dian_pkey;
    stbox::scope_guard _wipe_skey([&private_key]() {
      if (!private_key.empty()) {
        memset_s(private_key.data(), private_key.size(), 0, private_key.size());
      }
    });
    ret = keymgr_interface_t::request_private_key_for_public_key(
        pkg.get<ntt::pkey>(), private_key, dian_pkey);
    if (ret) {
      LOG(ERROR) << "request_private_key_for_public_key failed: "
                 << stbox::status_string(ret);
      return ret;
    }

    m_ds_use_pkey = pkg.get<ntt::pkey>() + pkg.get<ntt::data_hash>();
    m_datasource.reset(new sealed_data_provider<Crypto>(
        pkg.get<ntt::data_hash>(), private_key));
    return stbox::stx_status::success;
  }

  uint32_t check_actual_data_hash() {
    auto *p = m_datasource.get();
    if (p == nullptr) {
      return stbox::stx_status::data_source_not_set;
    }
    if (p->data_hash() != p->expect_data_hash()) {
      LOG(ERROR) << "actual data hash does not match expected data hash";
      return stbox::stx_status::data_hash_not_same_as_expect;
    }
    return stbox::stx_status::success;
  }
  void reset_data_source() {
    m_datasource.reset();
    m_ds_use_pkey = stbox::bytes();
  }
};

template <typename Crypto>
class data_interface<Crypto, multi_data_stream>
    : virtual public data_source_var<multi_data_stream>,
      virtual public keymgr_session,
      virtual public keymgr_interface<Crypto> {
  typedef keymgr_interface<Crypto> keymgr_interface_t;

public:
  static constexpr size_t kMaxMultiDataSources = 128;

  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {
    if (data_source_info == nullptr && len > 0) {
      return stbox::stx_status::invalid_parameter;
    }
    using ntt = nt<stbox::bytes>;
    auto pkg = make_package<typename cast_obj_to_package<
        ntt::multi_sealed_data_info_t>::type>::from_bytes(data_source_info,
                                                          len);
    auto infos = pkg.get<ntt::sealed_data_info_vector>();
    if (infos.empty() || infos.size() > kMaxMultiDataSources) {
      LOG(ERROR) << "invalid multi_data_stream source count: " << infos.size();
      return stbox::stx_status::invalid_parameter;
    }
    auto ret = keymgr_session::init_keymgr_session();
    if (ret) {
      LOG(ERROR) << "init_keymgr_session failed: " << stbox::status_string(ret);
      return ret;
    }
    std::vector<std::shared_ptr<data_source_with_dhash>> new_datasource;
    std::vector<stbox::bytes> new_ds_use_pkey;
    std::set<stbox::bytes> seen_sources;
    new_datasource.reserve(infos.size());
    new_ds_use_pkey.reserve(infos.size());
    for (const auto &sdi : infos) {
      const auto &pkey = sdi.get<ntt::pkey>();
      const auto &hash = sdi.get<ntt::data_hash>();
      // Strictly require encrypted (sealed) sources with non-empty pkey & hash
      // and disallow duplicate (pkey, data_hash) entries.
      if (pkey.empty() || hash.empty()) {
        LOG(ERROR) << "multi_data_stream requires non-empty pkey and data_hash";
        return stbox::stx_status::invalid_parameter;
      }
      stbox::bytes key_id = pkey + hash;
      if (!seen_sources.insert(key_id).second) {
        LOG(ERROR) << "duplicate (pkey, data_hash) in multi_data_stream";
        return stbox::stx_status::invalid_parameter;
      }
      stbox::bytes private_key;
      stbox::bytes dian_pkey;
      stbox::scope_guard _wipe_skey([&private_key]() {
        if (!private_key.empty()) {
          memset_s(private_key.data(), private_key.size(), 0,
                   private_key.size());
        }
      });
      ret = keymgr_interface_t::request_private_key_for_public_key(
          pkey, private_key, dian_pkey);
      if (ret != 0) {
        LOG(ERROR) << "request_private_key_for_public_key for data hash "
                   << hash << " failed: " << stbox::status_string(ret);
        return ret;
      }
      new_ds_use_pkey.push_back(std::move(key_id));
      new_datasource.push_back(std::shared_ptr<data_source_with_dhash>(
          new sealed_data_provider<Crypto>(hash, private_key)));
    }
    m_datasource = std::move(new_datasource);
    m_ds_use_pkey = std::move(new_ds_use_pkey);
    return stbox::stx_status::success;
  }

  uint32_t check_actual_data_hash() {
    if (m_datasource.empty()) {
      return stbox::stx_status::data_source_not_set;
    }
    for (const auto &ds : m_datasource) {
      if (ds == nullptr) {
        return stbox::stx_status::data_source_not_set;
      }
      if (ds->data_hash() != ds->expect_data_hash()) {
        LOG(ERROR) << "actual data hash does not match expected data hash";
        return stbox::stx_status::data_hash_not_same_as_expect;
      }
    }
    return stbox::stx_status::success;
  }
  void reset_data_source() {
    m_datasource.clear();
    m_ds_use_pkey.clear();
  }
};
} // namespace internal
} // namespace ypc
