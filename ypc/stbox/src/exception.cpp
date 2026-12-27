#include "ypc/stbox/exception.h"

namespace stbox {
st_error::st_error(sgx_status_t s)
    : m_status(s), m_message(status_string(s)) {}
const char *st_error::what() const noexcept { return m_message.c_str(); }
} // namespace stbox
