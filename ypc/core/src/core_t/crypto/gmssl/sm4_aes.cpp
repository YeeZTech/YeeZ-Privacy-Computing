#include "ypc/corecommon/crypto/gmssl/sm4_aes.h"
#include "ypc/common/byte.h"
#include "ypc/corecommon/crypto/gmssl/sm3_hash.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/log.h"
extern "C" {
#include <gmssl/mem.h>
}
#include <gmssl/sm4.h>
#include <sgx_tcrypto.h>
#include <sgx_trts.h>

namespace {
uint32_t sm4_generate_iv(uint8_t *iv, uint32_t len) {
  auto se_ret = sgx_read_rand(iv, len);
  if (se_ret != 0) {
    LOG(ERROR) << "call sgx_read_rand failed";
    return se_ret;
  }
  return stbox::stx_status::success;
}
} // namespace

#include "ypc/corecommon/crypto/gmssl/sm4_aes_impl.ipp"
