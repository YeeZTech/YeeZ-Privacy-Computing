#pragma once
#include "hpda/engine/engine.h"

namespace ypc {
namespace internal {

template <typename ParserT> class parser_var {
protected:
  // m_engine must outlive m_parser during reverse member destruction.
  std::shared_ptr<hpda::engine> m_engine;
  std::shared_ptr<ParserT> m_parser;
};
} // namespace internal
} // namespace ypc
