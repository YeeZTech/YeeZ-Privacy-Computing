#pragma once
#include <boost/foreach.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <glog/logging.h>
#include <hpda/processor/processor_base.h>
#include <sstream>
#include <stdexcept>

namespace hpda {
namespace processor {
namespace internal {

template <typename OutputObjType>
class json_to_data_batch_impl
    : public processor_base<std::string, OutputObjType> {
public:
  typedef std::function<const boost::property_tree::ptree &(
      const boost::property_tree::ptree &)>
      data_item_picker_t;
  typedef std::function<OutputObjType(const std::string &item)>
      item_transformer_t;

  json_to_data_batch_impl(
      ::hpda::internal::processor_with_output<std::string> *upper_stream,
      const data_item_picker_t &data_item_picker,
      const item_transformer_t &item_transformer)
      : processor_base<std::string, OutputObjType>(upper_stream),
        m_next_data_index(0), m_func(data_item_picker),
        m_item_transformer(item_transformer) {}
  virtual ~json_to_data_batch_impl() {}

  typedef processor_base<std::string, OutputObjType> base;

  virtual bool process() {
    if (!m_all_data.empty() && m_next_data_index + 1 < m_all_data.size()) {
      m_next_data_index++;
      return true;
    }
    return parse_data();
  }

  virtual OutputObjType output_value() {
    if (m_next_data_index >= m_all_data.size()) {
      throw std::out_of_range("json_to_data_batch_impl::output_value out of range");
    }
    return m_all_data[m_next_data_index];
  }

protected:
  bool parse_data() {
    m_next_data_index = 0;
    m_all_data.clear();
    if (!base::has_input_value()) {
      return false;
    }
    std::string raw = base::input_value();
    base::consume_input_value();
    try {
      std::stringstream ss;
      ss << raw;
      boost::property_tree::ptree tree;
      boost::property_tree::read_json(ss, tree);
      const auto &child = m_func(tree);
      BOOST_FOREACH (const boost::property_tree::ptree::value_type &item,
                     child) {
        if (!item.first.empty()) {
          continue;
        }
        try {
          m_all_data.push_back(m_item_transformer(item.second.data()));
        } catch (const std::exception &) {
          // ignore malformed item
          continue;
        }
      }
      return !m_all_data.empty();
    } catch (const std::exception &e) {
      LOG(INFO) << "parse_data got exception: " << e.what();
      m_all_data.clear();
      return false;
    }
  }

protected:
  std::vector<OutputObjType> m_all_data;
  size_t m_next_data_index;
  data_item_picker_t m_func;
  item_transformer_t m_item_transformer;
};
} // namespace internal
template <typename... ARGS>
using json_to_data_batch = internal::json_to_data_batch_impl<ntobject<ARGS...>>;
} // namespace processor
} // namespace hpda
