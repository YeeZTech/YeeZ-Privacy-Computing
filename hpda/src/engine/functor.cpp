#include <hpda/engine/engine.h>
#include <hpda/engine/functor.h>

namespace hpda {
functor::functor() : m_has_value(false), m_engine(nullptr), m_status(0) {}

functor::~functor() {
  if (m_engine != nullptr) {
    m_engine->remove_functor(this);
  }
}

void functor::set_engine(engine *e) {
  if (m_engine == e) {
    return;
  }
  if (m_engine != nullptr) {
    m_engine->remove_functor(this);
  }
  m_engine = e;
  if (m_engine != nullptr) {
    m_engine->add_functor(this);
  }
}
void functor::done_value() { m_has_value = true; }
} // namespace hpda
