#include "ypc/core/status.h"
#include "ypc/stbox/stx_status.h"

namespace ypc {
const char *status_string(uint32_t status) {
  if (0U == status) {
    return "success";
  }
  if (0U != (status & 0x20000U)) {
#define YPC_STATUS(a, b)                                                       \
  case ((b) == 0 ? 0U : (0x20000U | static_cast<uint32_t>(b))):                \
    return #a;

    switch (status) {
#include "ypc/core/status.def"
    default:
      return "unknown ypc status";
    }

#undef YPC_STATUS
  }
  if (0U != (status & 0x10000U)) {
#define ATT_STATUS(a, b)                                                       \
  case ((b) == 0 ? 0U : (0x10000U | static_cast<uint32_t>(b))):                \
    return #a;

    switch (status) {
#include "ypc/stbox/stx_status.def"
    default:
      return "unknown stbox status";
    }

#undef ATT_STATUS
  }
  return "unknown ypc status";
}
} // namespace ypc
