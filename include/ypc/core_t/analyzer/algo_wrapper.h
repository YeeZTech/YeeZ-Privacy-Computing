/**@file algo_wrapper.h
 * @brief A class to represent the computing task
 * @details Developers can modify algorithms using templates to satisfy certain
 * business scenarios
 * @author YeeZTech
 * @date 2022-10-19
 * @version 2.0
 */
#pragma once
#include "ypc/core_t/analyzer/helper/parser_type_traits.h"
#include "ypc/core_t/analyzer/interface/algo_interface.h"
#include "ypc/core_t/analyzer/interface/allowance_interface.h"
#include "ypc/core_t/analyzer/interface/data_hash_interface.h"
#include "ypc/core_t/analyzer/interface/data_interface.h"
#include "ypc/core_t/analyzer/interface/model_interface.h"
#include "ypc/core_t/analyzer/interface/parser_interface.h"
#include "ypc/core_t/analyzer/internal/data_streams/multi_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/noinput_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/raw_data_stream.h"
#include "ypc/core_t/analyzer/internal/data_streams/sealed_data_stream.h"
#include "ypc/core_t/analyzer/internal/keymgr_session.h"
#include "ypc/core_t/analyzer/internal/results/local_result.h"
#include "ypc/core_t/analyzer/internal/results/offchain_file_result.h"
#include "ypc/core_t/analyzer/internal/results/offchain_result.h"
#include "ypc/core_t/analyzer/internal/results/onchain_result.h"
#include "ypc/core_t/analyzer/var/internal_key_var.h"

