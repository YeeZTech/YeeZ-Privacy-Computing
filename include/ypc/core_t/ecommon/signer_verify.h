#pragma once
#include "ypc/corecommon/nt_cols.h"
#include "ypc/corecommon/package.h"
#include "ypc/stbox/tsgx/channel/dh_session.h"
#include <cstdint>

#ifndef YPC_MIN_PEER_ISVSVN
#ifdef NDEBUG
#define YPC_MIN_PEER_ISVSVN 1
#else
#define YPC_MIN_PEER_ISVSVN 0
#endif
#endif

namespace ypc {
bool is_certified_signer(
    sgx_dh_session_enclave_identity_t *peer_enclave_identity,
    std::shared_ptr<nt<stbox::bytes>::access_list_package_t> policy =
        std::shared_ptr<nt<stbox::bytes>::access_list_package_t>(),
    int32_t expected_prod_id = -1,
    uint16_t min_isv_svn = static_cast<uint16_t>(YPC_MIN_PEER_ISVSVN));
}
