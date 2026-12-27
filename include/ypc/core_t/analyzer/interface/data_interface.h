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
#include "ypc/stbox/stx_status.h"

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
        new raw_data_provider(stbox::bytes(data_source_info, len)));
    return stbox::stx_status::success;
  }
  uint32_t check_actual_data_hash() {
    auto *p = m_datasource.get();
    if (p == nullptr) {
      return stbox::stx_status::data_source_not_set;
    }
    if (p->data_hash() != p->expect_data_hash()) {
      LOG(ERROR) << "expect " << p->expect_data_hash() << ", got "
                 << p->data_hash();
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
    using ntt = nt<stbox::bytes>;
    auto pkg = make_package<typename cast_obj_to_package<
        ntt::sealed_data_info_t>::type>::from_bytes(data_source_info, len);
    auto ret = keymgr_session::init_keymgr_session();
    if (ret) {
      LOG(ERROR) << "init_keymgr_session failed: " << stbox::status_string(ret);
      return ret;
    }
    stbox::bytes private_key, dian_pkey;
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
      LOG(ERROR) << "expect " << p->expect_data_hash() << ", got "
                 << p->data_hash();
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
  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {
    using ntt = nt<stbox::bytes>;
    auto pkg = make_package<typename cast_obj_to_package<
        ntt::multi_sealed_data_info_t>::type>::from_bytes(data_source_info,
                                                          len);
    auto ret = keymgr_session::init_keymgr_session();
    if (ret) {
      LOG(ERROR) << "init_keymgr_session failed: " << stbox::status_string(ret);
      return ret;
    }
    auto infos = pkg.get<ntt::sealed_data_info_vector>();
    std::vector<std::shared_ptr<data_source_with_dhash>> new_datasource;
    std::vector<stbox::bytes> new_ds_use_pkey;
    for (auto &sdi : infos) {
      if (!sdi.get<ntt::pkey>().empty()) {
        stbox::bytes private_key;
        stbox::bytes dian_pkey;
        ret = keymgr_interface_t::request_private_key_for_public_key(
            sdi.get<ntt::pkey>(), private_key, dian_pkey);
        auto hash = sdi.get<ntt::data_hash>();
        if (ret != 0) {
          LOG(ERROR) << "request_private_key_for_public_key for data hash "
                     << hash << " failed: " << stbox::status_string(ret);
          return ret;
        }
        new_ds_use_pkey.push_back(sdi.get<ntt::pkey>() +
                                  sdi.get<ntt::data_hash>());
        new_datasource.push_back(std::shared_ptr<data_source_with_dhash>(
            new sealed_data_provider<Crypto>(sdi.get<ntt::data_hash>(),
                                             private_key)));
      } else {
        new_datasource.push_back(std::shared_ptr<data_source_with_dhash>(
            new raw_data_provider(sdi.get<ntt::data_hash>())));
      }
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
        LOG(ERROR) << "expect " << ds->expect_data_hash() << ", got "
                   << ds->data_hash();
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
