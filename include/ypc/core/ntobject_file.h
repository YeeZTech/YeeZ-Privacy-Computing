#pragma once
#include "ypc/core/byte.h"
#include "ypc/core/filesystem.h"
#include "ypc/corecommon/exceptions.h"
#include "ypc/corecommon/package.h"
#include <ff/net/middleware/ntpackage.h>
#include <fstream>
#include <string>

namespace ypc {
namespace internal {

template <typename NtObjTy> class ntobject_file_base {
public:
  explicit ntobject_file_base(const std::string &file_path)
      : m_path(file_path) {}

  inline NtObjTy &data() { return m_sfm_data; }

  inline const NtObjTy &data() const { return m_sfm_data; }

  void read_from() {
    if (!is_file_exists(m_path)) {
      throw file_not_found(m_path, "ntobject_file::read_from()");
    }

    std::fstream fs;
    fs.open(m_path, std::ios::in | std::ios::binary);
    if (!fs.is_open()) {
      throw file_open_failure(m_path, "ntobject_file::read_from()");
    }

    fs.seekg(0, fs.end);
    const std::streampos end_pos = fs.tellg();
    if (end_pos < 0) {
      throw std::runtime_error("ntobject_file::read_from() failed to determine file size");
    }
    const size_t size = static_cast<size_t>(end_pos);
    fs.seekg(0, fs.beg);

    bytes buf(size);
    if (size > 0) {
      fs.read(reinterpret_cast<char *>(buf.data()),
              static_cast<std::streamsize>(size));
      if (!fs || static_cast<size_t>(fs.gcount()) != size) {
        throw std::runtime_error("ntobject_file::read_from() short read");
      }
    }
    ff::net::marshaler m(reinterpret_cast<const char *>(buf.data()), size,
                         ff::net::marshaler::deserializer);
    m_sfm_data.arch(m);

    fs.close();
  }
  void write_to() {
    std::fstream fs;

    fs.open(m_path, std::ios::out | std::ios::binary);
    if (!fs.is_open()) {
      throw file_open_failure(m_path, "ntobject_file::write_to()");
    }
    ff::net::marshaler m(ff::net::marshaler::length_retriver);
    m_sfm_data.arch(m);
    size_t len = m.get_length();
    bytes buf(len);

    ff::net::marshaler sm((char *)buf.data(), len,
                          ff::net::marshaler::serializer);
    m_sfm_data.arch(sm);

    if (len > 0) {
      fs.write(reinterpret_cast<const char *>(buf.data()),
               static_cast<std::streamsize>(len));
      if (!fs) {
        throw std::runtime_error("ntobject_file::write_to() write failed");
      }
    }
    fs.close();
  }

protected:
  NtObjTy m_sfm_data;
  std::string m_path;
};

template <typename NtObjTy> struct check_nt_type {
  constexpr static uint32_t value = 0;
};
template <typename... ARGS>
struct check_nt_type<::ff::util::ntobject<ARGS...>> {
  constexpr static uint32_t value = 1;
};
template <uint32_t PackageID, typename... ARGS>
struct check_nt_type<::ff::net::ntpackage<PackageID, ARGS...>> {
  constexpr static uint32_t value = 2;
};
} // namespace internal

template <typename NtObjTy,
          uint32_t t = internal::check_nt_type<NtObjTy>::value>
class ntobject_file {
};
template <typename NtObjTy>
class ntobject_file<NtObjTy, 1>
    : public internal::ntobject_file_base<
          typename cast_obj_to_package<NtObjTy>::type> {
  using base_t =
      internal::ntobject_file_base<typename cast_obj_to_package<NtObjTy>::type>;

public:
  explicit ntobject_file(const std::string &file_path) : base_t(file_path) {}

  inline NtObjTy &data() { return m_local_data; }

  inline const NtObjTy &data() const { return m_local_data; }
  void read_from() {
    base_t::read_from();
    m_local_data = base_t::m_sfm_data;
  }
  void write_to() {
    base_t::m_sfm_data = m_local_data;
    base_t::write_to();
  }

protected:
  NtObjTy m_local_data;
};

template <typename NtObjTy>
class ntobject_file<NtObjTy, 2> : public internal::ntobject_file_base<NtObjTy> {
  using base_t = internal::ntobject_file_base<NtObjTy>;

public:
  explicit ntobject_file(const std::string &file_path) : base_t(file_path) {}
};
template <typename NtObjTy> class ntobject_file<NtObjTy, 0> {
public:
  explicit ntobject_file(const std::string &file_path) {
    static_assert(
        internal::check_nt_type<NtObjTy>::value != 0,
        "ntobject_file only support ff::util::ntobject and ff::net::ntpackage");
  };
};

} // namespace ypc
