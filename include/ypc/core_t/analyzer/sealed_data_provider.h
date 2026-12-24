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

namespace ypc {
template <typename Crypto>
class sealed_data_provider : public data_source_with_dhash {
  typedef Crypto crypto;
public:
  sealed_data_provider(const stbox::bytes &data_hash,
                       const stbox::bytes &private_key)
      : data_source_with_dhash(data_hash), m_item_index(0),
        m_private_key(private_key) {
    // magic string here, Do Not Change!
    crypto::hash_256(stbox::bytes("Fidelius"), m_actual_data_hash);
    crypto::generate_pkey_from_skey(m_private_key, m_public_key);
    m_data_reach_end = false;
  }

  virtual ~sealed_data_provider() {}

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

      if (ret != stbox::stx_status::success) {
        m_data_reach_end = true;
        return false;
      }
      if (t_sealed_data == nullptr || t_sealed_data_len == 0 ||
          sgx_is_outside_enclave(t_sealed_data, t_sealed_data_len) == 0) {
        LOG(ERROR) << "invalid untrusted batch buffer from next_data_batch";
        m_data_reach_end = true;
        return false;
      }
      sgx_lfence();

      typedef nt<stbox::bytes> ntt;
      try {
        // We need move the sealed data from untrusted memory to trusted memory
        stbox::bytes sealed_data(t_sealed_data_len);
        memcpy(sealed_data.data(), t_sealed_data, t_sealed_data_len);

        // TODO we may optimize this by reusing the shared key
        stbox::bytes msg;
        ret = crypto::decrypt_message_with_prefix(
            m_private_key, sealed_data, msg, ypc::utc::crypto_prefix_arbitrary);
        if (ret) {
          LOG(ERROR) << "decrypt_message_with_prefix fail: "
                     << stbox::status_string(ret);
          m_data_reach_end = true;
          return false;
        }
        auto pkg = make_package<ntt::batch_data_pkg_t>::from_bytes(msg);
        m_items = pkg.get<ntt::batch_data>();
        if (m_items.size() == 0) {
          m_data_reach_end = true;
          return false;
        }

        for (auto b : m_items) {
          stbox::bytes k = m_actual_data_hash + b;
          crypto::hash_256(k, m_actual_data_hash);
        }

        m_item_index = 0;
        return true;
      } catch (const std::exception &e) {
        LOG(ERROR) << "make_package got: " << e.what();
        m_data_reach_end = true;
        return false;
      }
      return true;
    }
  }

  virtual data_source_output_t output_value() {
    data_source_output_t ret;
    ret.set<nt<bytes>::data>(m_items[m_item_index]);
    return ret;
  }

  virtual const bytes &data_hash() const { return m_actual_data_hash; }
  const bytes &private_key() const { return m_private_key; }

protected:
  bytes m_actual_data_hash;
  std::vector<stbox::bytes> m_items;
  size_t m_item_index;
  bytes m_private_key;
  bytes m_public_key;
};
} // namespace ypc
