#include "ypc/stbox/usgx/sgx_module.h"
#include "sgx_urts.h"
#include "ypc/stbox/usgx/error_message.h"
#include <glog/logging.h>
#include <cstdlib>
#include <iostream>
#include <new>

namespace stbox {
namespace internal {

void buffer_length_traits::call(sgx_module_base &m) {
  *m_len = m_func->call(m);
  if (*m_len == 0) {
    *m_mem = nullptr;
    return;
  }
  *m_mem = static_cast<uint8_t *>(std::malloc(*m_len));
  if (*m_mem == nullptr) {
    throw std::bad_alloc();
  }
}

} // namespace internal
sgx_module::sgx_module(const char *mod_path)
    : internal::sgx_module_base(mod_path) {
  sgx_status_t ret = SGX_ERROR_UNEXPECTED;

  LOG(INFO) << "YPC_SGX_ENCLAVE_DEBUG_FLAG: " << YPC_SGX_ENCLAVE_DEBUG_FLAG;
  /* Call sgx_create_enclave to initialize an enclave instance */
  ret = sgx_create_enclave(mod_path, YPC_SGX_ENCLAVE_DEBUG_FLAG, NULL, NULL,
                           &m_sgx_eid, NULL);
  if (ret != SGX_SUCCESS) {
    std::cerr << "sgx_create_enclave fail " << status_string(ret)
              << ", for file: " << mod_path << std::endl;
    throw std::runtime_error(std::to_string(ret));
  }
}

sgx_module::~sgx_module() {
  std::lock_guard<std::mutex> lock(m_eid_mutex);
  if (m_sgx_eid != 0) {
    sgx_destroy_enclave(m_sgx_eid);
    m_sgx_eid = 0;
  }
}

} // namespace stbox
