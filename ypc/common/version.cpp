#include "ypc/common/version.h"
#ifndef YPC_SGX
#include <sstream>
#endif
#include <stdexcept>

#ifndef YPC_SGX
std::ostream &operator<<(std::ostream &stream, const ypc::version &v) {
  stream << v.major_version() << '.' << v.minor_version() << '.'
         << v.patch_version();
  return stream;
}

std::istream &operator>>(std::istream &stream, ypc::version &v) {
  uint32_t major = 0;
  uint16_t minor = 0;
  uint16_t patch = 0;
  char c = '\0';
  if (!(stream >> major >> c) || c != '.') {
    throw std::runtime_error("invalid sep in version, expect '.'");
  }
  c = '\0';
  if (!(stream >> minor >> c) || c != '.') {
    throw std::runtime_error("invalid sep in version, expect '.'");
  }
  if (!(stream >> patch)) {
    throw std::runtime_error("invalid patch number in version");
  }
  v = ypc::version(major, minor, patch);
  return stream;
}

#endif

namespace ypc {
std::string to_string(const version &v) {
  return std::to_string(v.major_version()) + "." +
         std::to_string(v.minor_version()) + "." +
         std::to_string(v.patch_version());
}
} // namespace ypc
