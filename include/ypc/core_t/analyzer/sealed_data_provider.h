#pragma once
#include "hpda/extractor/extractor_base.h"
#include "ypc/common/limits.h"
#include "ypc/core_t/analyzer/data_source.h"
#include "ypc/core_t/analyzer/eparser_t_interface.h"
#include "ypc/core_t/ecommon/package.h"
#include "ypc/corecommon/package.h"
#include "ypc/stbox/ebyte.h"
#include "ypc/stbox/scope_guard.h"
#include "ypc/stbox/stx_common.h"
#include "ypc/stbox/tsgx/channel/dh_session_initiator.h"
#include "ypc/stbox/tsgx/log.h"
#include <cstring>
#include <ff/util/ntobject.h>
#include <sgx_lfence.h>
#include <sgx_trts.h>

namespace ypc {
template <typename Crypto>
class sealed_data_provider : public data_source_with_dhash {
  typedef Crypto crypto;
public:
  static constexpr uint32_t kMaxBatchSize = 64u * 1024u * 1024u;

  sealed_data_provider(const stbox::bytes &data_hash,
                       const stbox::bytes &private_key)
      : data_source_with_dhash(data_hash), m_item_index(0),
        m_private_key(private_key) {
    // magic string here, Do Not Change!
    if (crypto::hash_256(stbox::bytes("Fidelius"), m_actual_data_hash) != 0) {
      wipe_private_key();
      throw std::runtime_error("hash_256 init failed");
    }
    if (crypto::generate_pkey_from_skey(m_private_key, m_public_key) != 0) {
      wipe_private_key();
      throw std::runtime_error("generate_pkey_from_skey failed");
    }
    m_data_reach_end = false;
  }

  virtual ~sealed_data_provider() {
    wipe_items();
    wipe_private_key();
  }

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
      auto hash_and_pkey = m_expect_data_hash + m_public_key;
      auto ret = stbox::ocall_cast<uint32_t>(next_data_batch)(
          hash_and_pkey.data(), hash_and_pkey.size(), &t_sealed_data,
          &t_sealed_data_len);

      if (ret == stbox::stx_status::sealed_file_reach_end) {
        wipe_items();
        m_data_reach_end = true;
        return false;
      }
      if (ret != stbox::stx_status::success) {
        wipe_items();
        m_data_reach_end = true;
        throw std::runtime_error("next_data_batch failed");
      }
      if (t_sealed_data == nullptr || t_sealed_data_len == 0 ||
          t_sealed_data_len > kMaxBatchSize ||
          sgx_is_outside_enclave(t_sealed_data, t_sealed_data_len) == 0) {
        LOG(ERROR) << "invalid untrusted batch buffer from next_data_batch";
        wipe_items();
        m_data_reach_end = true;
        throw std::runtime_error("invalid untrusted batch buffer");
      }
      sgx_lfence();

      typedef nt<stbox::bytes> ntt;
      // Copy untrusted sealed batch into enclave memory before decryption.
      stbox::bytes sealed_data(t_sealed_data_len);
      memcpy(sealed_data.data(), t_sealed_data, t_sealed_data_len);

      stbox::bytes msg;
      stbox::scope_guard _wipe_msg([&msg]() {
        if (!msg.empty()) {
          memset_s(msg.data(), msg.size(), 0, msg.size());
        }
      });
      ret = crypto::decrypt_message_with_prefix(
          m_private_key, sealed_data, msg, ypc::utc::crypto_prefix_arbitrary);
      if (ret != 0) {
        LOG(ERROR) << "decrypt_message_with_prefix fail: "
                   << stbox::status_string(ret);
        wipe_items();
        m_data_reach_end = true;
        throw std::runtime_error("sealed_data_provider decrypt failed");
      }
      auto pkg = make_package<ntt::batch_data_pkg_t>::from_bytes(msg);
      wipe_items();
      m_items = pkg.get<ntt::batch_data>();
      if (m_items.empty()) {
        m_data_reach_end = true;
        return false;
      }

      for (const auto &b : m_items) {
        stbox::bytes k = m_actual_data_hash + b;
        if (crypto::hash_256(k, m_actual_data_hash) != 0) {
          wipe_items();
          m_data_reach_end = true;
          throw std::runtime_error("sealed_data_provider hash_256 failed");
        }
      }

      m_item_index = 0;
      return true;
    }
  }

  virtual data_source_output_t output_value() {
    if (m_item_index >= m_items.size()) {
      throw std::out_of_range("sealed_data_provider::output_value out of range");
    }
    data_source_output_t ret;
    ret.set<nt<bytes>::data>(m_items[m_item_index]);
    return ret;
  }

  virtual const bytes &data_hash() const { return m_actual_data_hash; }
  const bytes &private_key() const { return m_private_key; }

protected:
  void wipe_items() noexcept {
    for (auto &item : m_items) {
      if (!item.empty() && item.data() != nullptr) {
        memset_s(item.data(), item.size(), 0, item.size());
      }
    }
    m_items.clear();
  }

  void wipe_private_key() noexcept {
    if (!m_private_key.empty()) {
      memset_s(m_private_key.data(), m_private_key.size(), 0,
               m_private_key.size());
    }
  }

  bytes m_actual_data_hash;
  std::vector<stbox::bytes> m_items;
  size_t m_item_index;
  bytes m_private_key;
  bytes m_public_key;
};
} // namespace ypc
