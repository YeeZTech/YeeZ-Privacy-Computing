#pragma once
#include "ypc/common/crypto_prefix.h"
#include "ypc/core_t/analyzer/interface/allowance_interface.h"
#include "ypc/core_t/analyzer/interface/do_parse_interface.h"
#include "ypc/core_t/analyzer/interface/forward_interface.h"
#include "ypc/core_t/analyzer/interface/keymgr_interface.h"
#include "ypc/core_t/analyzer/internal/is_param_encrypted.h"
#include "ypc/core_t/analyzer/internal/keymgr_session.h"
#include "ypc/core_t/analyzer/var/encrypted_param_var.h"
#include "ypc/core_t/analyzer/var/parser_var.h"
#include "ypc/core_t/analyzer/var/request_key_var.h"
#include "ypc/core_t/analyzer/var/result_var.h"
#include "ypc/corecommon/allowance.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_status.h"
#include <cstring>

namespace ypc {
namespace internal {
typedef nt<stbox::bytes> ntt;

template <typename Crypto, typename DataSession, typename ParserT,
          typename Result, typename ModelT,
          template <typename> class DataAllowancePolicy,
          template <typename> class ModelAllowancePolicy,
          bool input_encrypted = is_param_encrypted<Result>::value>
class algo_interface {};

template <typename Crypto, typename DataSession, typename ParserT,
          typename Result, typename ModelT,
          template <typename> class DataAllowancePolicy,
          template <typename> class ModelAllowancePolicy>
class algo_interface<Crypto, DataSession, ParserT, Result, ModelT,
                     DataAllowancePolicy, ModelAllowancePolicy, true>
    : virtual public parser_var<ParserT>,
      virtual public request_key_var<true>,
      virtual public result_var,
      virtual public do_parse_interface<ParserT, ModelT>,
      virtual public keymgr_interface<Crypto>,
      virtual public encrypted_param_var,
      virtual public check_allowance_interface<Crypto, ModelT, DataSession,
                                               DataAllowancePolicy,
                                               ModelAllowancePolicy>,
      virtual public forward_interface<Crypto, Result> {
  typedef Crypto ecc;
  typedef keymgr_interface<Crypto> keymgr_interface_t;
  typedef request_key_var<true> request_key_var_t;
  typedef do_parse_interface<ParserT, ModelT> do_parse_interface_t;
  typedef check_allowance_interface<Crypto, ModelT, DataSession,
                                    DataAllowancePolicy, ModelAllowancePolicy>
      allowance_checker_t;
  typedef forward_interface<Crypto, Result> forward_interface_t;

protected:
  uint32_t parse_data_item_impl(const uint8_t *input_param, uint32_t len) {
    if (input_param == nullptr && len > 0) {
      return stbox::stx_status::invalid_parameter;
    }
#ifdef DEBUG
    LOG(INFO) << "start parse data";
#endif
    ntt::param_t param =
        make_package<cast_obj_to_package<ntt::param_t>::type>::from_bytes(
            input_param, len);

#ifdef DEBUG
    LOG(INFO) << "done unmarshal param, start request private key";
#endif

    stbox::bytes pkey4v = param.get<ntt::pkey>();
    stbox::bytes private_key;
    stbox::bytes dian_pkey;
    stbox::bytes decrypted_param;
    stbox::scope_guard _wipe_secrets([&private_key, &decrypted_param]() {
      if (!private_key.empty()) {
        memset_s(private_key.data(), private_key.size(), 0, private_key.size());
      }
      if (!decrypted_param.empty()) {
        memset_s(decrypted_param.data(), decrypted_param.size(), 0,
                 decrypted_param.size());
      }
    });
    auto ret = keymgr_interface_t::request_private_key_for_public_key(
        pkey4v, private_key, dian_pkey);
    if (ret != 0) {
      LOG(ERROR) << "request_private_key failed: " << stbox::status_string(ret);
      return ret;
    }
#ifdef DEBUG
    LOG(INFO) << "start decrypt param";
#endif
    auto param_data = param.get<ntt::param_data>();

    ret = ecc::decrypt_message_with_prefix(private_key, param_data,
                                           decrypted_param,
                                           ypc::utc::crypto_prefix_arbitrary);
    if (ret != 0) {
      LOG(ERROR) << "decrypt_message_with_prefix failed: "
                 << stbox::status_string(ret);
      return ret;
    }
#ifdef DEBUG
    LOG(INFO) << "start check allowance";
#endif
    param.set<ntt::param_data>(decrypted_param);
    ret = allowance_checker_t::check_allowance(param);
    if (ret != 0) {
      LOG(ERROR) << "check_allowance failed: " << stbox::status_string(ret);
      return ret;
    }

    ret = forward_interface_t::set_forward_target_info(param);
    if (ret != 0) {
      LOG(ERROR) << "set_forward_target_info failed: "
                 << stbox::status_string(ret);
      return ret;
    }

#ifdef DEBUG
    LOG(INFO) << "start do_parse";
#endif
    stbox::bytes parsed_result = do_parse_interface_t::do_parse(
        decrypted_param.data(), decrypted_param.size());
#ifdef DEBUG
    LOG(INFO) << "end parse ";
#endif
    request_key_var_t::wipe_request_private_key();
    request_key_var_t::m_pkey4v = std::move(pkey4v);
    request_key_var_t::m_private_key = std::move(private_key);
    encrypted_param_var::m_encrypted_param = std::move(param_data);
    result_var::m_result = std::move(parsed_result);
    result_var::m_cost_gas = 0;
    return stbox::stx_status::success;
  }

  void reset_algo_state() {
    request_key_var_t::wipe_request_private_key();
    request_key_var_t::m_pkey4v = stbox::bytes();
    request_key_var_t::m_private_key = stbox::bytes();
    encrypted_param_var::m_encrypted_param = stbox::bytes();
  }
};

template <typename Crypto, typename DataSession, typename ParserT,
          typename Result, typename ModelT,
          template <typename> class DataAllowancePolicy,
          template <typename> class ModelAllowancePolicy>
class algo_interface<Crypto, DataSession, ParserT, Result, ModelT,
                     DataAllowancePolicy, ModelAllowancePolicy, false>
    : virtual public parser_var<ParserT>,
      virtual public result_var,
      virtual public keymgr_interface<Crypto>,
      virtual public do_parse_interface<ParserT, ModelT>,
      virtual public check_allowance_interface<Crypto, ModelT, DataSession,
                                               DataAllowancePolicy,
                                               ModelAllowancePolicy> {
  typedef do_parse_interface<ParserT, ModelT> do_parse_interface_t;
  typedef keymgr_interface<Crypto> keymgr_interface_t;
  typedef check_allowance_interface<Crypto, ModelT, DataSession,
                                    DataAllowancePolicy, ModelAllowancePolicy>
      allowance_checker_t;

protected:
  uint32_t parse_data_item_impl(const uint8_t *input_param, uint32_t len) {
    if (input_param == nullptr && len > 0) {
      return stbox::stx_status::invalid_parameter;
    }
#ifdef DEBUG
    LOG(INFO) << "start parse data";
#endif
    ntt::param_t param =
        make_package<cast_obj_to_package<ntt::param_t>::type>::from_bytes(
            input_param, len);

#ifdef DEBUG
    LOG(INFO) << "start check allowance";
#endif
    uint32_t ret = allowance_checker_t::check_allowance(param);
    if (ret) {
      LOG(ERROR) << "check_allowance failed: " << stbox::status_string(ret);
      return ret;
    }

#ifdef DEBUG
    LOG(INFO) << "start do_parse";
#endif
    auto param_data = param.get<ntt::param_data>();
    stbox::bytes parsed_result =
        do_parse_interface_t::do_parse(param_data.data(), param_data.size());
#ifdef DEBUG
    LOG(INFO) << "end parse ";
#endif
    result_var::m_result = std::move(parsed_result);
    result_var::m_cost_gas = 0;
    return stbox::stx_status::success;
  }

  void reset_algo_state() {}
};
} // namespace internal
} // namespace ypc
