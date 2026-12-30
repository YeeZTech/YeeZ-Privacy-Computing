#include "ypc/common/crypto_prefix.h"
#include "ypc/terminus/crypto_pack.h"
#include "ypc/terminus/enclave_interaction.h"
#include "ypc/terminus/interaction.h"
#include "ypc/terminus/single_data_onchain_result.h"

#include <pybind11/pybind11.h>
#include <stdexcept>
namespace py = pybind11;

namespace {
void secure_wipe(void *ptr, size_t len) {
  if (ptr == nullptr || len == 0) {
    return;
  }
  auto *p = static_cast<volatile uint8_t *>(ptr);
  for (size_t i = 0; i < len; ++i) {
    p[i] = 0;
  }
}

ypc::bytes cast_py_bytes(const py::bytes &p) {
  std::string b = std::string(p);
  ypc::bytes out(b.data(), b.size());
  if (!b.empty()) {
    secure_wipe(&b[0], b.size());
  }
  return out;
}
} // namespace

enum crypto_pack_type { intel_sgx_and_eth, chinese_sm };
enum crypto_prefix_type {
  forward = ypc::utc::crypto_prefix_forward,
  arbitrary = ypc::utc::crypto_prefix_arbitrary
};

class crypto_pack_wrapper {
public:
  explicit crypto_pack_wrapper(crypto_pack_type cpt) : m_type(cpt) {
    switch (cpt) {
    case crypto_pack_type::intel_sgx_and_eth:
      m_crypto = ypc::terminus::intel_sgx_and_eth_compatible();
      break;
    case crypto_pack_type::chinese_sm:
      m_crypto = ypc::terminus::sm_compatible();
      break;
    default:
      throw std::runtime_error("not support type");
    }
  }

  py::bytes gen_ecc_private_key() {
    auto s = m_crypto->gen_ecc_private_key();
    py::bytes res(reinterpret_cast<const char *>(s.data()), s.size());
    secure_wipe(s.data(), s.size());
    return res;
  }

  py::bytes gen_ecc_public_key_from_private_key(const py::bytes &private_key) {
    ypc::bytes sk = cast_py_bytes(private_key);
    auto s = m_crypto->gen_ecc_public_key_from_private_key(sk);
    secure_wipe(sk.data(), sk.size());
    return py::bytes(reinterpret_cast<const char *>(s.data()), s.size());
  }

  py::bytes hash_256(const py::bytes &msg) {
    ypc::bytes m = cast_py_bytes(msg);
    auto s = m_crypto->hash_256(m);
    return py::bytes(reinterpret_cast<const char *>(s.data()), s.size());
  }

  py::bytes encrypt(const py::bytes &msg, const py::bytes &public_key,
                    uint32_t prefix) {
    ypc::bytes m = cast_py_bytes(msg);
    ypc::bytes k = cast_py_bytes(public_key);
    auto s = m_crypto->ecc_encrypt(m, k, prefix);
    return py::bytes(reinterpret_cast<const char *>(s.data()), s.size());
  }

  py::bytes decrypt(const py::bytes &msg, const py::bytes &private_key,
                    uint32_t prefix) {
    ypc::bytes m = cast_py_bytes(msg);
    ypc::bytes k = cast_py_bytes(private_key);
    auto s = m_crypto->ecc_decrypt(m, k, prefix);
    secure_wipe(k.data(), k.size());
    return py::bytes(reinterpret_cast<const char *>(s.data()), s.size());
  }

  py::bytes sign(const py::bytes &msg, const py::bytes &private_key) {
    ypc::bytes m = cast_py_bytes(msg);
    ypc::bytes k = cast_py_bytes(private_key);
    auto s = m_crypto->sign_message(m, k);
    secure_wipe(k.data(), k.size());
    return py::bytes(reinterpret_cast<const char *>(s.data()), s.size());
  }

  bool verify_sig(const py::bytes &sig, const py::bytes &msg,
                  const py::bytes &public_key) {
    ypc::bytes m = cast_py_bytes(msg);
    ypc::bytes k = cast_py_bytes(public_key);
    ypc::bytes s = cast_py_bytes(sig);
    return m_crypto->verify_message_signature(s, m, k);
  }

  std::unique_ptr<ypc::terminus::crypto_pack> m_crypto;

protected:
  crypto_pack_type m_type;
};

namespace {
ypc::terminus::crypto_pack *
require_crypto_pack(const std::shared_ptr<crypto_pack_wrapper> &crypto) {
  if (!crypto || !crypto->m_crypto) {
    throw std::invalid_argument("crypto pack must not be None");
  }
  return crypto->m_crypto.get();
}
} // namespace

class enclave_interaction_wrapper {
public:
  typedef struct _forward {
    inline _forward(const ypc::bytes &_encrypted_skey,
                    const ypc::bytes &_signature)
        : encrypted_skey(reinterpret_cast<const char *>(_encrypted_skey.data()),
                         _encrypted_skey.size()),
          signature(reinterpret_cast<const char *>(_signature.data()),
                    _signature.size()) {}
    py::bytes encrypted_skey;
    py::bytes signature;
  } forward_info;

  explicit enclave_interaction_wrapper(
      std::shared_ptr<crypto_pack_wrapper> crypto)
      : m_crypto(crypto), m_instance(require_crypto_pack(crypto)) {}

