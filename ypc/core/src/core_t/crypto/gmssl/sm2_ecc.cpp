#include "ypc/corecommon/crypto/gmssl/sm2_ecc.h"
#include "ypc/common/byte.h"
#include "ypc/corecommon/crypto/gmssl/sm3_hash.h"
extern "C" {
#include "ypc/stbox/gmssl/mem.h"
}
#include "ypc/stbox/gmssl/sm2.h"
#include "ypc/stbox/stx_status.h"
#include "ypc/stbox/tsgx/log.h"

#include "ypc/corecommon/crypto/gmssl/sm2_ecc_impl.ipp"
