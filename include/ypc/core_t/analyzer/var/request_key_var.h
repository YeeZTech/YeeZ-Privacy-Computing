#pragma once
#include "ypc/stbox/ebyte.h"
#include <cstring>

namespace ypc {
namespace internal {

template <bool input_encrypted> class request_key_var {};

template <> class request_key_var<true> {
public:
  virtual ~request_key_var() { wipe_request_private_key(); }

protected:
  void wipe_request_private_key() noexcept {
    if (!m_private_key.empty()) {
      memset_s(m_private_key.data(), m_private_key.size(), 0,
               m_private_key.size());
    }
  }

  // should be a pair
  stbox::bytes m_private_key;
  stbox::bytes m_pkey4v;
};
} // namespace internal
} // namespace ypc
