#include "ypc/core_t/ecommon/package.h"
#include "ypc/stbox/stx_common.h"

// namespace ypc {
void sgx_package_handler::handle_pkg(const uint8_t *buf, size_t len) {
  if (buf == nullptr || len < sizeof(uint32_t)) {
    throw std::runtime_error("invalid package buffer");
  }
  uint32_t type_id = 0;
  ::ff::net::deserialize((const char *)buf, type_id);
  auto it = m_all_handlers.find(type_id);
  if (it == m_all_handlers.end()) {
    throw std::runtime_error("no handler for type id");
  }
  it->second(buf, len);
}
//} // namespace ypc
