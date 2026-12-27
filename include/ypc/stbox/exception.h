#pragma once
#include "ypc/stbox/stx_status.h"
#include <exception>
#include <sgx_error.h>

namespace stbox {
class st_error : public std::exception {
public:
  explicit st_error(sgx_status_t s);

  const char *what() const noexcept override;
  sgx_status_t status() const noexcept { return m_status; }

protected:
  sgx_status_t m_status;
  std::string m_message;
};
} // namespace stbox
