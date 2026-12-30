#pragma once
#include "hpda/extractor/extractor_base.h"
#include "ypc/common/limits.h"
#include "ypc/core_t/analyzer/data_source.h"
#include "ypc/core_t/analyzer/eparser_t_interface.h"
#include "ypc/core_t/ecommon/package.h"
#include "ypc/corecommon/package.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/stx_common.h"
#include "ypc/stbox/tsgx/channel/dh_session_initiator.h"
#include "ypc/stbox/tsgx/log.h"
#include <ff/util/ntobject.h>
#include <sgx_lfence.h>
#include <sgx_trts.h>

#include "ypc/corecommon/crypto/stdeth.h"

namespace ypc {
template <typename Crypto = ::ypc::crypto::eth_sgx_crypto>
class raw_data_provider : public data_source_with_dhash {
public:
  typedef Crypto crypto;
  static constexpr uint32_t kMaxBatchSize = 64u * 1024u * 1024u;

  inline raw_data_provider(const ::stbox::bytes &hash)
      : data_source_with_dhash(hash), m_item_index(0) {
    if (crypto::hash_256(stbox::bytes("Fidelius"), m_actual_data_hash) != 0) {
      throw std::runtime_error("hash_256 init failed");
    }
    m_data_reach_end = false;
  }

  virtual ~raw_data_provider() {}

  virtual bool process() {
    if (m_data_reach_end) {
      return false;
    }
    if (m_item_index + 1 < m_items.size()) {
      m_item_index++;
      return true;
    } else {
      uint8_t *t_sealed_data = nullptr;
      uint32_t t_sealed_data_len = 0;
      stbox::stx_status ret = static_cast<stbox::stx_status>(
          stbox::ocall_cast<uint32_t>(next_data_batch)(
              m_expect_data_hash.data(), m_expect_data_hash.size(),
              &t_sealed_data, &t_sealed_data_len));

      if (ret == stbox::stx_status::sealed_file_reach_end) {
        m_data_reach_end = true;
        return false;
      }
      if (ret != stbox::stx_status::success) {
        m_data_reach_end = true;
        throw std::runtime_error("next_data_batch failed");
      }
      if (t_sealed_data == nullptr || t_sealed_data_len == 0 ||
          t_sealed_data_len > kMaxBatchSize ||
          sgx_is_outside_enclave(t_sealed_data, t_sealed_data_len) == 0) {
        LOG(ERROR) << "invalid untrusted batch buffer from next_data_batch";
        m_data_reach_end = true;
        throw std::runtime_error("invalid untrusted batch buffer");
      }
      sgx_lfence();

      typedef nt<stbox::bytes> ntt;
      // Copy untrusted batch data into enclave memory before parsing.
      stbox::bytes sealed_data(t_sealed_data_len);
      memcpy(sealed_data.data(), t_sealed_data, t_sealed_data_len);
      auto pkg = make_package<ntt::batch_data_pkg_t>::from_bytes(sealed_data);

      m_items = pkg.get<ntt::batch_data>();
      if (m_items.empty()) {
        m_data_reach_end = true;
        return false;
      }

      for (const auto &b : m_items) {
        stbox::bytes k = m_actual_data_hash + b;
        if (crypto::hash_256(k, m_actual_data_hash) != 0) {
          m_data_reach_end = true;
          throw std::runtime_error("raw_data_provider hash_256 failed");
        }
      }

      m_item_index = 0;
      return true;
    }
  }

  virtual data_source_output_t output_value() {
    if (m_item_index >= m_items.size()) {
      throw std::out_of_range("raw_data_provider::output_value out of range");
    }
    data_source_output_t ret;
    ret.set<nt<bytes>::data>(m_items[m_item_index]);
    return ret;
  }

  virtual const bytes &data_hash() const { return m_actual_data_hash; }

protected:
  bytes m_actual_data_hash;
  std::vector<stbox::bytes> m_items;
  size_t m_item_index;
};
} // namespace ypc
