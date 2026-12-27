#pragma once
#include "ypc/stbox/ebyte.h"

namespace ypc {
namespace internal {

class model_hash_var {
protected:
  stbox::bytes m_model_hash;
  void reset_model_hash() { m_model_hash = stbox::bytes(); }
};

template <typename ModelT, bool has_model = !std::is_same<ModelT, void>::value>
class model_var : virtual public model_hash_var {};

template <typename ModelT>
class model_var<ModelT, true> : virtual public model_hash_var {
protected:
  ModelT m_model;
  stbox::bytes m_model_pkey;
};
} // namespace internal

} // namespace ypc
