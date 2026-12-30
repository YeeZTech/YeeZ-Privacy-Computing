/**@file csv_reader.h
 * @brief serialize csv file to package
 * @details serialize csv file line by line to m_stream and the cast to package
 * @author YeeZTech
 * @date 2022-10-19
 * @version 2.0
 */
#pragma once
#include "csv.h"
#include "csv_read_assign_helper.h"
#include "ypc/corecommon/package.h"
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <ff/util/ntobject.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void *create_item_reader(const char *extra_param, int len);

int reset_for_read(void *handle);
int read_item_data(void *handle, char *buf, int *len);
int close_item_reader(void *handle);
uint64_t get_item_number(void *handle);

#ifdef __cplusplus
}
#endif

namespace ypc {
namespace plugins {
class csv_reader {
public:
  virtual ~csv_reader() = default;
  virtual int reset_for_read() = 0;
  virtual int read_item_data(char *buf, int *len) = 0;
  virtual int close_item_reader() = 0;
  virtual int get_item_number() = 0;
};


template <typename NT> struct ntobject_size { const static size_t size = 0; };
template <typename T1> struct ntobject_size<::ff::util::ntobject<T1>> {
  const static size_t size = 1;
};
template <typename T1, typename... ARGS>
struct ntobject_size<::ff::util::ntobject<T1, ARGS...>> {
  const static size_t size =
      1 + ntobject_size<::ff::util::ntobject<ARGS...>>::size;
};

template <typename T>
class typed_csv_reader : public csv_reader {
public:
  typedef T item_t;
  using csv_reader_t = io::CSVReader<ntobject_size<item_t>::size,
                                     io::trim_chars<' ', '\t'>,
                                     io::double_quote_escape<',', '\"'>>;

  // TODO we should add more csv options here
  /// @extra_param should be a json string, like this
  // {file_path: "xxx"}
  typed_csv_reader(const std::string &extra_param)
      : m_extra_param(extra_param), m_file_path(extra_param) {
    /*
    boost::property_tree::ptree pt;
    std::stringstream ss;
    ss << extra_param;
    boost::property_tree::json_parser::read_json(ss, pt);
    m_file_path = pt.get_child("file_path").get_value<std::string>();
*/
    m_stream.reset(new std::ifstream(m_file_path));
    if (!m_stream->is_open()) {
      throw std::runtime_error("file not exist");
    }
    m_reader.reset(new csv_reader_t(m_file_path, *m_stream));
  }
  virtual int reset_for_read() {
    // Destroy csv_reader_t (and join its AsynchronousReader thread) BEFORE
    // destroying m_stream to avoid concurrent UAF.
    m_reader.reset();
    m_stream.reset(new std::ifstream(m_file_path));
    if (!m_stream->is_open()) {
      return -1;
    }
    m_reader.reset(new csv_reader_t(m_file_path, *m_stream));
    return 0;
  }
  item_t read_typed_item() {
    typedef typename cast_obj_to_package<item_t>::type package_t;
    package_t v;
    internal::assign_helper<item_t>::read_row(m_reader.get(), v);
    item_t ret = v;
    return ret;
  }

  virtual int read_item_data(char *buf, int *len) {
    if (!m_reader) {
      return -1;
    }
    typedef typename cast_obj_to_package<item_t>::type package_t;
    package_t v;
    bool rv = internal::assign_helper<item_t>::read_row(m_reader.get(), v);
    if (!rv) {
      return 1;
    }
    ff::net::marshaler lm(ff::net::marshaler::length_retriver);
    v.arch(lm);
    const size_t needed_sz = lm.get_length();
    if (needed_sz > static_cast<size_t>(INT32_MAX)) {
      return -1;
    }
    const int needed = static_cast<int>(needed_sz);
    const int capacity = (len != nullptr) ? *len : needed;
    if (len != nullptr) {
      *len = needed;
    }
    if (buf != nullptr) {
      if (len == nullptr || capacity < needed) {
        return -1;
      }
      ff::net::marshaler sm(buf, needed_sz, ff::net::marshaler::serializer);
      v.arch(sm);
    }
    return 0;
  }
  virtual int close_item_reader() {
    m_reader.reset();
    m_stream.reset();
    return 0;
  }
  virtual int get_item_number() {
    std::ifstream s(m_file_path);
    csv_reader_t r(m_file_path, s);

    while (r.next_line()) {
    }
    auto l = r.get_file_line();
    return l;
  }

protected:
  const std::string m_extra_param;
  std::string m_file_path;
  std::unique_ptr<std::ifstream> m_stream;
  std::unique_ptr<csv_reader_t> m_reader;
};
} // namespace plugins
} // namespace ypc

#define impl_csv_reader(type)                                                  \
  void *create_item_reader(const char *extra_param, int len) {                 \
    if (extra_param == nullptr || len < 0) {                                   \
      return nullptr;                                                          \
    }                                                                          \
    try {                                                                      \
      ypc::plugins::csv_reader *reader =                                       \
          new type(std::string(extra_param, static_cast<size_t>(len)));        \
      return reader;                                                           \
    } catch (const std::exception &e) {                                        \
      std::cout << "create_item_reader got exception: " << e.what()            \
                << std::endl;                                                  \
      return nullptr;                                                          \
    } catch (...) {                                                            \
      return nullptr;                                                          \
    }                                                                          \
  }                                                                            \
  int reset_for_read(void *handle) {                                           \
    if (handle == nullptr) {                                                   \
      return -1;                                                               \
    }                                                                          \
    try {                                                                      \
      auto *reader = static_cast<ypc::plugins::csv_reader *>(handle);          \
      return reader->reset_for_read();                                         \
    } catch (...) {                                                            \
      return -1;                                                               \
    }                                                                          \
  }                                                                            \
  int read_item_data(void *handle, char *buf, int *len) {                      \
    if (handle == nullptr) {                                                   \
      return -1;                                                               \
    }                                                                          \
    try {                                                                      \
      auto *reader = static_cast<ypc::plugins::csv_reader *>(handle);          \
      return reader->read_item_data(buf, len);                                 \
    } catch (...) {                                                            \
      return -1;                                                               \
    }                                                                          \
  }                                                                            \
  int close_item_reader(void *handle) {                                        \
    if (handle == nullptr) {                                                   \
      return 0;                                                                \
    }                                                                          \
    try {                                                                      \
      auto *reader = static_cast<ypc::plugins::csv_reader *>(handle);          \
      reader->close_item_reader();                                             \
      delete reader;                                                           \
      return 0;                                                                \
    } catch (...) {                                                            \
      return -1;                                                               \
    }                                                                          \
  }                                                                            \
                                                                               \
  uint64_t get_item_number(void *handle) {                                     \
    if (handle == nullptr) {                                                   \
      return 0;                                                                \
    }                                                                          \
    try {                                                                      \
      auto *reader = static_cast<ypc::plugins::csv_reader *>(handle);          \
      int n = reader->get_item_number();                                       \
      return n > 0 ? static_cast<uint64_t>(n) : 0;                             \
    } catch (...) {                                                            \
      return 0;                                                                \
    }                                                                          \
  }
