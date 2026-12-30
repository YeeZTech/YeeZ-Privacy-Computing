#include "ypc/corecommon/crypto/gmssl/sm4_aes.h"
#include "ypc/common/byte.h"
#include "ypc/core/byte.h"
#include "ypc/corecommon/crypto/gmssl/sm3_hash.h"
extern "C" {
#include "ypc/stbox/gmssl/mem.h"
}
#include "ypc/stbox/gmssl/sm4.h"
#include "ypc/stbox/stx_status.h"
#include <glog/logging.h>
#include <openssl/rand.h>

namespace {
uint32_t sm4_generate_iv(uint8_t *iv, uint32_t len) {
  auto rc = RAND_bytes(iv, static_cast<int>(len));
  if (rc != 1) {
    LOG(ERROR) << "RAND_bytes key failed";
    return stbox::stx_status::aes_rand_fail;
  }
  return stbox::stx_status::success;
}
} // namespace

#include "ypc/corecommon/crypto/gmssl/sm4_aes_impl.ipp"
