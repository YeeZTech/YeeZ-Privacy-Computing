#pragma once
#include "ypc/stbox/ebyte.h"
#include <cstring>
namespace ypc {
namespace internal {
class result_var {
protected:
  void reset_result_var() noexcept {
    if (!m_result.empty() && m_result.data() != nullptr) {
      memset_s(m_result.data(), m_result.size(), 0, m_result.size());
    }
    m_result = stbox::bytes();
    m_cost_gas = 0;
  }
  stbox::bytes m_result;
  // Reserved for future gas metering; currently always signed as 0.
  uint64_t m_cost_gas = 0;
};
} // namespace internal
} // namespace ypc
