#pragma once
#include <deque>
#include <hpda/extractor/extractor_base.h>
#include <hpda/output/output_base.h>
#include <stdexcept>

namespace hpda {
namespace processor {
namespace internal {

template <typename OutputObjType>
class split_queue_stream
    : public ::hpda::extractor::internal::extractor_base<OutputObjType> {
public:
  split_queue_stream() : m_has_current(false) {}
  virtual ~split_queue_stream() {}

  void add_data(OutputObjType &&obj) { m_queue.push_back(std::move(obj)); }
  void add_data(const OutputObjType &obj) { m_queue.push_back(obj); }

  virtual bool process() {
    if (m_queue.empty()) {
      m_has_current = false;
      return false;
    }
    m_current = std::move(m_queue.front());
    m_queue.pop_front();
    m_has_current = true;
    return true;
  }

  virtual OutputObjType output_value() {
    if (!m_has_current) {
      throw std::runtime_error("no more data in split stream");
    }
    return m_current;
  }

protected:
  std::deque<OutputObjType> m_queue;
  OutputObjType m_current;
  bool m_has_current;
};

template <typename InputObjType>
class split_impl : public ::hpda::output::internal::output_base<InputObjType> {
public:
  typedef ::hpda::output::internal::output_base<InputObjType> base;
  typedef split_queue_stream<InputObjType> stream_type;

  split_impl(
      ::hpda::internal::processor_with_output<InputObjType> *upper_stream)
      : ::hpda::output::internal::output_base<InputObjType>(upper_stream) {}

  ::hpda::internal::processor_with_output<InputObjType> *new_split_stream() {
    m_streams.push_back(std::unique_ptr<stream_type>(new stream_type()));
    auto ret = m_streams.back().get();
    ret->set_engine(base::get_engine());
    ret->add_predecessor(this);
    return ret;
  }

  virtual bool process() {
    if (!base::has_input_value()) {
      return false;
    }
    auto t = base::input_value();
    for (auto &it : m_streams) {
      it->add_data(t.make_copy());
    }
    base::consume_input_value();
    return true;
  }

protected:
  std::vector<std::unique_ptr<stream_type>> m_streams;
};
} // namespace internal
template <typename... ARGS>
using split = internal::split_impl<ntobject<ARGS...>>;
} // namespace processor
} // namespace hpda