  py::bytes generate_allowance(const py::bytes &private_key,
                               const py::bytes &param_hash,
                               const py::bytes &target_enclave_hash,
                               const py::bytes &dian_pkey,
                               const py::bytes &dhash) {
    ypc::bytes sk = cast_py_bytes(private_key);
    auto r = m_instance.generate_allowance(
        sk, cast_py_bytes(param_hash), cast_py_bytes(target_enclave_hash),
        cast_py_bytes(dian_pkey), cast_py_bytes(dhash));
    secure_wipe(sk.data(), sk.size());
    return py::bytes(reinterpret_cast<const char *>(r.data()), r.size());
  }

  forward_info forward_private_key(const py::bytes &private_key,
                                   const py::bytes &dian_pkey,
                                   const py::bytes &enclave_hash) {
    ypc::bytes sk = cast_py_bytes(private_key);
    auto r = m_instance.forward_private_key(sk, cast_py_bytes(dian_pkey),
                                            cast_py_bytes(enclave_hash));
    secure_wipe(sk.data(), sk.size());
    return forward_info(r.encrypted_skey, r.signature);
  }

protected:
  std::shared_ptr<crypto_pack_wrapper> m_crypto;
  ypc::terminus::enclave_interaction m_instance;
};

class single_data_onchain_result_wrapper {
public:
  explicit single_data_onchain_result_wrapper(
      std::shared_ptr<crypto_pack_wrapper> crypto)
      : m_crypto(crypto), m_instance(require_crypto_pack(crypto)) {}

  py::bytes generate_request(const py::bytes &param,
                             const py::bytes &public_key) {
    auto r = m_instance.generate_request(cast_py_bytes(param),
                                         cast_py_bytes(public_key));
    return py::bytes(reinterpret_cast<const char *>(r.data()), r.size());
  }

  py::bytes decrypt_result(const py::bytes &result,
                           const py::bytes &private_key) {
    ypc::bytes sk = cast_py_bytes(private_key);
    auto r = m_instance.decrypt_result(cast_py_bytes(result), sk);
    secure_wipe(sk.data(), sk.size());
    return py::bytes(reinterpret_cast<const char *>(r.data()), r.size());
  }

protected:
  std::shared_ptr<crypto_pack_wrapper> m_crypto;
  ypc::terminus::single_data_onchain_result m_instance;
};

PYBIND11_MODULE(pyterminus, m) {
  m.doc() = "Python module of Fidelius toolkit - terminus";
  py::enum_<crypto_pack_type>(m, "CryptoPackType")
      .value("IntelSGXAndEthCompatible", crypto_pack_type::intel_sgx_and_eth)
      .value("ChineseSM", crypto_pack_type::chinese_sm)
      .export_values();
  py::enum_<crypto_prefix_type>(m, "CryptoPrefixType")
      .value("forward", crypto_prefix_type::forward)
      .value("arbitrary", crypto_prefix_type::arbitrary)
      .export_values();

  py::class_<crypto_pack_wrapper, std::shared_ptr<crypto_pack_wrapper>>(
      m, "CryptoPack")
      .def(py::init<crypto_pack_type>())
      .def("gen_ecc_private_key", &crypto_pack_wrapper::gen_ecc_private_key)
      .def("gen_ecc_public_key_from_private_key",
           &crypto_pack_wrapper::gen_ecc_public_key_from_private_key)
      .def("hash_256", &crypto_pack_wrapper::hash_256)
      .def("encrypt", &crypto_pack_wrapper::encrypt)
      .def("decrypt", &crypto_pack_wrapper::decrypt)
      .def("sign", &crypto_pack_wrapper::sign)
      .def("verify_sig", &crypto_pack_wrapper::verify_sig);

  py::class_<single_data_onchain_result_wrapper,
             std::shared_ptr<single_data_onchain_result_wrapper>>
      sdor(m, "SingleDataOnchainResult");
  sdor.def(py::init<std::shared_ptr<crypto_pack_wrapper>>())
      .def("generate_request",
           &single_data_onchain_result_wrapper::generate_request,
           "Generate request to process", py::arg("param"),
           py::arg("public_key"))
      .def("decrypt_result",
           &single_data_onchain_result_wrapper::decrypt_result,
           "Decrypt result", py::arg("result"), py::arg("private_key"));

  py::class_<enclave_interaction_wrapper,
             std::shared_ptr<enclave_interaction_wrapper>>
      edor(m, "EnclaveInteraction");
  edor.def(py::init<std::shared_ptr<crypto_pack_wrapper>>())
      .def("generate_allowance",
           &enclave_interaction_wrapper::generate_allowance,
           "Generate allowance", py::arg("private_key"), py::arg("param_hash"),
           py::arg("target_enclave_hash"), py::arg("dian_pkey"),
           py::arg("dhash"))
      .def("forward_private_key",
           &enclave_interaction_wrapper::forward_private_key,
           "Forward private (Shu) key", py::arg("private_key"),
           py::arg("dian_pkey"), py::arg("target_enclave_hash"));
  py::class_<enclave_interaction_wrapper::forward_info>(
      edor, "EnclaveInteractionForwardInfo")
      .def_readonly("encrypted_skey",
                    &enclave_interaction_wrapper::forward_info::encrypted_skey)
      .def_readonly("signature",
                    &enclave_interaction_wrapper::forward_info::signature);
}
