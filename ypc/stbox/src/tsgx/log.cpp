#include "ypc/stbox/tsgx/log.h"
#include "stbox_t.h"

namespace stbox {
Logger::~Logger() { ocall_log_string(m_log_rank, m_ss.c_str()); }

Logger &Logger::start(const std::string &file, uint32_t line,
                      const std::string &function) {
  std::string::size_type pos = file.find_last_of('/');
  std::string f = (pos == std::string::npos) ? file : file.substr(pos + 1);
  std::string line_str = std::to_string(line);

  m_ss.clear();
  m_ss.reserve(f.size() + line_str.size() + function.size() + 64);
  m_ss += f;
  m_ss.push_back(':');
  m_ss += line_str;
  m_ss.push_back(':');
  m_ss += function;
  m_ss += ", ";
  return *this;
}
Logger &Logger::operator<<(const std::string &t) {
  m_ss += t;
  return *this;
}
Logger &Logger::operator<<(const bytes &t) {
  hex_bytes r = t.as<hex_bytes>();
  m_ss.append(reinterpret_cast<const char *>(r.data()), r.size());
  return *this;
}
Logger &Logger::operator<<(stx_status t) {
  m_ss += std::to_string(t);
  return *this;
}
Logger &Logger::operator<<(sgx_status_t t) {
  m_ss += status_string(t);
  return *this;
}
} // namespace stbox
