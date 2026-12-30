#pragma once
#include "ypc/core_t/analyzer/internal/keymgr_session.h"
#include "ypc/core_t/analyzer/var/enclave_hash_var.h"
#include "ypc/core_t/analyzer/var/keymgr_var.h"
#include "ypc/core_t/analyzer/var/model_var.h"
#include "ypc/core_t/analyzer/var/request_key_var.h"
#include "ypc/corecommon/nt_cols.h"
#include "ypc/corecommon/package.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_status.h"
#include <cstring>

namespace ypc {
namespace internal {
typedef nt<stbox::bytes> ntt;

template <typename Crypto, typename ModelT,
          bool has_model = !std::is_same<ModelT, void>::value>
class model_interface {
public:
  void reset_model() {}
};

template <typename Crypto, typename ModelT>
class model_interface<Crypto, ModelT, true>
    : virtual public model_var<ModelT>,
      virtual public enclave_hash_var,
      virtual public internal::keymgr_session,
      virtual public keymgr_interface<Crypto>,
      virtual public request_key_var<true> {
  typedef Crypto ecc;
  typedef keymgr_interface<Crypto> keymgr_interface_t;
  typedef request_key_var<true> request_key_var_t;
  typedef model_var<ModelT> model_var_t;

public:
  uint32_t init_model(const uint8_t *model, uint32_t len) {
    if (len > 0 && model == nullptr) {
      return stbox::stx_status::invalid_parameter;
    }
    auto ret = internal::keymgr_session::init_keymgr_session();
    if (ret != 0) {
      LOG(ERROR) << "init_keymgr_session failed: " << stbox::status_string(ret);
      return ret;
    }
    ntt::model_t mod =
        make_package<cast_obj_to_package<ntt::model_t>::type>::from_bytes(model,
                                                                          len);

    stbox::bytes private_key;
    stbox::bytes dian_pkey;
    stbox::bytes decrypted_model;
    stbox::scope_guard _wipe_secrets([&private_key, &decrypted_model]() {
      if (!private_key.empty()) {
        memset_s(private_key.data(), private_key.size(), 0, private_key.size());
      }
      if (!decrypted_model.empty()) {
        memset_s(decrypted_model.data(), decrypted_model.size(), 0,
                 decrypted_model.size());
      }
    });
    ret = keymgr_interface_t::request_private_key_for_public_key(
        mod.get<ntt::pkey>(), private_key, dian_pkey);
    if (ret != 0) {
      LOG(ERROR) << "request_private_key failed: " << stbox::status_string(ret);
      return ret;
    }

    auto model_data = mod.get<ntt::model_data>();
    ret = ecc::decrypt_message_with_prefix(
        private_key, model_data, decrypted_model,
        ypc::utc::crypto_prefix_arbitrary);
    if (ret != 0) {
      LOG(ERROR) << "decrypt_message_with_prefix failed: "
                 << stbox::status_string(ret);
      return ret;
    }

    ModelT parsed_model =
        make_package<typename cast_obj_to_package<ModelT>::type>::from_bytes(
            decrypted_model);
    stbox::bytes model_hash;
    ret = ecc::hash_256(decrypted_model, model_hash);
    if (ret != 0) {
      LOG(ERROR) << "hash_256 failed: " << stbox::status_string(ret);
      return ret;
    }

    model_var_t::m_model = std::move(parsed_model);
    model_var_t::m_model_pkey = mod.get<ntt::pkey>();
    model_var_t::m_model_hash = std::move(model_hash);
    return stbox::stx_status::success;
  }

  void reset_model() {
    model_var_t::m_model = ModelT();
    model_var_t::m_model_pkey = stbox::bytes();
    model_var_t::m_model_hash = stbox::bytes();
  }
};
} // namespace internal
} // namespace ypc
