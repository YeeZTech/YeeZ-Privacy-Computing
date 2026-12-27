#include "ypc/terminus/enclave_interaction.h"
#include "ypc/common/crypto_prefix.h"
#include "ypc/common/signature_domain.h"

namespace ypc {
namespace terminus {

enclave_interaction::enclave_interaction(crypto_pack *crypto)
    : interaction_base(crypto) {}

bytes enclave_interaction::generate_allowance(const bytes &private_key,
                                              const bytes &param_hash,
                                              const bytes &target_enclave_hash,
                                              const bytes &dian_pkey,
                                              const bytes &dhash) {
  //generate_allowance(private_key, hash, enclave_hash, dian_pkey, dhash);
#ifdef YPC_SIGNATURE_PROTOCOL_V2
  bytes to_sign_data = ypc::utc::domain_message<bytes>(
      ypc::utc::kDomainAllowanceV2,
      {param_hash, target_enclave_hash, dian_pkey, dhash});
#else
  bytes to_sign_data = param_hash + target_enclave_hash + dian_pkey + dhash;
#endif

  return m_crypto->sign_message(to_sign_data, private_key);
}

enclave_interaction::forward_info
enclave_interaction::forward_private_key(const bytes &private_key,
                                         const bytes &dian_pkey,
                                         const bytes &enclave_hash) {
  bytes encrypted_skey = m_crypto->ecc_encrypt(private_key, dian_pkey,
                                               ypc::utc::crypto_prefix_forward);
#ifdef YPC_SIGNATURE_PROTOCOL_V2
  bytes cipher_hash = m_crypto->hash_256(encrypted_skey);
  bytes to_sign_msg = ypc::utc::domain_message<bytes>(
      ypc::utc::kDomainForwardV2, {dian_pkey, enclave_hash, cipher_hash});
#else
  bytes to_sign_msg = dian_pkey + enclave_hash;
#endif
  bytes sig = m_crypto->sign_message(to_sign_msg, private_key);
  return forward_info(encrypted_skey, sig);
}
} // namespace terminus
} // namespace ypc
