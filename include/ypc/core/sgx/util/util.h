#pragma once
#include <string>

namespace ypc {
void set_sgx_file_dir(const char *directory);

const char *get_sgx_file_dir(const char *directory = nullptr);
std::string get_sgx_file_dir_copy();

void init_sgx_env();
void shutdown_sgx_env();
} // namespace ypc
