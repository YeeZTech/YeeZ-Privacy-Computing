#pragma once
#include "ypc/common/signature_domain.h"
#include "ypc/core_t/analyzer/data_source.h"
#include "ypc/core_t/analyzer/interface/keymgr_interface.h"
#include "ypc/core_t/analyzer/internal/data_streams/multi_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/noinput_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/raw_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/sealed_data_stream.h"
#include "ypc/core_t/analyzer/var/data_source_var.h"
#include "ypc/core_t/analyzer/var/enclave_hash_var.h"
#include "ypc/core_t/analyzer/var/model_var.h"
#include "ypc/corecommon/allowance.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include <cstring>
#include <vector>

namespace ypc {
template <typename ModelT>
struct check_model_allowance : virtual public internal::model_var<ModelT> {

  typedef internal::model_var<ModelT> model_var_t;
  uint32_t check_allowance_m(const std::vector<stbox::bytes> &checked_pkey) {
#ifdef DEBUG
    LOG(INFO) << "expect allowance for model with hash: "
              << model_var_t::m_model_hash << " with pkey "
              << model_var_t::m_model_pkey;
#endif
    const stbox::bytes expected =
        model_var_t::m_model_pkey + model_var_t::m_model_hash;
    for (const auto &pkey : checked_pkey) {
      if (pkey == expected) {
        return stbox::stx_status::success;
      }
    }
    return stbox::stx_status::model_allowance_miss;
  }
};
template <> struct check_model_allowance<void> {
  uint32_t check_allowance_m(const std::vector<stbox::bytes> &checked_pkey) {
    return stbox::stx_status::success;
  }
};

template <typename ModelT> struct ignore_model_allowance {
  uint32_t check_allowance_m(const std::vector<stbox::bytes> &checked_pkey) {
    return stbox::stx_status::success;
  }
};

template <typename DataSession> struct check_data_allowance {
  uint32_t check_allowance_d(const std::vector<stbox::bytes> &checked_pkey) {
    return stbox::stx_status::success;
  }
};
template <>
struct check_data_allowance<sealed_data_stream>
    : virtual public internal::data_source_var<sealed_data_stream> {
  uint32_t check_allowance_d(const std::vector<stbox::bytes> &checked_pkey) {
    typedef internal::data_source_var<sealed_data_stream> data_source_var_t;
    const stbox::bytes &pkey = data_source_var_t::m_ds_use_pkey;
    for (const auto &pk : checked_pkey) {
      if (pk == pkey) {
        return stbox::stx_status::success;
      }
    }

    if (data_source_var_t::m_datasource != nullptr) {
      LOG(ERROR) << "data source "
                 << data_source_var_t::m_datasource->expect_data_hash()
                 << " have no allowance";
    } else {
      LOG(ERROR) << "data source not set and have no allowance";
    }
    return stbox::stx_status::data_allowance_miss;
  }
};
template <>
struct check_data_allowance<multi_data_stream>
    : virtual public internal::data_source_var<multi_data_stream> {
  uint32_t check_allowance_d(const std::vector<stbox::bytes> &checked_pkey) {
    for (const auto &dsp : data_source_var<multi_data_stream>::m_ds_use_pkey) {
      bool used = false;
      for (const auto &pk : checked_pkey) {
        if (pk == dsp) {
          used = true;
          break;
        }
      }
      if (!used) {
        LOG(ERROR) << "cannot find allowance to access data with pkey: " << dsp;
        return stbox::stx_status::data_allowance_miss;
      }
    }
    return stbox::stx_status::success;
  }
};

template <typename DataSession> struct ignore_data_allowance {
  uint32_t check_allowance_d(const std::vector<stbox::bytes> &checked_pkey) {
    return stbox::stx_status::success;
  }
};

namespace internal {

template <typename Crypto, typename ModelT, typename DataSession,
          template <typename> class DataAllowancePolicy,
          template <typename> class ModelAllowancePolicy>
struct check_allowance_interface
    : virtual public ModelAllowancePolicy<ModelT>,
      virtual public DataAllowancePolicy<DataSession>,
      virtual public keymgr_interface<Crypto>,
      virtual public enclave_hash_var {
  typedef keymgr_interface<Crypto> keymgr_interface_t;
  typedef nt<stbox::bytes> ntt;
  typedef ModelAllowancePolicy<ModelT> model_checker_t;
  typedef DataAllowancePolicy<DataSession> data_checker_t;

  static constexpr size_t kMaxAllowances = 256;

public:
  uint32_t check_allowance(const ntt::param_t &param) {
    auto param_data = param.get<ntt::param_data>();
    stbox::bytes param_hash;
    auto ret = Crypto::hash_256(param_data, param_hash);
    if (ret) {
      LOG(ERROR) << "hash_256 failed: " << stbox::status_string(ret);
      return ret;
    }

    auto allowances = param.get<ntt::allowances>();
    if (allowances.size() > kMaxAllowances) {
      LOG(ERROR) << "too many allowances: " << allowances.size();
      return stbox::stx_status::invalid_parameter;
    }

    std::vector<stbox::bytes> checked_pkey;
    checked_pkey.reserve(allowances.size());

    struct cached_key_entry {
      stbox::bytes pkey4v;
      stbox::bytes private_key;
      stbox::bytes dian_pkey;
    };
    std::vector<cached_key_entry> key_cache;
    stbox::scope_guard _wipe_key_cache([&key_cache]() {
      for (auto &entry : key_cache) {
        if (!entry.private_key.empty() && entry.private_key.data() != nullptr) {
          memset_s(entry.private_key.data(), entry.private_key.size(), 0,
                   entry.private_key.size());
        }
      }
    });

#ifdef DEBUG
    LOG(INFO) << "to check " << allowances.size() << " allowances";
#endif
    for (const auto &allowance_i : allowances) {
      const stbox::bytes pkey4v = allowance_i.get<ntt::pkey>();
      if (pkey4v.empty()) {
        continue;
      }
      const stbox::bytes allow = allowance_i.get<ntt::signature>();
      if (allow.empty()) {
#ifdef DEBUG
        LOG(INFO) << "got empty allowance and ignore it for data: "
                  << allowance_i.get<ntt::data_hash>();
#endif
        continue;
      }

      const cached_key_entry *cached = nullptr;
      for (const auto &entry : key_cache) {
        if (entry.pkey4v == pkey4v) {
          cached = &entry;
          break;
        }
      }
      if (cached == nullptr) {
        stbox::bytes private_key;
        stbox::scope_guard _wipe_pk([&private_key]() {
          if (!private_key.empty() && private_key.data() != nullptr) {
            memset_s(private_key.data(), private_key.size(), 0,
                     private_key.size());
          }
        });
        stbox::bytes dian_pkey;
        ret = keymgr_interface_t::request_private_key_for_public_key(
            pkey4v, private_key, dian_pkey);
        if (ret) {
          LOG(ERROR) << "request_private_key failed: "
                     << stbox::status_string(ret);
          return ret;
        }
        key_cache.push_back(
            cached_key_entry{pkey4v, std::move(private_key),
                             std::move(dian_pkey)});
        cached = &key_cache.back();
      }

      const stbox::bytes data_hash = allowance_i.get<ntt::data_hash>();
#ifdef YPC_SIGNATURE_PROTOCOL_V2
      stbox::bytes to_check_data = ypc::utc::domain_message<stbox::bytes>(
          ypc::utc::kDomainAllowanceV2,
          {param_hash, enclave_hash_var::m_enclave_hash, cached->dian_pkey,
           data_hash});
#else
      stbox::bytes to_check_data = param_hash +
                                   enclave_hash_var::m_enclave_hash +
                                   cached->dian_pkey + data_hash;
#endif

      ret = allowance<Crypto>::check(cached->private_key, to_check_data, allow);
      if (ret != 0) {
        LOG(WARNING) << "check_allowance failed: "
                     << stbox::status_string(ret) << ", ignore it";
      } else {
#ifdef DEBUG
        LOG(INFO) << "check allowance succ for data " << data_hash;
#endif
        checked_pkey.push_back(pkey4v + data_hash);
      }
    }
#ifdef DEBUG
    LOG(INFO) << "check all allowances done, start check model allowance";
#endif

    ret = model_checker_t::check_allowance_m(checked_pkey);
    if (ret) {
      LOG(ERROR) << "check_model_allowance failed: "
                 << stbox::status_string(ret);
      return ret;
    }
#ifdef DEBUG
    LOG(INFO) << "check model allowance done, start check data allowance";
#endif
    ret = data_checker_t::check_allowance_d(checked_pkey);
    if (ret) {
      LOG(ERROR) << "check_data_allowance failed: "
                 << stbox::status_string(ret);
      return ret;
    }
#ifdef DEBUG
    LOG(INFO) << "check allowance done";
#endif
    return ret;
  }
};

} // namespace internal
} // namespace ypc