namespace ypc {
namespace internal {
template <typename T> class has_reset_result {
  template <typename U>
  static auto test(int)
      -> decltype(std::declval<U &>().reset_result(), std::true_type());
  template <typename> static std::false_type test(...);

public:
  static constexpr bool value = decltype(test<T>(0))::value;
};

} // namespace internal

template <typename Crypto, typename DataSession, typename ParserT,
          typename Result, typename ModelT = void,
          template <typename> class DataAllowancePolicy = check_data_allowance,
          template <typename> class ModelAllowancePolicy =
              check_model_allowance>
class algo_wrapper
    : virtual public internal::algo_interface<
          Crypto, DataSession, ParserT, Result, ModelT, DataAllowancePolicy,
          ModelAllowancePolicy>,
      virtual public Result,
      virtual public internal::keymgr_session,
      virtual public internal::parser_interface<DataSession, ParserT>,
      virtual public internal::data_interface<Crypto, DataSession>,
      virtual public internal::data_hash_interface<Crypto, DataSession>,
      virtual public internal::model_interface<Crypto, ModelT>,
      virtual public internal::internal_key_var<Crypto>{
  typedef internal::keymgr_session keymgr_session_t;
  typedef internal::parser_interface<DataSession, ParserT> parser_interface_t;
  typedef internal::algo_interface<Crypto, DataSession, ParserT, Result, ModelT,
                                   DataAllowancePolicy, ModelAllowancePolicy>
      algo_interface_t;
  using data_hash_interface_t =
      internal::data_hash_interface<Crypto, DataSession>;
  using data_interface_t = internal::data_interface<Crypto, DataSession>;
  using model_interface_t = internal::model_interface<Crypto, ModelT>;

  enum class task_state { idle, configuring, ready, parsed, finished };

  static constexpr bool kNeedsDataSource =
      !std::is_same<DataSession, noinput_data_stream>::value;
  static constexpr bool kNeedsModel = !std::is_same<ModelT, void>::value;

  template <typename R = Result,
            typename std::enable_if<internal::has_reset_result<R>::value,
                                    int>::type = 0>
  void reset_result_impl() {
    Result::reset_result();
  }

  template <typename R = Result,
            typename std::enable_if<!internal::has_reset_result<R>::value,
                                    int>::type = 0>
  void reset_result_impl() {
    internal::result_var::reset_result_var();
  }

  void reset_task_state() noexcept {
    // Destroy parser first, then data sources (their ~functor() unregisters
    // from live m_engine), then m_engine last.
    parser_interface_t::reset_parser_only();
    data_interface_t::reset_data_source();
    parser_interface_t::reset_engine();
    data_hash_interface_t::reset_data_hash();
    model_interface_t::reset_model();
    algo_interface_t::reset_algo_state();
    internal::internal_key_var<Crypto>::reset_internal_key();
    reset_result_impl();
    m_datasource_ready = false;
    m_model_ready = false;
    m_state = task_state::idle;
    try {
      (void)keymgr_session_t::close_keymgr_session();
    } catch (...) {
    }
  }

public:
  ~algo_wrapper() { reset_task_state(); }
  template <typename DS = DataSession,
            typename std::enable_if<
                !std::is_same<DS, noinput_data_stream>::value, int>::type = 0>
  uint32_t init_data_source(const uint8_t *data_source_info, uint32_t len) {
    try {
      if (m_state != task_state::configuring) {
        reset_task_state();
        m_state = task_state::configuring;
      }
      m_datasource_ready = false;
      const uint32_t ret =
          data_interface_t::init_data_source(data_source_info, len);
      if (ret != stbox::stx_status::success) {
        reset_task_state();
        return ret;
      }
      m_datasource_ready = true;
      return stbox::stx_status::success;
    } catch (...) {
      reset_task_state();
      throw;
    }
  }

  template <typename MT = ModelT,
            typename std::enable_if<!std::is_same<MT, void>::value, int>::type =
                0>
  uint32_t init_model(const uint8_t *model, uint32_t len) {
    try {
      if (m_state != task_state::configuring) {
        reset_task_state();
        m_state = task_state::configuring;
      }
      m_model_ready = false;
      const uint32_t ret = model_interface_t::init_model(model, len);
      if (ret != stbox::stx_status::success) {
        reset_task_state();
        return ret;
      }
      m_model_ready = true;
      return stbox::stx_status::success;
    } catch (...) {
      reset_task_state();
      throw;
    }
  }

  uint32_t begin_parse_data_item() {
    try {
      if (!kNeedsDataSource && !kNeedsModel) {
        if (m_state != task_state::configuring) {
          reset_task_state();
          m_state = task_state::configuring;
        }
      }
      if (kNeedsDataSource && !m_datasource_ready) {
        LOG(ERROR) << "begin_parse_data_item called before init_data_source";
        return stbox::stx_status::data_source_not_set;
      }
      if (kNeedsModel && !m_model_ready) {
        LOG(ERROR) << "begin_parse_data_item called before init_model";
        return stbox::stx_status::invalid_parameter;
      }
      if (m_state != task_state::configuring) {
        LOG(ERROR) << "begin_parse_data_item called in invalid state";
        return stbox::stx_status::invalid_request_type_error;
      }
      LOG(INFO) << "start init keymgr session...";
      uint32_t ret = keymgr_session_t::init_keymgr_session();
      if (ret != 0) {
        LOG(ERROR) << "init_keymgr_session failed: "
                   << stbox::status_string(ret);
        reset_task_state();
        return ret;
      }
      LOG(INFO) << "init keymgr session done, rotate internal key and create_parser";
      internal::internal_key_var<Crypto>::rotate_internal_key();
      ret = parser_interface_t::create_parser();
      if (ret != 0) {
        LOG(ERROR) << "create_parser failed: " << stbox::status_string(ret);
        reset_task_state();
        return ret;
      }
      m_state = task_state::ready;
      LOG(INFO) << "begin_parse_data_item done";
      return stbox::stx_status::success;
    } catch (...) {
      reset_task_state();
      throw;
    }
  }

  uint32_t parse_data_item(const uint8_t *input_param, uint32_t len) {
    if (m_state != task_state::ready) {
      LOG(ERROR) << "parse_data_item called in invalid state";
      return stbox::stx_status::invalid_request_type_error;
    }
    try {
      const uint32_t ret =
          algo_interface_t::parse_data_item_impl(input_param, len);
      if (ret != 0) {
        LOG(ERROR) << "parse_data_item_impl failed: "
                   << stbox::status_string(ret);
        reset_task_state();
        return ret;
      }
      data_hash_interface_t::set_data_hash();
      m_state = task_state::parsed;
      return stbox::stx_status::success;
    } catch (...) {
      reset_task_state();
      throw;
    }
  }

  uint32_t end_parse_data_item() {
    if (m_state != task_state::parsed) {
      LOG(ERROR) << "end_parse_data_item called in invalid state";
      return stbox::stx_status::invalid_request_type_error;
    }
    try {
      uint32_t ret = data_interface_t::check_actual_data_hash();
      if (ret != 0) {
        LOG(ERROR) << "check_actual_data_hash failed: "
                   << stbox::status_string(ret);
        reset_task_state();
        return ret;
      }
      ret = Result::generate_result();
      if (ret != 0) {
        LOG(ERROR) << "generate result failed: " << stbox::status_string(ret);
        reset_task_state();
        return ret;
      }
      ret = keymgr_session_t::close_keymgr_session();
      if (ret != 0) {
        LOG(ERROR) << "close_keymgr_session failed: "
                   << stbox::status_string(ret);
        reset_task_state();
        return ret;
      }
      m_state = task_state::finished;
      return stbox::stx_status::success;
    } catch (...) {
      reset_task_state();
      throw;
    }
  }

  uint32_t get_analyze_result_size() {
    if (m_state != task_state::finished) {
      return 0;
    }
    return Result::get_analyze_result_size();
  }

  uint32_t get_analyze_result(uint8_t *res, uint32_t res_size) {
    if (m_state != task_state::finished) {
      return stbox::stx_status::invalid_request_type_error;
    }
    return Result::get_analyze_result(res, res_size);
  }

  uint32_t get_parser_type() const {
    return (result_type_traits<Result>::value & 0xFU) |
           ((datasource_type_traits<DataSession>::value & 0xFU) << 4U) |
           ((model_type_traits<ModelT>::value & 0x1U) << 8U);
  }

private:
  task_state m_state = task_state::idle;
  bool m_datasource_ready = false;
  bool m_model_ready = false;
};

// template <typename ParserT>
// using onchain_classical =
// algo_wrapper<sealed_data_stream, ParserT, onchain_result>;

// template <typename ParserT>
// using offchain_classical =
// algo_wrapper<sealed_data_stream, ParserT, offchain_result>;

// template <typename ParserT>
// using multi_hosting_data_onchain =
// algo_wrapper<multi_data_stream, ParserT, onchain_result>;

// template <typename ParserT>
// using multi_hosting_data_offchain =
// algo_wrapper<multi_data_stream, ParserT, offchain_result>;

//// template <typename ParserT>
//// using multi_dist_data_onchain = algo_wrapper
// template <typename ParserT, typename ModelT>
// using local_parser =
// algo_wrapper<raw_data_stream, ParserT, local_result, ModelT>;

// template <typename ParserT, typename ModelT>
// using local_parser =
// algo_wrapper<raw_data_stream, ParserT, offchain_result, ModelT>;
} // namespace ypc
