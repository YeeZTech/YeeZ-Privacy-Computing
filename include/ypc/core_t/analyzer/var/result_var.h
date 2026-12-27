#pragma once
#include "ypc/stbox/ebyte.h"
namespace ypc {
namespace internal {
class result_var {
protected:
  void reset_result_var() {
    m_result = stbox::bytes();
    m_cost_gas = 0;
  }
  stbox::bytes m_result;
  uint64_t m_cost_gas = 0;
};
} // namespace internal
} // namespace ypc
