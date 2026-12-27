#include "ypc/core/privacy_data_reader.h"
#include "ypc/common/limits.h"
#include "ypc/core/filesystem.h"
#include "ypc/corecommon/exceptions.h"
#include <boost/format.hpp>
#include <iostream>
#include <sstream>
#include <vector>

namespace ypc {
component_load_failure::component_load_failure(const std::string &name)
    : std::exception(), m_name(name) {
  m_res = (boost::format("failed to load component %1%") % m_name).str();
}

const char *component_load_failure::what() const throw() {
  return m_res.c_str();
}

component_sym_failure::component_sym_failure(const std::string &name,
                                             const std::string &sym)
    : std::exception(), m_name(name), m_sym(sym) {

  m_res =
      (boost::format("failed to load sym %1% component %2%") % m_name % m_sym)
          .str();
}

const char *component_sym_failure::what() const throw() {
  return m_res.c_str();
}

privacy_data_reader::privacy_data_reader(const std::string &plugin_path,
                                         const std::string &extra_param)
    : m_plugin_path(complete_path(plugin_path)), m_extra_param(extra_param) {
  m_lib_handle = dlopen(m_plugin_path.c_str(), RTLD_LAZY);
  if (m_lib_handle == nullptr) {
    LOG(ERROR) << "failed to open " << m_plugin_path
               << " with error: " << dlerror();
    throw std::runtime_error("failed to call dlopen");
  }

  m_create_item_reader =
      get_func_with_name<create_item_reader_func_t>("create_item_reader");
  m_reset_for_read =
      get_func_with_name<reset_for_read_func_t>("reset_for_read");
  m_read_item_data =
      get_func_with_name<read_item_data_func_t>("read_item_data");
  m_close_item_reader =
      get_func_with_name<close_item_reader_func_t>("close_item_reader");

  m_get_item_number =
      get_func_with_name<get_item_number_func_t>("get_item_number");
  m_get_sample_data =
      get_opt_func_with_name<get_sample_data_func_t>("get_sample_data");
  m_get_data_format =
      get_opt_func_with_name<get_data_format_func_t>("get_data_format");

  m_handle = m_create_item_reader(m_extra_param.c_str(), m_extra_param.size());
  if (m_handle == nullptr) {
    throw std::runtime_error("failed to create item reader");
  }
}
privacy_data_reader::~privacy_data_reader() {
  if (m_handle != nullptr) {
    m_close_item_reader(m_handle);
    m_handle = nullptr;
  }
}

void privacy_data_reader::reset_for_read() { m_reset_for_read(m_handle); }

uint64_t privacy_data_reader::get_item_number() {
  return m_get_item_number(m_handle);
}

bytes privacy_data_reader::get_sample_data() {
  if (m_get_sample_data == nullptr) {
    return bytes();
  }
  int len = 0;
  m_get_sample_data(m_handle, nullptr, &len);
  if (len < 0) {
    throw std::runtime_error("negative sample data length");
  }
  if (len > static_cast<int>(::ypc::utc::max_sample_size)) {
    throw data_sample_too_large(m_plugin_path, m_extra_param);
  }
  bytes ret(static_cast<size_t>(len));
  if (len > 0) {
    m_get_sample_data(m_handle, reinterpret_cast<char *>(ret.data()), &len);
  }

  return ret;
}

std::string privacy_data_reader::get_data_format() {
  if (m_get_data_format == nullptr) {
    return std::string();
  }
  int len = 0;
  m_get_data_format(m_handle, nullptr, &len);
  if (len < 0) {
    throw std::runtime_error("negative data format length");
  }
  if (len > static_cast<int>(::ypc::utc::max_data_format_size)) {
    throw data_format_too_large(m_plugin_path, m_extra_param);
  }
  std::string ret(static_cast<size_t>(len), 0);
  if (len > 0) {
    m_get_data_format(m_handle, &ret[0], &len);
  }
  return ret;
}

bytes privacy_data_reader::read_item_data() {
  std::vector<char> buf(::ypc::utc::max_item_size);
  int len = static_cast<int>(::ypc::utc::max_item_size);
  auto status = m_read_item_data(m_handle, buf.data(), &len);
  if (status != 0) {
    if (status < 0) {
      std::stringstream ss;
      ss << "item size(" << len << ") exceeds max supported size("
         << ::ypc::utc::max_item_size << ")";
      throw std::runtime_error(ss.str());
    }
    return bytes();
  }
  if (len < 0 || len > static_cast<int>(buf.size())) {
    std::stringstream ss;
    ss << "item size(" << len << ") out of valid range [0, "
       << ::ypc::utc::max_item_size << "]";
    throw std::runtime_error(ss.str());
  }
  return bytes(buf.data(), static_cast<size_t>(len));
}
} // namespace ypc
